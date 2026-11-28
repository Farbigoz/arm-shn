// Визуальный тест окна «Графики АЦП»: подаёт синтетическую телеметрию
// в реальном темпе и снимает окно в PNG (offscreen) для проверки
// читаемости крупных графиков.

#include "AdcGraphs.h"
#include "AppState.h"
#include "Theme.h"

#include <QApplication>
#include <QDateTime>
#include <QPixmap>
#include <QTimer>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(false);   // тёмная тема (как в приложении)
    const QString out = app.arguments().value(1,
        QStringLiteral("/home/z/my-project/render_adc_test.png"));

    AppState state;
    state.setScheme(SchemeConfig::defaultScheme());

    AdcGraphs graphs(&state);
    graphs.selectModule(2);
    graphs.resize(1380, 880);
    graphs.show();

    int k = 0;
    QTimer feeder;
    feeder.setInterval(20);
    QObject::connect(&feeder, &QTimer::timeout, [&]() {
        ++k;
        utr::UtrData d;
        d.module = 2;
        d.lastUpdateMs = QDateTime::currentMSecsSinceEpoch();
        d.packets = 1000 + k;
        d.hasLogic = true;
        d.fsm = 2;
        for (int c = 0; c < utr::ChCount; ++c) {
            utr::ChannelData &ch = d.ch[c];
            ch.seq = quint16(k);
            ch.devTime = quint32(k * 20);
            // канал К/ОК: пила ±560 ед.; Н/ОН: меандр ±140/±420
            if (c == 0)
                ch.adcA = ch.adcB = int(560.0 * (k % 80) / 40.0) - 560;
            else if (c == 1)
                ch.adcA = ch.adcB = ((k / 30) % 2) ? 420 : -140;
            else
                ch.adcA = ch.adcB = 0;
            ch.hasAdc = true;
        }
        state.applyArchived(d, quint64(d.lastUpdateMs));
    });

    QTimer stopper;
    stopper.setInterval(4500);
    QObject::connect(&stopper, &QTimer::timeout, [&]() {
        feeder.stop();
        QPixmap pm = graphs.grab();
        if (pm.save(out))
            qInfo("снимок графиков сохранён: %s", qPrintable(out));
        else
            qWarning("не удалось сохранить снимок");
        app.quit();
    });

    feeder.start();
    stopper.start();
    return app.exec();
}
