// Визуальная проверка замечаний оператора (раунд 27):
//   1) журнал событий — файлы «один день — один файл» (journal-ГГГГ-ММ-ДД.log)
//      и кнопки навигации: «Общий» (последние 1000), «За сегодня»,
//      «Перейти» к выбранной дате;
//   2) график канала И/ОИ и ЗС/ОЗС — БЕЗ главного поля кривой АЦП
//      (данных в этих цепях нет): окно занимают строки дискретных
//      параметров, ось времени сверху;
//   3) переключение на другой файл архива с «мёртвым воздухом» в начале —
//      модули записи видны СРАЗУ (без magenta-вспышки по всем модулям).
// usage: r27_visual_check <журнал-сегодня.png> <журнал-общий.png> \
//          <журнал-дата.png> <график-ИОИ.png> <график-ЗСОЗС.png> \
//          <архив-переключение.png>

#include "AppState.h"
#include "ArchiveWriter.h"
#include "ChannelGraph.h"
#include "MainWindow.h"
#include "SchemeConfig.h"
#include "TelemetryTypes.h"
#include "Theme.h"

#include <QApplication>
#include <QComboBox>
#include <QDataStream>
#include <QDateEdit>
#include <QDateTime>
#include <QDockWidget>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QPainter>
#include <QPalette>
#include <QPushButton>
#include <QStyleFactory>
#include <QTemporaryDir>
#include <QTimer>

#include <cmath>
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

