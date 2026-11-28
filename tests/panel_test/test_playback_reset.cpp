// Автотест сброса отображаемого состояния при открытии архива
// (замечание оператора): при воспроизведении архива места, где в сети
// было только 2 УТР, остальные УТР схемы обязаны показывать
// «НЕТ ДАННЫХ» (magenta), а не оставаться «живыми».
//
// Регрессия: PlaybackDriver::open не сбрасывал отображаемое состояние.
// Живое зеркало с метками РЕАЛЬНОГО времени оставалось в m_utrs, а
// архивное воспроизведение проверяет TTL по ВИРТУАЛЬНЫМ часам архива
// (обычно раньше реальных) — защита «данные из будущего» считала такие
// модули свежими бесконечно, и они не становились magenta.
//
// Сценарий:
//   1) живые данные по всем 12 УТР схемы (как с эмулятором) — все живы;
//   2) открывается архив, в котором есть записи ТОЛЬКО УТР 2;
//   3) в отображении остаётся только УТР 2 (остальные — «НЕТ ДАННЫХ»),
//      даже когда живая телеметрия продолжает приходить;
//   4) закрытие архива возвращает живые данные всех 12 УТР.

#include "AppState.h"
#include "ArchiveWriter.h"
#include "TelemetryTypes.h"
#include "Theme.h"

#include <QApplication>
#include <QDataStream>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>

// Запись синтетического архива (формат — см. ArchiveWriter.h)
struct SynthRec {
    qint64 wallMs = 0;
    int module = 0;
    utr::UtrData d;
    bool full = false;
};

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
        c.pvsA = true;                       // полярность «+»
        c.state = 2;                         // recv
        if (i == utr::ChKOk || i == utr::ChNOn) {
            c.hasAdc = true;
            c.adcA = c.adcB = qint16(adcA);
        }
    }
    return d;
}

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
    const QByteArray nm = QStringLiteral("тест-сброс-архива").toUtf8();
    memcpy(hdr.data() + 32, nm.constData(), qMin<size_t>(47, size_t(nm.size())));
    f.write(hdr);

    for (const SynthRec &r : recs) {
        QByteArray payload;
        QDataStream ps(&payload, QIODevice::WriteOnly);
        ps.setByteOrder(QDataStream::LittleEndian);
        if (r.full) {
            ps << quint32(1) << quint8(r.module);
            ArchiveWriter::serializeUtr(ps, r.d);
        } else {
            ArchiveWriter::serializeUtr(ps, r.d);
        }
        QByteArray rhdr(12, 0);
        QDataStream rs(&rhdr, QIODevice::WriteOnly);
        rs.setByteOrder(QDataStream::LittleEndian);
        rs << quint8(r.full ? 1 : 2) << quint8(r.full ? 0 : r.module)
           << quint16(payload.size()) << quint64(r.wallMs);
        f.write(rhdr);
        f.write(payload);
    }
    f.close();
}

static qint64 ms(const QDate &d, const QTime &t)
{
    return QDateTime(d, t).toMSecsSinceEpoch();
}

