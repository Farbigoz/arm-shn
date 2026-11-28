// Автотест панели «Воспроизведение архива» (offscreen):
//   1) ползунок двигается при воспроизведении (0 → растёт → 1000);
//   2) автопереход на следующий файл по достижении конца текущего;
//   3) после последнего файла — полный выход (архив закрыт,
//      сигнал playbackEnded, состояние «онлайн»);
//   4) перемотка (серия seek вперёд/назад, как перетаскивание ползунка)
//      не «убивает» модули: в момент применения записей архива все УТР
//      остаются живыми (регрессия «модули становятся фиолетовыми
//      при перемотке»: беззнаковая разность времени переполнялась).

#include "AppState.h"
#include "PlaybackPanel.h"
#include "Theme.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QPalette>
#include <QPixmap>
#include <QSlider>
#include <QStyleFactory>
#include <QTimer>
#include <QTreeWidget>

#include <cstdio>

static int g_started = 0;      // сколько раз началось воспроизведение
static int g_reachedEnd = 0;   // сколько раз достигнут конец файла
static int g_stopped = 0;      // stopped (закрытие)
static int g_ended = 0;        // playbackEnded от панели
static int g_openedCount = 0;  // opened драйвера
static int g_utrChanged = 0;   // применений записей архива к состоянию
static int g_utrChangedEarly = 0; // применений за первую секунду (до seek)
static int g_deadDuringApply = 0; // «мёртвые» УТР в момент применения (баг)
static QString g_lastOpened;

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    if (app.arguments().size() < 2) {
        qWarning("usage: panel_test <archive-root> [screenshot.png]");
        return 2;
    }
    // Оформление — как в приложении (тёмная тема Fusion)
    Theme::setLight(false);
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    app.setPalette(Theme::appPalette(false));
    const QString root = app.arguments().at(1);

    AppState state;
    state.setScheme(SchemeConfig::defaultScheme());
    state.setArchiveRoot(root);

    PlaybackPanel panel(&state);
    panel.refreshTree();
    panel.show();   // offscreen — окно не отображается реально

    auto *pb = state.playback();
    QObject::connect(pb, &PlaybackDriver::started, []() { ++g_started; });
    QObject::connect(pb, &PlaybackDriver::reachedEnd, []() { ++g_reachedEnd; });
    QObject::connect(pb, &PlaybackDriver::stopped, []() { ++g_stopped; });
    QObject::connect(pb, &PlaybackDriver::opened,
                      [](const QString &p, quint64) {
        ++g_openedCount;
        g_lastOpened = p;
    });
    // Данные из архива применяются к состоянию (без этого схема при
    // воспроизведении «не оживает» — регрессия «данные не идут»)
    QObject::connect(&state, &AppState::utrChanged, [&](int module) {
        ++g_utrChanged;
        // Регрессия перемотки: в момент применения записи (внутри seekTo)
        // УТР с только что применёнными данными обязан быть «живым».
        // Старый код считал его потерянным из-за переполнения беззнаковой
        // разности времени — модули становились фиолетовыми.
        if (state.isPlaybackMode() && state.hasUtr(module)
            && !state.isAlive(state.utr(module)))
            ++g_deadDuringApply;
    });
    QTimer early;
    early.setSingleShot(true);
    early.setInterval(1000);
    QObject::connect(&early, &QTimer::timeout, []() {
        g_utrChangedEarly = g_utrChanged;
    });
    QObject::connect(&panel, &PlaybackPanel::playbackEnded,
                      []() { ++g_ended; });

    // Открытие первого файла — как двойной щелчок по дереву:
    // выбираем первый часовой файл и вызываем закрытый слот панели.
    auto *tree = panel.findChild<QTreeWidget *>();
    if (!tree) { qWarning("нет дерева архива"); return 3; }
    QTreeWidgetItem *first = nullptr;
    const auto tops = tree->topLevelItemCount();
    for (int i = 0; i < tops && !first; ++i)
        for (int k = 0; k < tree->topLevelItem(i)->childCount(); ++k) {
            QTreeWidgetItem *c = tree->topLevelItem(i)->child(k);
            if (!c->data(0, Qt::UserRole).isNull()) { first = c; break; }
        }
    if (!first) { qWarning("в архиве нет файлов"); return 4; }
    const int totalFiles =
        [&tree]() {
            int n = 0;
            for (int i = 0; i < tree->topLevelItemCount(); ++i)
                n += tree->topLevelItem(i)->childCount();
            return n;
        }();
    qInfo("файлов в архиве: %d", totalFiles);
    tree->setCurrentItem(first);
    QMetaObject::invokeMethod(&panel, "onTreeActivated",
                              Q_ARG(int, 0));
    if (!pb->isOpen()) { qWarning("файл не открыт"); return 5; }
    // v1.0.4: открытие асинхронное — дождаться готовности (модель
    // живого окна: между открытием и перемоткой работает event loop)
    {
        QElapsedTimer wait;
        wait.start();
        while (!pb->isReady() && wait.elapsed() < 30000)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        if (!pb->isReady()) { qWarning("файл не подготовился"); return 5; }
    }
    // Перемотка «перетаскиванием ползунка»: серия переходов вперёд/назад.
    // Все применяемые записи не должны помечать УТР как потерянные.
    for (int i = 0; i < 12; ++i) {
        const quint64 frac = (i % 2 == 0) ? quint64(i + 1) : quint64(12 - i);
        const quint64 target = pb->minTime()
                             + pb->duration() * frac / 12;
        pb->seekTo(target);
    }
    qInfo("перемотка: применений записей %d, «мёртвых» в момент применения %d",
          g_utrChanged, g_deadDuringApply);
    if (g_deadDuringApply > 0) {
        qWarning("ОШИБКА: при перемотке УТР считались потерянными (%d раз)",
                 g_deadDuringApply);
        printf("PANEL TEST: FAILED\n");
        return 7;
    }
    // и после перемотки модули живы (данные свежие относительно позиции)
    int aliveAfterSeek = 0;
    for (int m : state.modules())
        if (state.isAlive(state.utr(m))) ++aliveAfterSeek;
    qInfo("живых УТР после перемотки: %d из %d", aliveAfterSeek,
          int(state.modules().size()));
    if (aliveAfterSeek == 0) {
        qWarning("ОШИБКА: после перемотки все УТР «мертвы»");
        printf("PANEL TEST: FAILED\n");
        return 8;
    }
    g_utrChanged = 0;   // счётчик дальнейших применений — с нуля
    pb->setSpeed(5.0);   // умеренная скорость (снимок в середине файла)
    pb->play();
    early.start();       // контроль: данные применяются с первой секунды

    // Контроль ползунка и завершение по признаку «всё проиграно»
    auto *slider = panel.findChild<QSlider *>();
    if (!slider) { qWarning("нет ползунка"); return 6; }
    int sliderMaxSeen = 0;
    int sliderMinSeen = 1000;
    bool sliderMoved = false;
    // Событийный контроль: ловим каждое значение ползунка (в том числе
    // кратковременное 1000 в момент конца файла, до сброса при закрытии)
    QObject::connect(slider, &QSlider::valueChanged, [&](int v) {
        if (v > sliderMaxSeen) sliderMaxSeen = v;
        if (v < sliderMinSeen) sliderMinSeen = v;
        if (v > 0 && v < 1000) sliderMoved = true;
    });

    QTimer poll;
    poll.setInterval(100);
    int guard = 0;
    const QString shot = app.arguments().value(2);
    QObject::connect(&poll, &QTimer::timeout, &app, [&]() {
        ++guard;
        if (guard == 15 && !shot.isEmpty()) {
            // полный кадр панели: дерево файлов + кнопки + ползунок + «Перейти»
            panel.resize(QSize(560, 900));
            app.processEvents();
            panel.grab().save(shot);   // снимок во время воспроизведения
        }
        // Полный выход: архив закрыт, панель известила о завершении
        if (!pb->isOpen() && g_ended > 0 && !pb->isPlaying()) {
            poll.stop();
            app.quit();
            return;
        }
        if (guard > 2400) {   // 240 с страховка (v1.0.4: файлы
                              // открываются асинхронно, подготовка
                              // большого файла добавляет время)
            qWarning("таймаут теста (isOpen=%d started=%d end=%d stopped=%d)",
                     int(pb->isOpen()), g_started, g_reachedEnd, g_stopped);
            app.exit(1);
        }
    });
    poll.start();
    const int rc = app.exec();

    qInfo("ИТОГИ: opened=%d started=%d reachedEnd=%d stopped=%d ended=%d",
          g_openedCount, g_started, g_reachedEnd, g_stopped, g_ended);
    qInfo("ползунок: максимум %d из 1000, минимум %d, движение=%s",
          sliderMaxSeen, sliderMinSeen, sliderMoved ? "да" : "НЕТ");
    qInfo("последний открытый файл: %s",
          qPrintable(QDir(g_lastOpened).dirName() + QLatin1Char('/')
                     + QFileInfo(g_lastOpened).fileName()));

    bool ok = true;
    // Автопереход: файлов totalFiles, конец каждого → переход,
    // последнего → закрытие. Файл открывался столько же раз.
    if (g_openedCount != totalFiles) {
        qWarning("ОШИБКА: opened=%d, ожидалось %d", g_openedCount, totalFiles);
        ok = false;
    }
    if (g_reachedEnd < totalFiles) {
        qWarning("ОШИБКА: reachedEnd=%d, ожидалось >= %d",
                 g_reachedEnd, totalFiles);
        ok = false;
    }
    if (pb->isOpen()) {
        qWarning("ОШИБКА: архив не закрыт после конца");
        ok = false;
    }
    if (g_ended < 1) {
        qWarning("ОШИБКА: сигнал playbackEnded не выдан");
        ok = false;
    }
    if (sliderMaxSeen < 990) {
        qWarning("ОШИБКА: ползунок не дошёл до конца (%d)", sliderMaxSeen);
        ok = false;
    }
    if (!sliderMoved) {
        qWarning("ОШИБКА: ползунок не двигался при воспроизведении");
        ok = false;
    }
    // Данные архива применяются к состоянию — и с первой секунды тоже
    if (g_utrChanged <= 0) {
        qWarning("ОШИБКА: данные архива не применяются (utrChanged=%d)",
                 g_utrChanged);
        ok = false;
    }
    if (g_utrChangedEarly <= 0) {
        qWarning("ОШИБКА: за первую секунду данные не пошли "
                 "(utrChangedEarly=%d)", g_utrChangedEarly);
        ok = false;
    } else {
        qInfo("данные архива: применений %d (за первую секунду %d)",
              g_utrChanged, g_utrChangedEarly);
    }
    printf(ok ? "PANEL TEST: OK\n" : "PANEL TEST: FAILED\n");
    return ok ? rc ? 2 : 0 : 1;
}
