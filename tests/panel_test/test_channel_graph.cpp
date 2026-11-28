// Визуальный тест окна «График канала УТР» (ChannelGraphWindow):
// подаёт синтетическую телеметрию и снимает окно в PNG (offscreen):
//   1) ток, мА — две серии (роль A/B), пороговые линии, строки
//      дискретных параметров с ЗНАЧКАМИ (батарея, стрелка, резистор,
//      рельс) под графиком, статистика;
//   2) АЦП, ед — тот же канал в единицах АЦП;
//   3) канал без АЦП (ЗС/ОЗС) — главная кривая отсутствует, строки
//      параметров продолжают показывать состояние;
//   4) взаимодействие: колесо — МАСШТАБ (нестандартное окно «≈ …»
//      в списке), перетаскивание — ПАНОРАМА (слежение выключается),
//      двойной щелчок — СБРОС (окно 5 мин + слежение).

#include "AppState.h"
#include "ChannelGraph.h"
#include "SchemeConfig.h"
#include "Theme.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QMouseEvent>
#include <QPixmap>
#include <QTimer>
#include <QWheelEvent>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(false);   // тёмная тема (как в приложении)
    const QString out1 = app.arguments().value(1,
        QStringLiteral("/home/z/my-project/render_chgraph_ma.png"));
    const QString out2 = app.arguments().value(2,
        QStringLiteral("/home/z/my-project/render_chgraph_adc.png"));
    const QString out3 = app.arguments().value(3,
        QStringLiteral("/home/z/my-project/render_chgraph_noadc.png"));
    const QString out4 = app.arguments().value(4,
        QStringLiteral("/home/z/my-project/render_chgraph_zoom.png"));

    AppState state;
    state.setScheme(SchemeConfig::defaultScheme());

    // Канал К/ОК УТР адреса 2 (С/У №10, УТР 1): пила тока, живая полярность,
    // шунт и балласт периодически включаются
    ChannelGraphWindow win(&state, 2, utr::ChKOk);
    win.resize(1120, 780);
    win.show();

    int k = 0;
    QTimer feeder;
    feeder.setInterval(20);
    QObject::connect(&feeder, &QTimer::timeout, [&]() {
        ++k;
        utr::UtrData d;
        d.module = 2;
        d.lastUpdateMs = QDateTime::currentMSecsSinceEpoch();
        d.packets = 800 + k;
        for (int c = 0; c < utr::ChCount; ++c) {
            utr::ChannelData &ch = d.ch[c];
            ch.seq = quint16(k);
            ch.devTime = quint32(k * 20);
            if (c == 0) {
                // ток: пила ±420 ед → в мА; B отстаёт от A — видны обе серии
                ch.adcA = int(420.0 * (k % 100) / 50.0) - 420;
                ch.adcB = int(420.0 * ((k + 30) % 100) / 50.0) - 420;
                ch.hasAdc = true;
                // полярность меняется каждые ~0.8 с
                ch.pvsA = ch.pvsB = ((k / 40) % 2) == 0;
                ch.nvsA = ch.nvsB = !ch.pvsA;
                // статус: малый ток (в такт полярности), направление
                ch.halStatus = ch.ethStatus =
                    ch.pvsA ? utr::StPosILo : utr::StNegILo;
                ch.state = ch.pvsA ? 3 : 4;
                // шунт и балласт периодически
                ch.shnt = (k / 60) % 3 == 0;
                ch.blst = (k / 90) % 4 == 1;
                ch.setup = ch.shnt ? utr::SuShnt
                                   : (ch.blst ? utr::SuPosBlst : utr::SuNone);
            } else if (c == 2) {
                // И/ОИ: дискретные переключения для строки параметров
                ch.pvsA = ((k / 70) % 2) == 0;
                ch.nvsA = !ch.pvsA;
                ch.state = ch.pvsA ? 1 : 8;
                ch.halStatus = ch.pvsA ? utr::StPosU : utr::StNegU;
            }
        }
        state.applyArchived(d, quint64(d.lastUpdateMs));
    });
    feeder.start();

    // Снимок 1: ток, мА — на 3-й секунде
    QTimer s1;
    s1.setInterval(3000);
    s1.setSingleShot(true);
    QObject::connect(&s1, &QTimer::timeout, [&]() {
        const QPixmap pm = win.grab();
        if (pm.save(out1))
            qInfo("снимок (ток, мА): %s", qPrintable(out1));
        else
            qWarning("не удалось сохранить %s", qPrintable(out1));
        // сменить показатель на АЦП, ед
        QComboBox *ind = nullptr;
        const auto boxes = win.findChildren<QComboBox *>();
        for (QComboBox *b : boxes)
            if (b->toolTip() == QStringLiteral(
                    "Показатель для построения графика"))
                ind = b;
        if (!ind) { qWarning("нет комбобокса показателя"); app.exit(4); return; }
        const int idx = ind->findText(QStringLiteral("АЦП, ед"));
        if (idx < 0) { qWarning("нет показателя «АЦП, ед»"); app.exit(5); return; }
        ind->setCurrentIndex(idx);
    });
    s1.start();

    // Снимок 2: АЦП, ед — ещё через 3 секунды, затем канал ЗС/ОЗС (без АЦП)
    QTimer s2;
    s2.setInterval(3000);
    s2.setSingleShot(true);
    QObject::connect(&s2, &QTimer::timeout, [&]() {
        const QPixmap pm = win.grab();
        if (pm.save(out2))
            qInfo("снимок (АЦП, ед): %s", qPrintable(out2));
        else
            qWarning("не удалось сохранить %s", qPrintable(out2));
        win.setChannel(utr::ChZsOzs);
    });
    QTimer::singleShot(3100, [&]() { s2.start(); });

    // Снимок 3: канал без АЦП — строки параметров под графиком
    // (данные продолжают поступать — для сценария 4 нужна история)
    QTimer s3;
    s3.setInterval(3000);
    s3.setSingleShot(true);
    QObject::connect(&s3, &QTimer::timeout, [&]() {
        const QPixmap pm = win.grab();
        if (pm.save(out3))
            qInfo("снимок (ЗС/ОЗС, без АЦП): %s", qPrintable(out3));
        else
            qWarning("не удалось сохранить %s", qPrintable(out3));
    });
    QTimer::singleShot(6200, [&]() { s3.start(); });

    // Сценарий 4 (~19 с; буфер после смены канала > 10 с): зум колесом,
    // панорама, сброс
    QTimer s4;
    s4.setInterval(10000);
    s4.setSingleShot(true);
    QObject::connect(&s4, &QTimer::timeout, [&]() {
        auto *plot = win.findChild<SeriesPlot *>();
        QCheckBox *follow = nullptr;
        for (QCheckBox *c : win.findChildren<QCheckBox *>())
            if (c->text() == QStringLiteral("Слежение"))
                follow = c;
        QComboBox *wbox = nullptr;
        for (QComboBox *b : win.findChildren<QComboBox *>())
            if (b->toolTip() == QStringLiteral("Окно наблюдения графика"))
                wbox = b;
        if (!plot || !follow || !wbox) {
            qWarning("нет элементов графика для сценария 4");
            printf("GRAPH INTERACT: FAILED\n");
            app.exit(6);
            return;
        }
        bool ok = true;

        // Окно 1 мин, затем колесо вверх ×9 — окно сужается до минимума
        const int i1 = wbox->findText(QStringLiteral("1 мин"));
        if (i1 >= 0)
            wbox->setCurrentIndex(i1);
        for (int i = 0; i < 9; ++i) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            QWheelEvent ev(QPointF(600, 250), QPointF(600, 250),
                           QPoint(0, 0), QPoint(0, 120),
                           Qt::MouseButtons(Qt::NoButton),
                           Qt::KeyboardModifiers(Qt::NoModifier),
                           Qt::NoScrollPhase, false);
#else
            QWheelEvent ev(QPointF(600, 250), QPointF(600, 250),
                           QPoint(0, 0), QPoint(0, 120),
                           Qt::MouseButtons(Qt::NoButton),
                           Qt::KeyboardModifiers(Qt::NoModifier),
                           Qt::ScrollUpdate, Qt::Vertical);
#endif
            QApplication::sendEvent(plot, &ev);
        }
        app.processEvents();
        qInfo("после зума: окно = «%s» (%lld мс)",
              qPrintable(wbox->currentText()),
              wbox->currentData().toLongLong());
        if (!wbox->currentText().startsWith(QChar(0x2248))
            || wbox->currentData().toLongLong() != 10000) {
            qWarning("ОШИБКА: зум колесом не сузил окно");
            ok = false;
        }

        // Перетаскивание вправо — панорама истории, слежение выключается
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(600, 250),
                          QPointF(600, 250), Qt::LeftButton, Qt::LeftButton,
                          Qt::NoModifier);
        QApplication::sendEvent(plot, &press);
        QMouseEvent move(QEvent::MouseMove, QPointF(900, 250),
                        QPointF(900, 250), Qt::LeftButton, Qt::LeftButton,
                        Qt::NoModifier);
        QApplication::sendEvent(plot, &move);
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(900, 250),
                            QPointF(900, 250), Qt::LeftButton, Qt::NoButton,
                            Qt::NoModifier);
        QApplication::sendEvent(plot, &release);
        app.processEvents();
        if (follow->isChecked()) {
            qWarning("ОШИБКА: слежение не выключилось при панораме");
            ok = false;
        } else {
            qInfo("панорама: слежение выключено");
        }

        // Снимок 4: узкое окно + сдвиг истории
        if (!win.grab().save(out4))
            qWarning("не удалось сохранить %s", qPrintable(out4));
        else
            qInfo("снимок (зум + панорама): %s", qPrintable(out4));

        // Двойной щелчок — СБРОС: окно 5 мин + слежение
        QMouseEvent dbl(QEvent::MouseButtonDblClick, QPointF(600, 250),
                        QPointF(600, 250), Qt::LeftButton, Qt::LeftButton,
                        Qt::NoModifier);
        QApplication::sendEvent(plot, &dbl);
        app.processEvents();
        if (!follow->isChecked()
            || wbox->currentText() != QStringLiteral("5 мин")) {
            qWarning("ОШИБКА: сброс двойным щелчком не сработал "
                     "(слежение=%d окно=«%s»)",
                     int(follow->isChecked()), qPrintable(wbox->currentText()));
            ok = false;
        } else {
            qInfo("сброс: окно 5 мин, слежение включено");
        }

        printf(ok ? "GRAPH INTERACT: OK\n" : "GRAPH INTERACT: FAILED\n");
        app.exit(ok ? 0 : 7);
    });
    QTimer::singleShot(9000, [&]() { s4.start(); });

    return app.exec();
}
