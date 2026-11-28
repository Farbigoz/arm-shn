// Снимки окна «Легенда обозначений мнемосхемы» (offscreen):
//   1) полное окно (вся легенда без прокрутки) — проверка полноты
//      описаний, включая разделы «Внутри каждого канала», «Отказы»
//      и «Управление»;
//   2) уменьшенное окно (половина высоты) — содержимое прокручивается,
//      полосы прокрутки появляются, окно можно уменьшать.

#include "LegendWindow.h"
#include "Theme.h"

#include <QApplication>
#include <QPixmap>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(false);
    const QString out = app.arguments().value(1,
        QStringLiteral("/home/z/my-project/render_legend_window.png"));
    const QString outSmall = app.arguments().value(2,
        QStringLiteral("/home/z/my-project/render_legend_window_small.png"));

    SchemeLegendWindow w;
    w.resize(1000, 1920);   // весь холст легенды без прокрутки
    w.show();
    QTimer::singleShot(400, &app, [&w, &app, out, outSmall]() {
        const QPixmap pm = w.grab();
        if (pm.save(out))
            qInfo("снимок легенды (полный): %s", qPrintable(out));
        else
            qWarning("не удалось сохранить %s", qPrintable(out));

        // Уменьшенное окно: появляется вертикальная полоса прокрутки
        w.resize(760, 640);
        QTimer::singleShot(400, &app, [&w, &app, outSmall]() {
            const auto scrolls = w.findChildren<QScrollArea *>();
            bool hasVBar = false;
            for (QScrollArea *s : scrolls)
                if (s->verticalScrollBar() && s->verticalScrollBar()->maximum() > 0)
                    hasVBar = true;
            qInfo("уменьшенное окно: вертикальная прокрутка %s",
                  hasVBar ? "есть" : "НЕТ");
            if (!hasVBar)
                qWarning("ОШИБКА: прокрутки нет — окно нельзя уменьшать");
            const QPixmap pm2 = w.grab();
            if (!pm2.save(outSmall))
                qWarning("не удалось сохранить %s", qPrintable(outSmall));
            else
                qInfo("снимок легенды (уменьшенное окно): %s",
                      qPrintable(outSmall));
            printf(hasVBar ? "LEGEND SHOT: OK\n" : "LEGEND SHOT: FAILED\n");
            app.exit(hasVBar ? 0 : 1);
        });
    });
    return app.exec();
}
