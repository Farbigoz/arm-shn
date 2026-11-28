// Автотест кнопки «Перейти» панели архива (п.4): переход к заданному времени
// открывает НУЖНЫЙ часовой файл архива, а не только позицию внутри текущего.
//
// Сценарии (синтетический архив из трёх часовых файлов):
//   A) время внутри открытого файла — переход без смены файла;
//   B) время в другом файле        — файл открывается автоматически;
//   C) время в «дыре» между файлами — последний файл до времени, позиция
//      ограничивается его последней записью;
//   D) время позже всех данных      — последний файл, позиция = конец;
//   E) время раньше всех файлов    — первый файл, позиция = начало;
//   F) архив не открыт вовсе        — кнопка всё равно открывает нужный файл.

#include "AppState.h"
#include "ArchiveWriter.h"
#include "PlaybackPanel.h"
#include "Theme.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QDateTime>
#include <QDateTimeEdit>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPair>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>

#include <cstdio>

// Запись синтетического архива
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

// Запись одного файла архива (формат — см. ArchiveWriter.h)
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
    hs << quint16(1) << quint16(96);
    hs.device()->seek(16);
    hs << quint64(recs.isEmpty() ? 0 : recs.first().wallMs);
    const QByteArray nm = QStringLiteral("тест-переход").toUtf8();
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

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(false);

    // --- Синтетический архив: три часовых файла ---------------------------
    //   05.03 23h: записи 23:00 (FULL), 23:20, 23:40
    //   06.03 01h: записи 01:00 (FULL), 01:10, 01:30, 01:50   (00h — дыра)
    //   06.03 03h: записи 03:00 (FULL), 03:15
    QTemporaryDir tmp;
    const QString root = tmp.path() + QStringLiteral("/archive");
    const QDate day1(2026, 3, 5), day2(2026, 3, 6);
    writeUtar(root + QStringLiteral("/2026-03-05/23h.utrar"), {
        { ms(day1, QTime(23, 0, 0)),  5, synthUtr(5, 1, 100), true },
        { ms(day1, QTime(23, 20, 0)), 5, synthUtr(5, 2, 120), false },
        { ms(day1, QTime(23, 40, 0)), 5, synthUtr(5, 3, 140), false },
    });
    writeUtar(root + QStringLiteral("/2026-03-06/01h.utrar"), {
        { ms(day2, QTime(1, 0, 0)),  5, synthUtr(5, 4, 160), true },
        { ms(day2, QTime(1, 10, 0)), 5, synthUtr(5, 5, 180), false },
        { ms(day2, QTime(1, 30, 0)), 5, synthUtr(5, 6, 200), false },
        { ms(day2, QTime(1, 50, 0)), 5, synthUtr(5, 7, 220), false },
    });
    writeUtar(root + QStringLiteral("/2026-03-06/03h.utrar"), {
        { ms(day2, QTime(3, 0, 0)),  5, synthUtr(5, 8, 240), true },
        { ms(day2, QTime(3, 15, 0)), 5, synthUtr(5, 9, 260), false },
    });

    AppState state;
    state.setScheme(SchemeConfig::defaultScheme());
    state.setArchiveRoot(root);

    PlaybackPanel panel(&state);
    panel.refreshTree();
    panel.show();

    auto *pb = state.playback();
    auto *jumpTime = panel.findChild<QDateTimeEdit *>();
    if (!jumpTime) { qWarning("нет поля времени перехода"); printf("JUMP TEST: FAILED\n"); return 3; }

    // Дерево: открыть первый файл (23h) — как щелчок по дереву
    auto *tree = panel.findChild<QTreeWidget *>();
    if (!tree) { qWarning("нет дерева архива"); printf("JUMP TEST: FAILED\n"); return 4; }
    QTreeWidgetItem *first = nullptr;
    for (int i = 0; i < tree->topLevelItemCount() && !first; ++i)
        for (int k = 0; k < tree->topLevelItem(i)->childCount(); ++k)
            if (!tree->topLevelItem(i)->child(k)->data(0, Qt::UserRole).isNull()) {
                first = tree->topLevelItem(i)->child(k);
                break;
            }
    if (!first) { qWarning("в синтетическом архиве нет файлов"); printf("JUMP TEST: FAILED\n"); return 5; }
    const int totalFiles =
        [&tree]() {
            int n = 0;
            for (int i = 0; i < tree->topLevelItemCount(); ++i)
                n += tree->topLevelItem(i)->childCount();
            return n;
        }();
    qInfo("синтетический архив: %d файла", totalFiles);
    tree->setCurrentItem(first);
    QMetaObject::invokeMethod(&panel, "onTreeActivated", Q_ARG(int, 0));
    if (!pb->isOpen()) { qWarning("файл не открыт"); printf("JUMP TEST: FAILED\n"); return 6; }
    qInfo("открыт: %s", qPrintable(QFileInfo(pb->path()).fileName()));

    // Пауза: время прыжков не должно «уплывать» во время проверок
    pb->pause();

    auto jumpTo = [&](const QDateTime &dt) {
        jumpTime->setDateTime(dt);
        QMetaObject::invokeMethod(&panel, "onJump");
        // v1.0.4: открытие файла асинхронное — прокрутить события, пока
        // файл не станет готов (onReady применит отложенный переход).
        // Модель живого окна: между кликом и проверкой работает event loop
        QElapsedTimer wait;
        wait.start();
        while ((pb->isOpen() && !pb->isReady()) && wait.elapsed() < 30000)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    };
    auto pos = [&]() { return qint64(pb->position()); };
    int failures = 0;
    auto expect = [&](const char *what, bool cond) {
        if (!cond) {
            ++failures;
            qWarning("ОШИБКА: %s", what);
        } else {
            qInfo("ok: %s", what);
        }
    };

    // A) Внутри открытого файла: 23:30 → файл тот же, позиция ≈ 23:30
    jumpTo(QDateTime(day1, QTime(23, 30, 0)));
    expect("A: файл не сменился (23h)",
           QFileInfo(pb->path()).fileName() == QLatin1String("23h.utrar"));
    expect("A: позиция ≈ 23:30",
           qAbs(pos() - ms(day1, QTime(23, 30, 0))) < 2500);

    // B) Другой файл: 01:30 → открывается 01h, позиция ≈ 01:30
    jumpTo(QDateTime(day2, QTime(1, 30, 0)));
    expect("B: открыт 01h.utrar",
           QFileInfo(pb->path()).fileName() == QLatin1String("01h.utrar"));
    expect("B: позиция ≈ 01:30",
           qAbs(pos() - ms(day2, QTime(1, 30, 0))) < 2500);
    expect("B: данные применены (УТР 5 в состоянии)",
           state.hasUtr(5));

    // C) Дыра между файлами: 00:30 → последний файл до времени (23h),
    //    позиция ограничена его концом (23:40)
    jumpTo(QDateTime(day2, QTime(0, 30, 0)));
    expect("C: открыт 23h.utrar (последний до «дыры»)",
           QFileInfo(pb->path()).fileName() == QLatin1String("23h.utrar"));
    expect("C: позиция = конец файла 23:40",
           qAbs(pos() - ms(day1, QTime(23, 40, 0))) < 2500);

    // D) Позже всех данных: 05:00 → последний файл (03h), позиция = 03:15
    jumpTo(QDateTime(day2, QTime(5, 0, 0)));
    expect("D: открыт 03h.utrar (последний)",
           QFileInfo(pb->path()).fileName() == QLatin1String("03h.utrar"));
    expect("D: позиция = конец файла 03:15",
           qAbs(pos() - ms(day2, QTime(3, 15, 0))) < 2500);

    // E) Раньше всех файлов: 01.03 10:00 → первый файл (23h), позиция 23:00
    jumpTo(QDateTime(QDate(2026, 3, 1), QTime(10, 0, 0)));
    expect("E: открыт 23h.utrar (первый)",
           QFileInfo(pb->path()).fileName() == QLatin1String("23h.utrar"));
    expect("E: позиция = начало файла 23:00",
           qAbs(pos() - ms(day1, QTime(23, 0, 0))) < 2500);

    // F) Архив не открыт: 01:50 → кнопка сама открывает нужный файл
    pb->close();
    expect("F: архив закрыт перед прыжком", !pb->isOpen());
    jumpTo(QDateTime(day2, QTime(1, 50, 0)));
    expect("F: архив открыт после прыжка", pb->isOpen());
    expect("F: открыт 01h.utrar",
           QFileInfo(pb->path()).fileName() == QLatin1String("01h.utrar"));
    expect("F: позиция ≈ 01:50",
           qAbs(pos() - ms(day2, QTime(1, 50, 0))) < 2500);

    qInfo("ИТОГ: ошибок %d", failures);
    printf(failures == 0 ? "JUMP TEST: OK\n" : "JUMP TEST: FAILED\n");
    return failures == 0 ? 0 : 1;
}
