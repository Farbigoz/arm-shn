// v1.3: безопасность контроля (ревью, блок 1):
//   1. воспроизведение архива .umrec НЕ попадает в живое состояние
//      (реле и строка состояния работают по живому приёму);
//   2. живые часы контроля — монотонные (liveNowMs);
//   3. ошибки конфигурации видны (AppConfig::errors, arm_link);
//   4. схема не загружена — это ошибка контроля (реле тревожит).
#include <QApplication>
#include <QDateTime>
#include <QFile>
#include <QTemporaryDir>
#include <cstdio>

#include "AppConfig.h"
#include "AppState.h"
#include "RelayController.h"
#include "SchemeConfig.h"
#include "UdpTelemetry.h"
#include "Umrec.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-66s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

// --- udiag-сообщения (как в r49_probe; CRC-32 настоящий) -------------------
static quint32 crc32buf(const char *d, int n)
{
    static quint32 table[256];
    static bool init = false;
    if (!init) {
        for (quint32 k = 0; k < 256; ++k) {
            quint32 c = k;
            for (int b = 0; b < 8; ++b)
                c = (c >> 1) ^ ((c & 1u) ? 0xEDB88320u : 0u);
            table[k] = c;
        }
        init = true;
    }
    quint32 crc = 0xFFFFFFFFu;
    const quint8 *p = reinterpret_cast<const quint8 *>(d);
    for (int i = 0; i < n; ++i)
        crc = table[(crc ^ p[i]) & 0xFFu] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

static QByteArray synthSchemaBody(quint32 *hashOut)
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
    if (hashOut)
        *hashOut = crc32buf(body.constData(), body.size());
    return body;
}

static QByteArray schemaMsg(const QByteArray &body, quint32 hash, quint16 source)
{
    QByteArray out;
    out.append(char(0xD5)); out.append(char(0xB7));
    out.append(char(2)); out.append(char(0));
    for (int i = 0; i < 4; ++i)
        out.append(char((hash >> (8 * i)) & 0xFF));
    out.append(char(source & 0xFF)); out.append(char(source >> 8));
    out.append(char(1)); out.append(char(0));
    for (int i = 0; i < 8; ++i)
        out.append(char(0));
    out.append(char(0)); out.append(char(1));
    out.append(char(2)); out.append(char('T')); out.append(char('1'));
    out.append(body);
    return out;
}

static QByteArray dataMsg(quint16 source, quint32 seq, quint64 timeUs,
                          quint32 hash, quint16 adc)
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

