// v1.0.4: диагностика автоперехода между файлами при асинхронном
// открытии (panel_test показал: первый файл доигрывается, второй — нет).
// Модель: два маленьких файла, играем первый — по reachedEnd панель
// открывает второй. Проверяем: позиция идёт, reachedEnd по каждому
// файлу, полный выход после последнего.
#include "AppState.h"
#include "PlaybackPanel.h"
#include "PlaybackDriver.h"
#include "SchemeConfig.h"
#include "Theme.h"

#include <QApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QTreeWidget>
#include <cstdio>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(false);
    const QString root = QStringLiteral("/home/z/my-project/bench-small");
    AppState state;
    state.setScheme(SchemeConfig::defaultScheme());
    state.setArchiveRoot(root);   // refreshTree читает отсюда
    PlaybackPanel panel(&state);
    panel.refreshTree();
    auto *pb = state.playback();

    int reachedEnd = 0, openedCnt = 0, ended = 0;
    QObject::connect(pb, &PlaybackDriver::reachedEnd,
                     [&reachedEnd]() { ++reachedEnd; });
    QObject::connect(pb, &PlaybackDriver::opened,
                     [&openedCnt](const QString &, quint64) { ++openedCnt; });
    QObject::connect(&panel, &PlaybackPanel::playbackEnded,
                     [&ended]() { ++ended; });

    // Открыть первый файл через дерево (как panel_test)
    auto *tree = panel.findChild<QTreeWidget *>();
    QTreeWidgetItem *first = nullptr;
    for (int i = 0; i < tree->topLevelItemCount() && !first; ++i)
        for (int k = 0; k < tree->topLevelItem(i)->childCount(); ++k)
            if (!tree->topLevelItem(i)->child(k)->data(0, Qt::UserRole).isNull()) {
                first = tree->topLevelItem(i)->child(k);
                break;
            }
    tree->setCurrentItem(first);
    QMetaObject::invokeMethod(&panel, "onTreeActivated", Q_ARG(int, 0));

    pb->setSpeed(8.0);
    // Реакция reachedEnd → панель открывает следующий файл (queued):
    // крутить события, следя за позицией
    QElapsedTimer tm;
    tm.start();
    QTimer poll;
    poll.setInterval(200);
    QObject::connect(&poll, &QTimer::timeout, [&]() {
        printf("[%lld мс] opened=%d end=%d ended=%d isPlaying=%d "
               "isReady=%d pos=%.1f%% файл=%s\n",
               (long long)tm.elapsed(), openedCnt, reachedEnd, ended,
               int(pb->isPlaying()), int(pb->isReady()),
               pb->duration() ? 100.0 * double(pb->position() - pb->minTime())
                                / double(pb->duration()) : 0.0,
               qPrintable(QFileInfo(pb->path()).fileName()));
        if (ended > 0 || tm.elapsed() > 90000) {
            poll.stop();
            app.quit();
        }
    });
    poll.start();
    app.exec();
    printf("ИТОГ: opened=%d reachedEnd=%d ended=%d — %s\n",
           openedCnt, reachedEnd, ended,
           ended > 0 ? "OK" : "FAIL");
    return ended > 0 ? 0 : 1;
}
