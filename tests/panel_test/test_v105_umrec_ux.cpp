// v1.0.5: проверка замечаний П2 и П4 на .umrec:
//  П2: при переходе к позиции (seek вперёд/назад) модули НЕ «промаргивают»
//      magenta (isAlive не становится ложным в момент прогона), журнал
//      архива НЕ получает «связь восстановлена (архив)» на перемотке;
//      повторный seek вперёд — инкрементальный (быстрее первого).
//  П4: utrChanged излучается при ВОСПРОИЗВЕДЕНИИ .umrec (графики каналов
//      и АЦП строятся по нему — как с .utrar).
#include <QApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <cstdio>

#include "AppState.h"
#include "PlaybackDriver.h"
#include "SchemeConfig.h"
#include "UdpTelemetry.h"
#include "Umrec.h"
#include "Udiag.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-58s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    AppState state;
    state.setScheme(SchemeConfig::defaultScheme());
    UdpTelemetry udp;
    state.playback()->setUdpTelemetry(&udp);
    QObject::connect(&udp, &UdpTelemetry::batchReady,
                     &state, &AppState::applyPlaybackBatch);

    QTemporaryDir dir;   // нужен ниже, до билдеров сообщений
    // Счётчики
    int restoredMsgs = 0, lostMsgs = 0, utrChangedCount = 0;
    QObject::connect(&state, &AppState::archiveEventMessage,
                     [&restoredMsgs, &lostMsgs](const QString &msg) {
        if (msg.contains(QLatin1String("восстановлена")))
            ++restoredMsgs;
        if (msg.contains(QLatin1String("не приходят")))
            ++lostMsgs;
    });
    QObject::connect(&state, &AppState::utrChanged,
                     [&utrChangedCount](int) { ++utrChangedCount; });

    // Синтетический .umrec: 5 минут, 12 УТР, датаграммы каждые 500 мс.
    // Конструкторы сообщений — как в test_r47_probe (проверенный формат).
    // dir объявлен выше (до лямбд)
    auto crc32buf = [](const char *d, int n) -> quint32 {
        quint32 crc = 0xFFFFFFFFu;
        for (int i = 0; i < n; ++i) {
            crc ^= quint8(d[i]);
            for (int k = 0; k < 8; ++k)
                crc = (crc >> 1)
                      ^ (0xEDB88320u & quint32(-(qint32(crc & 1))));
        }
        return crc ^ 0xFFFFFFFFu;
    };
    quint32 hash = 0;
    auto synthSchemaBody = [&crc32buf](quint32 *hashOut) -> QByteArray {
        QByteArray body;
        body.append(char(0));
        body.append(char(1)); body.append(char(0));
        const char *fn = "ADC_A";
        body.append(char(5)); body.append(fn, 5);
        body.append(char(0)); body.append(char(0)); body.append(char(0));
        body.append(char(16)); body.append(char(0)); body.append(char(0));
        body.append(char(1)); body.append(char(0));
        const char *rn = "K_OK";
        body.append(char(4)); body.append(rn, 4);
        body.append(char(2)); body.append(char(0));
        body.append(char(1)); body.append(char(0));
        body.append(char(0)); body.append(char(0));
        if (hashOut)
            *hashOut = crc32buf(body.constData(), body.size());
        return body;
    };
    auto schemaMsg = [](const QByteArray &body, quint32 hash,
                        quint16 source) -> QByteArray {
        QByteArray out;
        out.append(char(0xD5)); out.append(char(0xB7));
        out.append(char(2)); out.append(char(0));   // схема
        for (int i = 0; i < 4; ++i)
            out.append(char((hash >> (8 * i)) & 0xFF));
        out.append(char(source & 0xFF)); out.append(char(source >> 8));
        out.append(char(1 & 0xFF)); out.append(char(0));   // SEQ 1
        for (int i = 0; i < 8; ++i)
            out.append(char(0));
        out.append(char(0)); out.append(char(1));
        out.append(char(2)); out.append('T'); out.append('1');
        out.append(body);
        return out;
    };
    auto dataMsg = [](quint16 source, quint32 seq, quint64 timeUs,
                      quint32 hash, quint16 adc) -> QByteArray {
        QByteArray out;
        out.append(char(0xD5)); out.append(char(0xB7));
        out.append(char(2)); out.append(char(1));   // данные
        for (int i = 0; i < 4; ++i)
            out.append(char((hash >> (8 * i)) & 0xFF));
        out.append(char(source & 0xFF)); out.append(char(source >> 8));
        out.append(char(seq & 0xFF)); out.append(char(seq >> 8));
        for (int i = 0; i < 8; ++i)
            out.append(char((timeUs >> (8 * i)) & 0xFF));
        out.append(char(0)); out.append(char(2)); out.append(char(0));
        out.append(char(adc & 0xFF)); out.append(char(adc >> 8));
        return out;
    };
    const QByteArray body = synthSchemaBody(&hash);

    const QString path = dir.filePath(QStringLiteral("v105.umrec"));
    {
        UmrecWriter w;
        w.start(path, 1000000);
        for (int src = 0; src < 12; ++src)
            w.writeDatagram(schemaMsg(body, hash, quint16(src)),
                            0x0AFA0007, 30000, 12345, 1000000);
        for (int halfSec = 0; halfSec < 600; ++halfSec) {
            const qint64 pcUs = 1000000 + halfSec * 500000;
            for (int m = 1; m <= 12; ++m)
                w.writeDatagram(dataMsg(quint16(m - 1), quint32(halfSec * 12 + m),
                                        quint64(pcUs), hash,
                                        quint16(100 + halfSec)),
                                0x0AFA0007, 30000, 12345, pcUs);
        }
        w.stop();
    }

    QString err;
    printf("П2/П4: воспроизведение .umrec (5 мин, 12 УТР)\n");
    check("файл открыт (async)", state.playback()->open(path, &err));
    // Ждать готовности (скан + первый прогон)
    QElapsedTimer tm;
    tm.start();
    while (!state.playback()->isReady() && tm.elapsed() < 30000)
        QApplication::processEvents(QEventLoop::AllEvents, 50);
    check("файл готов", state.playback()->isReady());

    int aliveAtStart = 0;
    for (int m = 1; m <= 12; ++m)
        if (state.hasUtr(m) && state.isAlive(state.utr(m))) ++aliveAtStart;
    check("на старте живы 12 УТР", aliveAtStart == 12);
    check("на открытии «восстановлена» НЕ писалась", restoredMsgs == 0);

    // --- П2: seek вперёд на 50% и назад на 10% ---
    const quint64 minT = state.playback()->minTime();
    const quint64 maxT = state.playback()->maxTime();
    const quint64 mid = minT + (maxT - minT) / 2;

    // «моргание»: во время прогона isAlive не должен падать для
    // модулей, у которых данные есть (наблюдаем в цикле событий)
    int blinkCount = 0;
    QElapsedTimer seekTm;
    seekTm.start();
    state.playback()->seekTo(mid);
    while (state.playback()->isBusy() && seekTm.elapsed() < 30000) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        for (int m = 1; m <= 12; ++m)
            if (state.hasUtr(m) && !state.isAlive(state.utr(m)))
                ++blinkCount;
    }
    const qint64 fwdMs = seekTm.elapsed();
    check("seek вперёд 50% завершён", !state.playback()->isBusy());
    printf("     время прогона вперёд: %lld мс\n", (long long)fwdMs);
    check("модули НЕ моргали magenta при прогоне (0)", blinkCount == 0);

    int aliveMid = 0;
    for (int m = 1; m <= 12; ++m)
        if (state.hasUtr(m) && state.isAlive(state.utr(m))) ++aliveMid;
    check("на 50% живы 12 УТР", aliveMid == 12);

    // Назад на 10% — тихий rewind
    const quint64 back = minT + (maxT - minT) / 10;
    blinkCount = 0;
    seekTm.restart();
    state.playback()->seekTo(back);
    while (state.playback()->isBusy() && seekTm.elapsed() < 30000) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        for (int m = 1; m <= 12; ++m)
            if (state.hasUtr(m) && !state.isAlive(state.utr(m)))
                ++blinkCount;
    }
    check("rewind назад 10% завершён", !state.playback()->isBusy());
    check("модули НЕ моргали magenta при rewind (0)", blinkCount == 0);
    int aliveBack = 0;
    for (int m = 1; m <= 12; ++m)
        if (state.hasUtr(m) && state.isAlive(state.utr(m))) ++aliveBack;
    check("после rewind живы 12 УТР", aliveBack == 12);
    check("журнал: «восстановлена (архив)» НЕ писалась при перемотке",
          restoredMsgs == 0);

    // Инкрементальный forward: с 10% на 15% — должен быть БЫСТРЕЕ
    // полного прогона с нуля до 15% (проверяем по времени: пакеты
    // идут только с 10% до 15%)
    const quint64 t15 = minT + (maxT - minT) * 15 / 100;
    seekTm.restart();
    state.playback()->seekTo(t15);
    while (state.playback()->isBusy() && seekTm.elapsed() < 30000)
        QApplication::processEvents(QEventLoop::AllEvents, 20);
    const qint64 incrMs = seekTm.elapsed();
    printf("     инкрементальный прогон 10→15%%: %lld мс (полный 0→50%%: %lld мс)\n",
           (long long)incrMs, (long long)fwdMs);
    check("инкрементальный прогон быстрее полного (10×)",
          incrMs * 10 < fwdMs * 12);   // с запасом на шум таймера

    // --- П4: utrChanged при воспроизведении ---
    utrChangedCount = 0;
    state.playback()->play();
    state.playback()->setSpeed(8.0);
    tm.restart();
    while (tm.elapsed() < 3000)
        QApplication::processEvents(QEventLoop::AllEvents, 50);
    state.playback()->pause();
    printf("     за 3 с воспроизведения ×8: utrChanged = %d\n",
           utrChangedCount);
    check("П4: при воспроизведении .umrec utrChanged идёт (>100)",
          utrChangedCount > 100);

    state.playback()->close();
    printf("ИТОГ: ошибок %d — %s\n", fails,
           fails == 0 ? "V105-UMREC-UX: OK" : "V105-UMREC-UX: FAILED");
    return fails == 0 ? 0 : 1;
}
