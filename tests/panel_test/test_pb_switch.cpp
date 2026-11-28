// Автотест БЕСШОВНОГО ПЕРЕКЛЮЧЕНИЯ файлов архива (замечание оператора:
// «при переключении на другой файл архива теряется связь — все модули
// magenta, журнал пишет "Выход в оперативный режим" и дюжину сообщений
// "связь восстановлена (архив)"»).
//
// Проверяется:
//   A) первое открытие архива — без сообщений «связь восстановлена»;
//   B) переключение A→B — БЕЗ сигнала stopped (не было выхода в
//      оперативный режим), с сигналом fileSwitched, позиция у якоря B,
//      12 УТР живы, ноль «восстановлена»;
//   C) переключение на файл, где в записи только 6 УТР — отображение
//      сбрасывается до 6, по-прежнему без «восстановлена»;
//   D) РЕАЛЬНЫЕ переходы продолжают журналироваться: потеря данных
//      по TTL после перемотки в «пустоту» и возврат данных;
//   E) неудачное переключение — честный возврат в оперативный режим
//      (stopped излучён, живые данные возвращены);
//   F) настоящее закрытие — тоже выход в оперативный режим (stopped).

#include "AppState.h"
#include "ArchiveWriter.h"
#include "TelemetryTypes.h"
#include "Theme.h"

#include <QApplication>
#include <QDataStream>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>

static utr::UtrData synthUtr(int module, int seq, int adcA)
{
    utr::UtrData d;
    d.module = module;
    d.lastSeq = seq;
    d.packets = quint64(seq) * 10;
    d.hasLogic = true;
    d.fsm = 3;
    for (int i = 0; i < utr::ChCount; ++i) {
        utr::ChannelData &c = d.ch[i];
        c.seq = seq;
        c.devTime = quint32(seq) * 200;
        c.halStatus = c.ethStatus = utr::StPosU;
        c.pvsA = true;
        c.state = 2;
        if (i == utr::ChKOk || i == utr::ChNOn) {
            c.hasAdc = true;
            c.adcA = c.adcB = qint16(adcA);
        }
    }
    return d;
}

struct SynthRec {
    enum Kind { Full, Delta, NetEvent } kind = Full;
    qint64 wallMs = 0;
    int module = 0;
    QList<utr::UtrData> utrs;
};

static void writeUtar(const QString &path, const QList<SynthRec> &recs)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        qWarning("не удалось создать %s", qPrintable(path));
        return;
    }
    QByteArray hdr(96, 0);
    hdr.replace(0, 4, "UTAR");
    QDataStream hs(&hdr, QIODevice::WriteOnly);
    hs.setByteOrder(QDataStream::LittleEndian);
    hs.device()->seek(4);
    hs << quint16(2) << quint16(96);   // v2: блок УТР с полями udiag
    hs.device()->seek(16);
    hs << quint64(recs.isEmpty() ? 0 : recs.first().wallMs);
    const QByteArray nm = QStringLiteral("тест-переключение-архива").toUtf8();
    memcpy(hdr.data() + 32, nm.constData(), qMin<size_t>(47, size_t(nm.size())));
    f.write(hdr);

    for (const SynthRec &r : recs) {
        QByteArray payload;
        QDataStream ps(&payload, QIODevice::WriteOnly);
        ps.setByteOrder(QDataStream::LittleEndian);
        quint8 type = 0, module = 0;
        switch (r.kind) {
            case SynthRec::Full: {
                type = 1;
                ps << quint32(r.utrs.size());
                for (const utr::UtrData &u : r.utrs) {
                    ps << quint8(u.module);
                    ArchiveWriter::serializeUtr(ps, u);
                }
                break;
            }
            case SynthRec::Delta: {
                type = 2;
                module = quint8(r.module);
                ArchiveWriter::serializeUtr(
                    ps, r.utrs.isEmpty() ? utr::UtrData() : r.utrs.first());
                break;
            }
            case SynthRec::NetEvent: {
                type = 3;
                ps << quint8(2) << quint8(0) << quint16(0);
                break;
            }
        }
        QByteArray rhdr(12, 0);
        QDataStream rs(&rhdr, QIODevice::WriteOnly);
        rs.setByteOrder(QDataStream::LittleEndian);
        rs << type << module << quint16(payload.size()) << quint64(r.wallMs);
        f.write(rhdr);
        f.write(payload);
    }
    f.close();
}