// Живой пакет телеметрии одного модуля (К/ОК с током)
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

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(false);

    // --- Синтетический архив: записи ТОЛЬКО УТР 2 ------------------------
    // (место, где в сети было только 2 УТР: молчащие модули в запись
    // не попадают — ArchiveWriter пишет только живые)
    QTemporaryDir tmp;
    const QString root = tmp.path() + QStringLiteral("/archive");
    const QDate day(2026, 3, 6);
    const QString archPath =
        root + QStringLiteral("/2026-03-06/01h.utrar");
    writeUtar(archPath, {
        { ms(day, QTime(1, 0, 0)), 2, synthUtr(2, 1, 100), true },
        { ms(day, QTime(1, 1, 0)), 2, synthUtr(2, 2, 120), false },
        { ms(day, QTime(1, 2, 0)), 2, synthUtr(2, 3, 140), false },
    });

    AppState state;
    state.setScheme(SchemeConfig::defaultScheme());
    state.setArchiveRoot(root);

    int failures = 0;
    auto expect = [&](const char *what, bool cond) {
        if (!cond) {
            ++failures;
            qWarning("ОШИБКА: %s", what);
        } else {
            qInfo("ok: %s", what);
        }
    };

    // --- 1) Живые данные по всем 12 УТР (как с эмулятором) --------------
    for (int i = 1; i <= 40; ++i)
        for (int m = 1; m <= 12; ++m)
            state.applyLiveBatch(makeBatch(m, i, 100 + i));
    app.processEvents();
    int aliveBefore = 0;
    for (int m = 1; m <= 12; ++m)
        if (state.hasUtr(m) && state.isAlive(state.utr(m))) ++aliveBefore;
    qInfo("до открытия архива: живых УТР %d из 12", aliveBefore);
    expect("до открытия архива все 12 УТР живы (живые данные)",
           aliveBefore == 12);

    // --- 2) Открыть архив с записью только УТР 2 ------------------------
    QString err;
    expect("архив открылся",
           state.playback()->openSync(archPath, &err));
    if (!err.isEmpty())
        qInfo("ошибка открытия: %s", qPrintable(err));

    // --- 3) Отображение принадлежит архиву: жив только УТР 2 ------------
    // (до исправления в m_utrs оставались живые метки реального времени,
    //  и защита «данные из будущего» держала все 12 «живыми»)
    expect("УТР 2 (есть в архиве) присутствует в отображении",
           state.hasUtr(2));
    expect("УТР 2 жив по архивным данным",
           state.isAlive(state.utr(2)));
    int staleShown = 0;
    for (int m = 1; m <= 12; ++m) {
        if (m == 2) continue;
        if (state.hasUtr(m)) {
            ++staleShown;
            qWarning("УТР %d остался в отображении (данных в архиве нет)",
                     m);
        }
    }
    qInfo("после открытия архива: УТР в отображении %d",
          int(state.modules().size()));
    expect("остальные 10 УТР сброшены в «НЕТ ДАННЫХ» (magenta)",
           staleShown == 0 && state.modules().size() == 1);

    // Проигрываем до конца, НЕ прерывая живой приём (как в реальной
    // работе: живая телеметрия идёт одновременно с просмотром архива).
    // Прожитие пустых слотов не должно «оживляться» живыми данными.
    state.playback()->setSpeed(8.0);
    state.playback()->play();
    int liveSeq = 41;
    QTimer feed;
    feed.setInterval(400);
    QObject::connect(&feed, &QTimer::timeout, &feed, [&]() {
        for (int m = 1; m <= 12; ++m)
            state.applyLiveBatch(makeBatch(m, liveSeq, 100 + liveSeq));
        ++liveSeq;
    });
    feed.start();
    QTimer poll;
    poll.setInterval(100);
    QObject::connect(&poll, &QTimer::timeout, &poll, [&]() {
        if (state.playback()->position() >= state.playback()->maxTime()) {
            poll.stop();
            feed.stop();
            app.quit();
        }
    });
    poll.start();
    QTimer::singleShot(30000, &app, [&]() {
        qWarning("таймаут: воспроизведение не дошло до конца");
        app.exit(1);
    });
    const int rc = app.exec();
    if (rc != 0) {
        printf("PB RESET TEST: FAILED\n");
        return 1;
    }
    int aliveDuring = 0;
    for (int m = 1; m <= 12; ++m)
        if (state.hasUtr(m) && state.isAlive(state.utr(m))) ++aliveDuring;
    qInfo("во время воспроизведения (живой приём идёт): живых УТР %d "
          "(ожидался 1)", aliveDuring);
    expect("во время воспроизведения жив только УТР 2 (архив), "
           "живые данные отображение не занимают",
           aliveDuring == 1 && state.hasUtr(2));

    // --- 4) Закрытие архива возвращает живые данные ----------------------
    state.playback()->close();
    app.processEvents();
    int aliveAfter = 0;
    for (int m = 1; m <= 12; ++m)
        if (state.hasUtr(m) && state.isAlive(state.utr(m))) ++aliveAfter;
    qInfo("после закрытия архива: живых УТР %d из 12", aliveAfter);
    expect("после закрытия архива живые данные всех 12 УТР возвращены",
           aliveAfter == 12);

    qInfo("ИТОГ: ошибок %d", failures);
    printf(failures == 0 ? "PB RESET TEST: OK\n"
                         : "PB RESET TEST: FAILED\n");
    return failures == 0 ? 0 : 1;
}
