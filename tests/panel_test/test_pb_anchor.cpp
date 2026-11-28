// Автотест ЯКОРЯ НАЧАЛА ВОСПРОИЗВЕДЕНИЯ при открытии/переключении файлов
// архива (замечание оператора: «при переключении на другой файл архива
// теряется на некоторое время связь — все модули magenta»).
//
// Причина: начало часового файла может быть «мёртвым воздухом» — сетевые
// события и ПУСТЫЕ полные снимки, пока устройства не заработали. Позиция
// ставилась на первую запись файла, и до ближайшего снимка с данными все
// модули висели «НЕТ ДАННЫХ» (magenta) — при пустом начале в десятки
// секунд. Теперь PlaybackDriver::open ищет якорь — первый непустой FULL
// (или первую дельту) — и применяет его СРАЗУ: модули из записи видны
// сразу после открытия, позиция переносится к первым данным.
//
// Сценарий:
//   A) файл с данными от начала — позиция = первый снимок (≈ начало);
//   B) ПЕРЕКЛЮЧЕНИЕ на файл с «мёртвым воздухом» 30 с (сетевые события,
//      пустые FULL, затем данные) — сразу после open(): позиция у первых
//      данных (не у начала файла), модули записи живы, модулей прошлого
//      файла в отображении нет (сброс отображения сохранён);
//   C) файл вообще без данных — честное «НЕТ ДАННЫХ», позиция = начало.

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

// Синтетическая запись архива: FULL (список УТР, может быть ПУСТЫМ),
// дельта одного УТР или сетевое событие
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
    const QByteArray nm = QStringLiteral("тест-якорь-архива").toUtf8();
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
                // дельта одного УТР (модуль продублирован в заголовке записи)
                ArchiveWriter::serializeUtr(
                    ps, r.utrs.isEmpty() ? utr::UtrData() : r.utrs.first());
                break;
            }
            case SynthRec::NetEvent: {
                type = 3;
                ps << quint8(2) << quint8(0) << quint16(0);   // «начало записи»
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

    // A: данные от начала (первая запись — непустой FULL)
    writeUtar(fileA, {
        { SynthRec::Full, ms(day, QTime(1, 0, 0)), 0, { synthUtr(5, 1, 100) } },
        { SynthRec::Delta, ms(day, QTime(1, 0, 30)), 5, { synthUtr(5, 2, 110) } },
    });
    // B: «мёртвый воздух» 30 с — сетевое событие и ДВА ПУСТЫХ FULL,
    //    затем дельта и непустой FULL (как будто УТР заработали позже)
    writeUtar(fileB, {
        { SynthRec::NetEvent, ms(day, QTime(2, 0, 0)), 0, {} },
        { SynthRec::Full, ms(day, QTime(2, 0, 1)), 0, {} },
        { SynthRec::Full, ms(day, QTime(2, 0, 11)), 0, {} },
        { SynthRec::Delta, ms(day, QTime(2, 0, 30, 0)), 6,
            { synthUtr(6, 3, 120) } },
        { SynthRec::Full, ms(day, QTime(2, 0, 30, 200)), 0,
            { synthUtr(6, 4, 121), synthUtr(7, 5, 130) } },
    });
    // C: записей с данными нет вовсе
    writeUtar(fileC, {
        { SynthRec::NetEvent, ms(day, QTime(3, 0, 0)), 0, {} },
        { SynthRec::Full, ms(day, QTime(3, 0, 10)), 0, {} },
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

    // Живые данные 12 УТР — как при реальной работе (переключение архива
    // не должно «терять связь» и после возврата из архива)
    for (int i = 1; i <= 40; ++i)
        for (int m = 1; m <= 12; ++m)
            state.applyLiveBatch(makeBatch(m, i, 100 + i));
    app.processEvents();

    // --- A) Файл с данными от начала ------------------------------
    {
        QString err;
        expect("A: файл с данными открылся",
               state.playback()->openSync(fileA, &err));
        expect("A: позиция у первого снимка (начало файла)",
               state.playback()->position()
                   == quint64(ms(day, QTime(1, 0, 0))));
        expect("A: УТР 5 сразу применён", state.hasUtr(5));
        expect("A: УТР 5 жив", state.isAlive(state.utr(5)));
        state.playback()->close();
    }
    app.processEvents();

    // --- B) Переключение на файл с «мёртвым воздухом» 30 с --------
    {
        // сначала снова открываем A (как просмотр первого файла)
        QString err;
        state.playback()->openSync(fileA, &err);
        app.processEvents();

        // ПЕРЕКЛЮЧЕНИЕ (как двойной щелчок по дереву архива)
        expect("B: файл с мёртвым началом открылся",
               state.playback()->openSync(fileB, &err));
        // Раньше: позиция = 02:00:00, ничего не применено — все модули
        // magenta до 02:00:30. Теперь: якорь на первом непустом FULL.
        expect("B: позиция перенесена к первым данным (02:00:30.2), "
               "а не к началу файла",
               state.playback()->position()
                   == quint64(ms(day, QTime(2, 0, 30, 200))));
        expect("B: УТР 6 (из записи) сразу в отображении", state.hasUtr(6));
        expect("B: УТР 7 (из записи) сразу в отображении", state.hasUtr(7));
        expect("B: УТР 6 жив сразу после открытия",
               state.isAlive(state.utr(6)));
        expect("B: УТР 7 жив сразу после открытия",
               state.isAlive(state.utr(7)));
        // отображение принадлежит ТОЛЬКО новому файлу (сброс сохранён)
        expect("B: УТР 5 (из прошлого файла) сброшен", !state.hasUtr(5));
        expect("B: отображение = 2 УТР из записи",
               state.modules().size() == 2);
        state.playback()->close();
    }
    app.processEvents();

    // --- C) Файл без данных вовсе ---------------------------------
    {
        QString err;
        expect("C: файл без данных открылся",
               state.playback()->openSync(fileC, &err));
        expect("C: позиция = начало файла (данных нет — честно)",
               state.playback()->position()
                   == quint64(ms(day, QTime(3, 0, 0))));
        expect("C: отображение пусто (НЕТ ДАННЫХ)", state.modules().isEmpty());
        state.playback()->close();
    }
    app.processEvents();

    // После закрытия архива живые данные возвращаются
    int aliveAfter = 0;
    for (int m = 1; m <= 12; ++m)
        if (state.hasUtr(m) && state.isAlive(state.utr(m))) ++aliveAfter;
    expect("после закрытия архива живые 12 УТР возвращены",
           aliveAfter == 12);

    qInfo("ИТОГ: ошибок %d", failures);
    printf(failures == 0 ? "PB ANCHOR TEST: OK\n"
                         : "PB ANCHOR TEST: FAILED\n");
    return failures == 0 ? 0 : 1;
}
