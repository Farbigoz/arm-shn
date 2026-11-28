// Раунд 54 (П5): зависание окна при клике на ползунок архива
// при воспроизведении .umrec (на .utrar не замечено).
// Воспроизводитель: БОЛЬШОЙ синтетический .umrec (плотный поток
// 12 УТР ~час), полный стек как в MainWindow (SchemeView,
// ArchiveWriter АКТИВЕН — запись непрерывна) и клик ползунком
// НАЗАД (seekTo) — замер времени. До фикса: прогон файла
// прогоняет десятки тысяч датаграмм через applyLiveBatch →
// recordUtr → writeRecord (диск) — в GUI-потоке, секунды-десятки
// секунд. После фикса — быстрый прогон без дисковых записей.
#include "AppState.h"
#include "SchemeConfig.h"
#include "SchemeView.h"
#include "TelemetryTypes.h"
#include "Theme.h"
#include "UdpTelemetry.h"
#include "Udiag.h"
#include "Umrec.h"

#include <QApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QDir>

#include <cstdio>

// Схема (как в test_umrec_pb): 1 поле ADC_A, запись K_OK
static QByteArray synthSchemaMsg(quint16 source, quint32 seq)
{
    QByteArray body;
    body.append(char(0));
    body.append(char(1)); body.append(char(0));
    const char *fn = "ADC_A";
    body.append(char(5)); body.append(fn, 5);
    body.append(char(0));
    body.append(char(0)); body.append(char(0));
    body.append(char(16)); body.append(char(0));
    body.append(char(0));
    body.append(char(1));
    body.append(char(0));
    const char *rn = "K_OK";
    body.append(char(4)); body.append(rn, 4);
    body.append(char(2)); body.append(char(0));
    body.append(char(1)); body.append(char(0));
    body.append(char(0)); body.append(char(0));
    const quint32 hash = udiag::crc32(
        reinterpret_cast<const quint8 *>(body.constData()), body.size());
    QByteArray out;
    out.append(char(0xD5)); out.append(char(0xB7));
    out.append(char(2)); out.append(char(0));
    for (int i = 0; i < 4; ++i)
        out.append(char((hash >> (8 * i)) & 0xFF));
    out.append(char(source & 0xFF)); out.append(char(source >> 8));
    out.append(char(seq & 0xFF)); out.append(char(seq >> 8));
    for (int i = 0; i < 8; ++i)
        out.append(char(0));
    out.append(char(0)); out.append(char(1));
    out.append(char(2));
    out.append('T');
    out.append('1');
    out.append(body);
    return out;
}