// Телеметрия УТР 2 для графика И/ОИ / ЗС/ОЗС (дискретные переключения)
static utr::UtrData synthGraphUtr(int k)
{
    utr::UtrData d;
    d.module = 2;
    d.lastUpdateMs = quint64(QDateTime::currentMSecsSinceEpoch());
    d.packets = quint64(600 + k);
    d.hasLogic = true;
    d.fsm = 2;
    for (int i = 0; i < utr::ChCount; ++i) {
        utr::ChannelData &c = d.ch[i];
        c.seq = quint16(k);
        c.devTime = quint32(k * 20);
        if (i == utr::ChIOi || i == utr::ChZsOzs) {
            // направление/напряжение меняются — цветные ячейки видны
            c.pvsA = c.pvsB = ((k / 35) % 2) == 0;
            c.nvsA = c.nvsB = !c.pvsA;
            c.state = ((k / 25) % 2) ? 1 : 8;
            c.halStatus = c.ethStatus = c.pvsA ? utr::StPosU : utr::StNegU;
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
    f.open(QIODevice::WriteOnly);
    QByteArray hdr(96, 0);
    hdr.replace(0, 4, "UTAR");
    QDataStream hs(&hdr, QIODevice::WriteOnly);
    hs.setByteOrder(QDataStream::LittleEndian);
    hs.device()->seek(4);
    hs << quint16(1) << quint16(96);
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

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    // Тема — как в приложении; аргумент "light" (седьмой) — светлая
    const bool light = app.arguments().contains(QStringLiteral("light"));
    Theme::setLight(light);
    // Оформление — как в приложении (тема Fusion): без этого
    // кнопки окон остаются палитрой по умолчанию
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    app.setPalette(Theme::appPalette(light));
    if (app.arguments().size() < 7) {
        qWarning("usage: r27_visual_check <журнал-сегодня.png> "
                 "<журнал-общий.png> <журнал-дата.png> <график-ИОИ.png> "
                 "<график-ЗСОЗС.png> <архив-переключение.png>");
        return 2;
    }
    const QString shotToday = app.arguments().at(1);
    const QString shotGeneral = app.arguments().at(2);
    const QString shotDate = app.arguments().at(3);
    const QString shotIoi = app.arguments().at(4);
    const QString shotZs = app.arguments().at(5);
    const QString shotSwitch = app.arguments().at(6);

    QTemporaryDir tmp;
    const QString archRoot = tmp.path() + QStringLiteral("/archive");
    const QString journalDir = archRoot + QStringLiteral("/journal");

    // Конфигурация: архив (и журнал рядом с ним) во временном каталоге,
    // сеть отключена (визуальная проверка журнала и графиков)
    const QString cfgPath = tmp.path() + QStringLiteral("/arm-shn.json");
    {
        QFile cf(cfgPath);
        cf.open(QIODevice::WriteOnly);
        cf.write(QStringLiteral(
                    "{\n"
                    "  \"version\": 1,\n"
                    "  \"network\": { \"autoconnect\": false },\n"
                    "  \"archive\": { \"folder\": \"%1\", "
                    "\"always_record\": true }\n"
                    "}\n")
                    .arg(archRoot)
                    .toUtf8());
        cf.close();
    }

    // Вчерашний файл журнала (для «Общий» и «Перейти»)
    {
        QDir().mkpath(journalDir);
        QFile jf(journalDir + QStringLiteral("/journal-")
                 + QDate::currentDate().addDays(-1)
                       .toString(QStringLiteral("yyyy-MM-dd"))
                 + QStringLiteral(".log"));
        jf.open(QIODevice::WriteOnly);
        for (int i = 1; i <= 6; ++i)
            jf.write(QStringLiteral(
                         "[%1 08:00:%2] УТР %3: связь восстановлена\n")
                         .arg(QDate::currentDate().addDays(-1)
                                  .toString(QStringLiteral("dd.MM.yyyy")))
                         .arg(i * 7, 2, 10, QChar('0'))
                         .arg((i % 3) + 1)
                         .toUtf8());
        jf.close();
    }

    // Файлы архива: A — данные от начала, B — «мёртвый воздух» 30 с и
    // данные ДО КОНЦА ФАЙЛА (чтобы воспроизведение оставалось активным).
    // Записи — модули СХЕМЫ (адр 1 и 2): снимок показывает их живыми
    const QDate day = QDate::currentDate().addDays(-1);
    const QString fileA = archRoot + QLatin1Char('/')
        + day.toString(QStringLiteral("yyyy-MM-dd"))
        + QStringLiteral("/09h.utrar");
    const QString fileB = archRoot + QLatin1Char('/')
        + day.toString(QStringLiteral("yyyy-MM-dd"))
        + QStringLiteral("/10h.utrar");
    writeUtar(fileA, {
        { SynthRec::Full, ms(day, QTime(9, 0, 0)), 0,
          { synthUtr(1, 1, 100), synthUtr(2, 2, 120) } },
        { SynthRec::Delta, ms(day, QTime(9, 20, 0)), 1,
          { synthUtr(1, 3, 130) } },
    });
    writeUtar(fileB, {
        { SynthRec::NetEvent, ms(day, QTime(10, 0, 0)), 0, {} },
        { SynthRec::Full, ms(day, QTime(10, 0, 1)), 0, {} },
        { SynthRec::Full, ms(day, QTime(10, 0, 11)), 0, {} },
        { SynthRec::Delta, ms(day, QTime(10, 0, 30, 0)), 1,
          { synthUtr(1, 4, 140) } },
        { SynthRec::Full, ms(day, QTime(10, 0, 30, 200)), 0,
          { synthUtr(1, 5, 141), synthUtr(2, 6, 150) } },
        { SynthRec::Delta, ms(day, QTime(10, 0, 45)), 1,
          { synthUtr(1, 7, 160) } },
        { SynthRec::Delta, ms(day, QTime(10, 0, 55)), 2,
          { synthUtr(2, 8, 170) } },
        { SynthRec::Delta, ms(day, QTime(10, 1, 10)), 1,
          { synthUtr(1, 9, 180) } },
    });

    MainWindow win(cfgPath);
    win.resize(1400, 900);
    win.show();

    // Элементы журнала (дети окна — время жизни совпадает с окном)
    QDockWidget *logDock = nullptr;
    for (QDockWidget *d : win.findChildren<QDockWidget *>())
        if (d->objectName() == QLatin1String("dockJournal"))
            logDock = d;
    QPushButton *btnGeneral = nullptr, *btnToday = nullptr, *btnGo = nullptr;
    for (QPushButton *b : win.findChildren<QPushButton *>()) {
        if (b->text() == QStringLiteral("Общий")) btnGeneral = b;
        if (b->text() == QStringLiteral("За сегодня")) btnToday = b;
        if (b->text() == QStringLiteral("Перейти")) btnGo = b;
    }
    QDateEdit *dateEdit = win.findChild<QDateEdit *>();
    if (!logDock || !btnGeneral || !btnToday || !btnGo || !dateEdit) {
        qWarning("не найдены док журнала или кнопки навигации");
        return 3;
    }
    logDock->show();
    logDock->raise();

    // Окно графика И/ОИ (данные подаются таймером); окно наблюдения — 1 мин,
    // чтобы цветные ячейки были достаточно широкими для значков
    auto *graph = new ChannelGraphWindow(win.appState(), 2, utr::ChIOi, &win);
    graph->resize(1120, 700);
    for (QComboBox *b : graph->findChildren<QComboBox *>())
        if (b->toolTip() == QStringLiteral("Окно наблюдения графика"))
            b->setCurrentIndex(0);   // «1 мин»
    auto *feeder = new QTimer(&win);
    int k = 0;
    QObject::connect(feeder, &QTimer::timeout, [&]() {
        ++k;
        win.appState()->applyArchived(
            synthGraphUtr(k), quint64(QDateTime::currentMSecsSinceEpoch()));
    });

    // Конечный автомат шагов: все объекты — в области main, вложенных
    // лямбда с захваченными локальными переменностями нет
    int phase = 0;
    QTimer steps(&win);
    steps.setInterval(700);
    QObject::connect(&steps, &QTimer::timeout, [&]() {
        ++phase;
        switch (phase) {
            case 1:   // журнал: сегодня (стартовый вид)
                logDock->grab().save(shotToday);
                break;
            case 2:   // «Общий»
                btnGeneral->click();
                break;
            case 3:
                logDock->grab().save(shotGeneral);
                break;
            case 4:   // «Перейти» к вчерашней дате
                dateEdit->setDate(QDate::currentDate().addDays(-1));
                btnGo->click();
                break;
            case 5:   // просмотр вчерашнего дня
                logDock->grab().save(shotDate);
                graph->show();
                feeder->start(20);
                break;
            case 6:
            case 7:
            case 8:
            case 9:   // накопление истории И/ОИ (~3 с)
                break;
            case 10:  // снимок И/ОИ — без главного поля АЦП
                graph->grab().save(shotIoi);
                graph->setChannel(utr::ChZsOzs);
                break;
            case 11:
            case 12:
                break;
            case 13:  // снимок ЗС/ОЗС
                graph->grab().save(shotZs);
                feeder->stop();
                graph->close();
                graph->deleteLater();
                break;
            case 14: {  // воспроизведение файла A (данные от начала)
                QString errA;
                win.appState()->playback()->open(fileA, &errA);
                win.appState()->playback()->play();
                break;
            }
            case 15:
                break;
            case 16: {  // ПЕРЕКЛЮЧЕНИЕ на файл B с «мёртвым воздухом»
                // (раньше все модули висели magenta до первых данных —
                //  теперь якорь применяет первый непустой FULL сразу)
                QString errB;
                win.appState()->playback()->open(fileB, &errB);
                win.appState()->playback()->play();
                break;
            }
            case 17:
                break;
            case 18: {  // снимок: модули 7 и 8 живы сразу, прочие —
                        // честное «НЕТ ДАННЫХ», без всеобщей magenta-вспышки
                win.grab().save(shotSwitch);
                printf("R27 VISUAL: OK\n");
                fflush(stdout);
                app.exit(0);
                break;
            }
            default:
                break;
        }
    });
    steps.start();

    return app.exec();
}