static QString writeFile(const QTemporaryDir &dir, const char *name,
                         const QByteArray &text)
{
    const QString p = dir.filePath(QString::fromLatin1(name));
    QFile f(p);
    f.open(QIODevice::WriteOnly);
    f.write(text);
    return p;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-safety"));
    const SchemeConfig cfg = SchemeConfig::defaultScheme();
    QTemporaryDir dir;

    // ===== 1. Воспроизведение не трогает живое состояние =====
    {
        AppState state;
        state.setScheme(cfg);
        // Файл: модуль 7 (источник 6) с начала, модуль 9 (источник 8) —
        // только со второй половины записи
        quint32 hash = 0;
        const QByteArray body = synthSchemaBody(&hash);
        const QString path = dir.filePath(QStringLiteral("safety.umrec"));
        {
            UmrecWriter w;
            w.start(path, 1000000);
            w.writeDatagram(schemaMsg(body, hash, 6), 0x0AFA0007, 30000, 12345, 1000000);
            w.writeDatagram(schemaMsg(body, hash, 8), 0x0AFA0009, 30000, 12345, 1000000);
            for (int i = 0; i < 80; ++i) {
                const qint64 t = 1000000 + qint64(i) * 100000;
                w.writeDatagram(dataMsg(6, quint16(2 + i), quint64(1000 + i) * 1000,
                                        hash, quint16(100 + i)),
                                0x0AFA0007, 30000, 12345, t);
                if (i >= 40)
                    w.writeDatagram(dataMsg(8, quint16(2 + i), quint64(1000 + i) * 1000,
                                            hash, quint16(200 + i)),
                                    0x0AFA0009, 30000, 12345, t);
            }
            w.stop();
        }
        QString err;
        check("1: файл .umrec открыт", state.playback()->openSync(path, &err));
        state.playback()->play();
        state.playback()->seekTo(state.playback()->maxTime());
        app.processEvents();
        check("1: на схеме (архив) УТР 7 и УТР 9 есть",
              state.hasUtr(7) && state.hasUtr(9));
        check("1: в зеркале воспроизведения УТР 7 и УТР 9 есть",
              state.playbackUtrs().contains(7) && state.playbackUtrs().contains(9));
        check("1: живое состояние архивных УТР НЕ содержит",
              !state.liveUtrs().contains(7) && !state.liveUtrs().contains(9));

        // Живой УТР 3 во время воспроизведения — только в живом
        TelemetryBatch live;
        TelemetryBatch::UdiagLine l;
        l.module = 3;
        l.msgSeq = 5;
        l.chIdx = 0;
        live.lines << l;
        state.applyLiveBatch(live);
        check("1: живой УТР 3 во время архива — в живом состоянии",
              state.liveUtrs().contains(3));
        check("1: живой УТР 3 во время архива — НЕ на схеме архива",
              !state.hasUtr(3));
        check("1: живой УТР 3 — свежий по живым часам",
              utr::utrAlive(state.liveUtrs().value(3), state.liveNowMs(),
                            state.settings().ttlMs));

        // Перемотка в начало: УТР 9 в файле ещё не было — со схемы убран
        state.playback()->seekTo(state.playback()->minTime());
        app.processEvents();
        check("1: перемотка в начало — УТР 9 (появляется позже) на схеме нет",
              !state.hasUtr(9) && state.hasUtr(7));

        // Закрытие: на схеме снова живое, архивных модулей нет
        state.playback()->close();
        app.processEvents();
        check("1: после закрытия архива — на схеме живой УТР 3",
              state.hasUtr(3));
        check("1: после закрытия архива — архивных УТР 7/9 на схеме нет",
              !state.hasUtr(7) && !state.hasUtr(9));
    }

    // ===== 2. Монотонные живые часы =====
    {
        AppState state;
        const quint64 a = state.liveNowMs();
        const quint64 wall = quint64(QDateTime::currentMSecsSinceEpoch());
        check("2: liveNowMs привязан к стенному времени запуска (±2 с)",
              qAbs(qint64(a) - qint64(wall)) < 2000);
        check("2: без архива nowMs() = живые часы",
              qAbs(qint64(state.nowMs()) - qint64(state.liveNowMs())) < 50);
    }

    // ===== 3. Ошибки конфигурации =====
    {
        const AppConfig bad = AppConfig::load(writeFile(dir, "bad.json",
            "{ \"relay\": { \"enable\": true, }, }"));
        check("3: битый JSON — ошибка конфигурации", !bad.errors.isEmpty());
        check("3: битый JSON — реле выключено (умолчание)", !bad.relay.enabled);

        const AppConfig str = AppConfig::load(writeFile(dir, "str.json",
            "{ \"relay\": { \"enable\": \"true\" } }"));
        check("3: relay.enable строкой — ошибка конфигурации",
              !str.errors.isEmpty());

        const AppConfig arr = AppConfig::load(writeFile(dir, "arr.json", "[1, 2]"));
        check("3: корень JSON не объект — ошибка конфигурации",
              !arr.errors.isEmpty());

        const AppConfig none = AppConfig::load(dir.filePath(
            QStringLiteral("no-such-file.json")));
        check("3: файла нет — ошибка конфигурации", !none.errors.isEmpty());

        const AppConfig ok = AppConfig::load(writeFile(dir, "ok.json",
            "{ \"relay\": { \"enable\": false } }"));
        check("3: верный конфиг — ошибок нет", ok.errors.isEmpty());

        // arm_link: соседние по кольцу — верно, несоседние — ошибка
        QVector<int> ring;
        for (const SchemeObject &o : cfg.objects)
            for (const UtrDesc &u : o.utrs)
                ring << u.module;
        SchemeConfig s = cfg;
        s.armLinkA = ring.last();
        s.armLinkB = ring.first();
        check("3: arm_link [последний, первый] — верно", s.armLinkError().isEmpty());
        s.armLinkA = ring.first();
        s.armLinkB = ring.at(2);
        check("3: arm_link из несоседних УТР — ошибка", !s.armLinkError().isEmpty());
        s.armLinkA = 0;
        s.armLinkB = 0;
        s.armLinkMalformed = true;
        check("3: arm_link не пара — ошибка", !s.armLinkError().isEmpty());
    }

    // ===== 4. Схема не загружена — тревога =====
    {
        AppState state;   // схема не задана (valid = false)
        RelayController relay(&state);
        RelayController::Config rc;
        rc.enabled = true;
        rc.mock = true;
        rc.checkMs = 200;
        relay.applyConfig(rc);
        check("4: схемы нет — реле в тревоге", relay.alarm());
        check("4: схемы нет — причина «схема перегона не загружена»",
              relay.noScheme() && !relay.errors().isEmpty());
        check("4: мок-реле открыто — устройство не «недоступно»",
              !relay.deviceMissing());
    }

    // ===== 5. Запись архива не началась — видно и повторяется =====
    {
        AppState state;
        state.setScheme(cfg);
        // Корень архива — обычный ФАЙЛ: папку в нём не создать
        const QString notDir = writeFile(dir, "not-a-dir", "x");
        state.setArchiveRoot(notDir);
        state.setRecording(true);
        check("5: запись не началась — isRecording() = false",
              !state.isRecording());
        check("5: причина видна (recordingFault)",
              !state.recordingFault().isEmpty());
        state.setRecording(false);
        check("5: запись выключена — причина сброшена",
              state.recordingFault().isEmpty());
        // Нормальный каталог — запись идёт, причины нет
        state.setArchiveRoot(dir.filePath(QStringLiteral("arch")));
        state.setRecording(true);
        check("5: рабочий каталог — запись идёт", state.isRecording());
        check("5: рабочий каталог — причины нет", state.recordingFault().isEmpty());
        state.setRecording(false);
    }

    if (fails == 0) {
        printf("SAFETY: OK\n");
        return 0;
    }
    printf("SAFETY: FAILED (%d)\n", fails);
    return 1;
}