static QByteArray synthDataMsg(quint16 source, quint32 seq, quint64 timeUs,
                               quint16 adc, quint32 hash)
{
    QByteArray out;
    out.append(char(0xD5)); out.append(char(0xB7));
    out.append(char(2)); out.append(char(1));
    for (int i = 0; i < 4; ++i)
        out.append(char((hash >> (8 * i)) & 0xFF));
    out.append(char(source & 0xFF)); out.append(char(source >> 8));
    out.append(char(seq & 0xFF)); out.append(char(seq >> 8));
    for (int i = 0; i < 8; ++i)
        out.append(char((timeUs >> (8 * i)) & 0xFF));
    out.append(char(0)); out.append(char(2)); out.append(char(0));
    out.append(char(adc & 0xFF)); out.append(char(adc >> 8));
    return out;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-r54hang"));
    Theme::setLight(false);

    QByteArray body;
    body.append(char(0));
    body.append(char(1)); body.append(char(0));
    const char *fn = "ADC_A";
    body.append(char(5)); body.append(fn, 5);
    body.append(char(0));
    body.append(char(0)); body.append(char(0));
    body.append(char(16)); body.append(char(0));
    body.append(char(0));
    body.append(char(1));
    body.append(char(0));
    const char *rn = "K_OK";
    body.append(char(4)); body.append(rn, 4);
    body.append(char(2)); body.append(char(0));
    body.append(char(1)); body.append(char(0));
    body.append(char(0)); body.append(char(0));
    const quint32 kHash = udiag::crc32(
        reinterpret_cast<const quint8 *>(body.constData()), body.size());

    QTemporaryDir dir;
    // --- 1) большой .umrec: 12 УТР, каждая ~25 дгр/с, 40 минут ---
    // 40*60*25*12 = 720000 датаграмм (~1 час реального потока АРМ)
    // Слишком долго генерировать полностью → 8 минут потока:
    // 8*60*25*12 = 144000 дгр — уже достаточно для зависания.
    const int kDurSec = 8 * 60;
    const int kRate = 25;        // датаграмм/с на УТР
    const int kMods = 12;
    const QString path = dir.filePath(QStringLiteral("big.umrec"));
    {
        UmrecWriter w;
        w.start(path, 1000);
        // известные схемы в начало
        for (int m = 0; m < kMods; ++m)
            w.writeDatagram(synthSchemaMsg(quint16(m), 1), 0x0AFA0007,
                            30000, 12345, 1000);
        quint32 seq = 2;
        for (int tMs = 0; tMs < kDurSec * 1000; tMs += 1000 / kRate) {
            for (int m = 0; m < kMods; ++m) {
                w.writeDatagram(
                    synthDataMsg(quint16(m), seq++, quint64(tMs) * 1000,
                                 quint16((tMs / 40 + m) & 0xFFFF), kHash),
                    0x0AFA0007, 30000, 12345, 1000 + tMs * 1000);
            }
        }
        printf("сгенерирован %s: %llu датаграмм, %llu КБ\n",
               qPrintable(path), w.records(), w.bytesWritten() / 1024);
    }

    // --- 2) полный стек как в MainWindow + АКТИВНАЯ ЗАПИСЬ архива ---
    AppState state;
    state.setScheme(SchemeConfig::defaultScheme());
    UdpTelemetry udp;
    state.playback()->setUdpTelemetry(&udp);
    QObject::connect(&udp, &UdpTelemetry::batchReady,
                     &state, &AppState::applyPlaybackBatch);
    SchemeView view;
    view.rebuild(state.scheme(), &state);
    // запись архива ВКЛЮЧЕНА (у оператора она включена постоянно)
    state.setArchiveRoot(dir.filePath(QStringLiteral("arch")));
    state.setRecording(true);
    printf("запись архива активна: %s\n",
           state.isRecording() ? "да" : "НЕТ!");

    // --- 3) открыть .umrec, проиграть до конца, КЛИК НАЗАД ---
    QString err;
    if (!state.playback()->openSync(path, &err)) {
        printf("открытие не удалось: %s\nR54-HANG: FAIL\n",
               qPrintable(err));
        return 1;
    }
    QElapsedTimer tm;
    tm.start();
    state.playback()->play();
    state.playback()->seekTo(state.playback()->maxTime());
    app.processEvents();
    printf("прогон до конца при open+play: %lld мс\n", tm.elapsed());

    // КЛИК ПО ПОЛЗУНКУ НАЗАД — глубокий откат (30% и 60% файла):
    // реальный клик по дорожке ползунка в середине/начале
    qint64 worst = 0, total = 0;
    const int N = 4;
    const qint64 dur = qint64(state.playback()->duration());
    const qint64 stops[4] = { dur / 10, dur * 3 / 10,
                              dur / 20, dur * 6 / 10 };
    for (int i = 0; i < N; ++i) {
        tm.start();
        state.playback()->seekTo(state.playback()->minTime()
                                 + quint64(stops[i]));
        const qint64 ms = tm.elapsed();
        worst = qMax(worst, ms);
        total += ms;
        app.processEvents();
        printf("  клик-назад #%d (на +%lld c): %lld мс\n",
               i, stops[i] / 1000, ms);
    }
    // сколько записей попало в .utar от прогона (дублирование!)
    qint64 utarSz = 0;
    const QString dayDir = dir.filePath(QStringLiteral("arch"))
        + QStringLiteral("/2026-11-25");
    QDir dd(dayDir);
    const auto utars = dd.entryList(
        QStringList() << QStringLiteral("*.utrar"));
    for (const QString &u : utars)
        utarSz += QFileInfo(dd.filePath(u)).size();
    printf("средний %lld мс, худший %lld мс; .utar от прогона: %lld КБ\n",
           total / N, worst, utarSz / 1024);

    int aliveCnt = 0;
    for (int m = 1; m <= 12; ++m)
        if (state.isAlive(state.utr(m)))
            ++aliveCnt;
    printf("после отката живых модулей: %d из 12\n", aliveCnt);

    // до фикса зависание = секунды; после — сотни мс максимум
    const bool ok = worst < 1200 && aliveCnt >= 10;
    printf("R54-HANG: %s\n", ok ? "OK" : "FAIL");
    return ok ? 0 : 1;
}
