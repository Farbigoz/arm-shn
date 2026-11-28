// Автотест сохранения вида мнемосхемы (масштаб) при перезапуске:
//   1) окно 1: приблизить схему дважды, закрыть (настройки сохраняются);
//   2) окно 2: масштаб восстанавливается тот же (с точностью 1%);
//   3) «По размеру» тоже запоминается.

#include "MainWindow.h"
#include "SchemeView.h"
#include "Theme.h"

#include <QApplication>
#include <QDebug>
#include <QSettings>
#include <cmath>
#include <cstdio>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(false);
    QSettings().clear();

    double zoom1 = 1.0, zoom2 = 1.0, zoomFit = 1.0, zoomRestored = 1.0;
    double zoomStart = 1.0;
    {
        MainWindow w;
        w.show();
        app.processEvents();
        w.appState();   // схема загружена
        zoomStart = w.view()->transform().m11();   // «по окну» (v1.2)
        // два шага приближения
        w.view()->zoomIn();
        w.view()->zoomIn();
        app.processEvents();
        zoom1 = w.view()->transform().m11();
        w.close();      // closeEvent сохраняет вид
        app.processEvents();
    }
    {
        MainWindow w;
        w.show();
        app.processEvents();
        zoom2 = w.view()->transform().m11();
    }
    const bool zoomRestoredOk = std::fabs(zoom1 - zoom2) / zoom1 < 0.01;
    qInfo("масштаб после приближения: %f, после перезапуска: %f — %s",
          zoom1, zoom2, zoomRestoredOk ? "восстановлен" : "ПОТЕРЯН");

    // «По размеру» тоже запоминается
    {
        MainWindow w;
        w.show();
        app.processEvents();
        w.view()->zoomFit();
        app.processEvents();
        zoomFit = w.view()->transform().m11();
        w.close();
        app.processEvents();
    }
    {
        MainWindow w;
        w.show();
        app.processEvents();
        zoomRestored = w.view()->transform().m11();
    }
    const bool fitRestoredOk = std::fabs(zoomFit - zoomRestored) / zoomFit < 0.01;
    qInfo("масштаб «По размеру»: %f, после перезапуска: %f — %s",
          zoomFit, zoomRestored, fitRestoredOk ? "восстановлен" : "ПОТЕРЯН");

    // приближение увеличило масштаб (старт — «по окну», а не 1.0)
    const bool ok = zoomRestoredOk && fitRestoredOk && zoom1 > zoomStart * 1.3;
    printf(ok ? "VIEW STATE TEST: OK\n" : "VIEW STATE TEST: FAILED\n");
    return ok ? 0 : 1;
}