static qint64 ms(const QDate &d, const QTime &t)
{
    return QDateTime(d, t).toMSecsSinceEpoch();
}

// Живой пакет телеметрии одного модуля
static TelemetryBatch makeBatch(int module, int seq, int adc)
{
    TelemetryBatch b;
    TelemetryBatch::UdiagLine l;
    l.module = module;
    l.chIdx = utr::ChKOk;
    l.msgSeq = seq;
    l.data.devTime = quint32(seq * 50);
    l.data.state = 3;
    l.data.adcA = adc;
    l.data.adcB = adc / 2;
    l.data.hasAdc = true;
    l.data.pvsA = true;
    b.lines.append(l);
    return b;
}

// Ждать ms миллисекунд с работающей петлей событий (тики TTL-детектора)
static void waitMs(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(false);

    QTemporaryDir tmp;
    const QString root = tmp.path() + QStringLiteral("/archive");
    const QDate day(2026, 3, 6);
    const QString fileA = root + QStringLiteral("/2026-03-06/01h.utrar");
    const QString fileB = root + QStringLiteral("/2026-03-06/02h.utrar");
    const QString fileC = root + QStringLiteral("/2026-03-06/03h.utrar");

    // A и B: 12 УТР от начала файла (якорь — первый FULL)
    QList<utr::UtrData> twelve;
    for (int m = 1; m <= 12; ++m)
        twelve << synthUtr(m, 1, 100 + m);
    writeUtar(fileA, {
        { SynthRec::Full, ms(day, QTime(1, 0, 0)), 0, twelve },
        { SynthRec::Delta, ms(day, QTime(1, 0, 30)), 3, { synthUtr(3, 2, 111) } },
    });
    writeUtar(fileB, {
        { SynthRec::Full, ms(day, QTime(2, 0, 0)), 0, twelve },
        { SynthRec::Delta, ms(day, QTime(2, 0, 30)), 4, { synthUtr(4, 2, 121) } },
    });
    // C: 6 УТР на якоре, пауза 10 минут (пустота), затем дельта 7-го
    // и FULL с семью УТР — моделирует реальную потерю и возврат данных
    QList<utr::UtrData> six;
    for (int m = 1; m <= 6; ++m)
        six << synthUtr(m, 1, 200 + m);
    QList<utr::UtrData> seven = six;
    seven << synthUtr(7, 2, 277);
    writeUtar(fileC, {
        { SynthRec::Full, ms(day, QTime(3, 0, 0)), 0, six },
        { SynthRec::Delta, ms(day, QTime(3, 10, 0)), 7, { synthUtr(7, 3, 278) } },
        { SynthRec::Full, ms(day, QTime(3, 10, 30)), 0, seven },
    });

    AppState state;
    state.setScheme(SchemeConfig::defaultScheme());
    state.setArchiveRoot(root);
    // Живые УТР не должны теряться за время теста (много waitMs)
    state.settings().ttlMs = 60000;

    int failures = 0;
    auto expect = [&](const char *what, bool cond) {
        if (!cond) {
            ++failures;
            qWarning("ОШИБКА: %s", what);
        } else {
            qInfo("ok: %s", what);
        }
    };

    // Счётчики сигналов драйвера и сообщения журнала архива
    int stoppedCount = 0, switchedCount = 0;
    QStringList archiveMsgs;
    QString lastSwitchPath;
    QObject::connect(state.playback(), &PlaybackDriver::stopped,
                     [&]() { ++stoppedCount; });
    QObject::connect(state.playback(), &PlaybackDriver::fileSwitched,
                     [&](const QString &p) { ++switchedCount; lastSwitchPath = p; });
    QObject::connect(&state, &AppState::archiveEventMessage,
                     [&](const QString &m) { archiveMsgs << m; });
    auto restoredMsgs = [&]() {
        int n = 0;
        for (const QString &s : archiveMsgs)
            if (s.contains(QStringLiteral("связь восстановлена"))) ++n;
        return n;
    };
    auto lostMsgs = [&]() {
        int n = 0;
        for (const QString &s : archiveMsgs)
            if (s.contains(QStringLiteral("данные не приходят"))) ++n;
        return n;
    };

    // Живые данные 12 УТР — как при реальной работе
    for (int i = 1; i <= 40; ++i)
        for (int m = 1; m <= 12; ++m)
            state.applyLiveBatch(makeBatch(m, i, 100 + i));
    app.processEvents();

    // --- A) Первое открытие файла A: без «восстановлена»-спама -------
    {
        QString err;
        expect("A: файл открылся", state.playback()->openSync(fileA, &err));
        expect("A: stopped не излучался (выхода в оперативный режим не было)",
               stoppedCount == 0);
        waitMs(700);   // 2-3 тика TTL-детектора
        expect("A: сообщений «связь восстановлена» нет", restoredMsgs() == 0);
        expect("A: 12 УТР в отображении", state.modules().size() == 12);
    }

    // --- B) Переключение A→B: бесшовно --------------------------------
    {
        QString err;
        expect("B: переключение на другой файл удалось",
               state.playback()->openSync(fileB, &err));
        expect("B: stopped не излучался (режим не прерывался)",
               stoppedCount == 0);
        expect("B: fileSwitched излучён с путём нового файла",
               switchedCount == 1 && lastSwitchPath == fileB);
        expect("B: позиция у якоря B (02:00:00)",
               state.playback()->position()
                   == quint64(ms(day, QTime(2, 0, 0))));
        waitMs(700);
        expect("B: сообщений «связь восстановлена» нет (12 шт. не появилось)",
               restoredMsgs() == 0);
        expect("B: в отображении 12 УТР", state.modules().size() == 12);
        int alive = 0;
        for (int m : state.modules())
            if (state.isAlive(state.utr(m))) ++alive;
        expect("B: все 12 живы", alive == 12);
    }

    // --- C) Переключение B→C: в записи только 6 УТР --------------------
    {
        QString err;
        expect("C: переключение на файл с 6 УТР удалось",
               state.playback()->openSync(fileC, &err));
        expect("C: stopped не излучался", stoppedCount == 0);
        expect("C: fileSwitched излучен (второе переключение)",
               switchedCount == 2 && lastSwitchPath == fileC);
        waitMs(700);
        expect("C: «связь восстановлена» нет и для 6 УТР записи",
               restoredMsgs() == 0);
        expect("C: отображение сброшено до 6 УТР (остальные magenta)",
               state.modules().size() == 6);
    }

    // --- D) Реальные переходы продолжают журналироваться --------------
    {
        // Пустота 10 минут: после перемотки за 03:05 якорные данные
        // (03:00) старше TTL — модули теряются
        state.playback()->seekTo(quint64(ms(day, QTime(3, 5, 0))));
        waitMs(700);
        expect("D: потеря по TTL журналируется (6 сообщений)",
               lostMsgs() == 6);
        expect("D: восстановлений ещё нет", restoredMsgs() == 0);
        // Возврат данных: дельта 7-го и FULL@03:10:30
        state.playback()->seekTo(quint64(ms(day, QTime(3, 10, 31))));
        waitMs(700);
        expect("D: возврат данных журналируется (7 сообщений)",
               restoredMsgs() == 7);
    }

    // --- E) Неудачное переключение возвращает оперативный режим --------
    {
        QString err;
        expect("E: открыть несуществующий файл не удалось",
               !state.playback()->openSync(
                   root + QStringLiteral("/2026-03-06/99h.utrar"), &err));
        expect("E: stopped излучён (настоящий выход в оперативный режим)",
               stoppedCount == 1);
        waitMs(400);
        int alive = 0;
        for (int m = 1; m <= 12; ++m)
            if (state.hasUtr(m) && state.isAlive(state.utr(m))) ++alive;
        expect("E: живые 12 УТР возвращены на отображение", alive == 12);
    }

    // --- F) Настоящее закрытие — тоже выход в оперативный режим --------
    {
        QString err;
        expect("F: файл C открыт снова (обычное открытие)",
               state.playback()->openSync(fileC, &err));
        expect("F: это открытие, не переключение (fileSwitched не вырос)",
               switchedCount == 2);
        state.playback()->close();
        expect("F: stopped излучён при закрытии", stoppedCount == 2);
    }

    qInfo("ИТОГ: ошибок %d", failures);
    printf(failures == 0 ? "PB SWITCH TEST: OK\n"
                         : "PB SWITCH TEST: FAILED\n");
    return failures == 0 ? 0 : 1;
}
