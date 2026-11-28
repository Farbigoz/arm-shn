// Автотест окна «График канала УТР» — смена показателя (ток, мА / АЦП, ед):
//   1) выбор показателя в списке меняет график (ошибка прошлого:
//      список пересобирался и выбор сбрасывался на первый элемент);
//   2) при смене канала выбранный показатель сохраняется;
//   3) галка «Слежение» и полоса прокрутки истории на месте;
//   4) снимки для визуальной проверки (VLM).

#include "AppState.h"
#include "ChannelGraph.h"
#include "SchemeConfig.h"
#include "TelemetryTypes.h"
#include "Theme.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QImage>
#include <QPixmap>
#include <QScrollBar>
#include <QTimer>

#include <cstdio>

static QComboBox *findIndicatorBox(ChannelGraphWindow *win)
{
    const auto boxes = win->findChildren<QComboBox *>();
    for (QComboBox *b : boxes)
        if (b->toolTip() == QStringLiteral("Показатель для построения графика"))
            return b;
    return nullptr;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(false);
    const QString out1 = app.arguments().value(1,
        QStringLiteral("/home/z/my-project/render_ind_ma.png"));
    const QString out2 = app.arguments().value(2,
        QStringLiteral("/home/z/my-project/render_ind_adc.png"));

    AppState state;
    state.setScheme(SchemeConfig::defaultScheme());

    ChannelGraphWindow win(&state, 2, utr::ChKOk);
    win.resize(1120, 780);
    win.show();

    // Телеметрия: пилообразный ток и меняющаяся полярность
    int k = 0;
    QTimer feeder;
    feeder.setInterval(20);
    QObject::connect(&feeder, &QTimer::timeout, [&]() {
        ++k;
        utr::UtrData d;
        d.module = 2;
        d.lastUpdateMs = QDateTime::currentMSecsSinceEpoch();
        d.packets = 500 + k;
        for (int c = 0; c < utr::ChCount; ++c) {
            utr::ChannelData &ch = d.ch[c];
            ch.seq = quint16(k);
            ch.devTime = quint32(k * 20);
            if (c == 0) {
                ch.adcA = int(420.0 * (k % 100) / 50.0) - 420;
                ch.adcB = ch.adcA / 2;
                ch.hasAdc = true;
                ch.pvsA = ch.pvsB = ((k / 40) % 2) == 0;
                ch.nvsA = ch.nvsB = !ch.pvsA;
                ch.state = 3;
            }
        }
        state.applyArchived(d, quint64(d.lastUpdateMs));
    });
    feeder.start();

    QComboBox *ind = findIndicatorBox(&win);
    if (!ind) {
        qWarning("ОШИБКА: не найден комбобокс показателя");
        return 3;
    }

    // Элементы навигации по истории
    QCheckBox *follow = nullptr;
    const auto checks = win.findChildren<QCheckBox *>();
    for (QCheckBox *c : checks)
        if (c->text() == QStringLiteral("Слежение"))
            follow = c;
    const auto bars = win.findChildren<QScrollBar *>();
    if (!follow || bars.isEmpty()) {
        qWarning("ОШИБКА: нет галки «Слежение» или полосы прокрутки истории");
        return 6;
    }
    qInfo("«Слежение» включено по умолчанию: %s",
          follow->isChecked() ? "да" : "НЕТ");

    bool ok = true;

    // --- 1. Выбор показателя меняет график -------------------------------
    const int idxAdc = ind->findText(QStringLiteral("АЦП, ед"));
    if (idxAdc < 0) { qWarning("ОШИБКА: нет показателя «АЦП, ед»"); return 4; }
    ind->setCurrentIndex(idxAdc);   // → onIndicatorChanged → applyIndicator
    app.processEvents();
    if (ind->currentIndex() != idxAdc
        || ind->currentText() != QStringLiteral("АЦП, ед")) {
        qWarning("ОШИБКА: выбор показателя сбрасывается (индекс %d, текст «%s»)",
                 ind->currentIndex(), qPrintable(ind->currentText()));
        ok = false;
    }

    // Снимки при разных показателях: графики обязаны отличаться
    QImage imgMa, imgAdc;
    QTimer s1;
    s1.setInterval(2500);
    s1.setSingleShot(true);
    QObject::connect(&s1, &QTimer::timeout, [&]() {
        imgAdc = win.grab().toImage();
        imgAdc.save(out2);
        const int idxMa = ind->findText(QStringLiteral("Ток, мА"));
        if (idxMa < 0) { qWarning("ОШИБКА: нет показателя «Ток, мА»"); app.exit(5); return; }
        ind->setCurrentIndex(idxMa);
        app.processEvents();
    });
    s1.start();

    QTimer s2;
    s2.setInterval(2500);
    s2.setSingleShot(true);
    QObject::connect(&s2, &QTimer::timeout, [&]() {
        imgMa = win.grab().toImage();
        imgMa.save(out1);
        if (imgAdc == imgMa) {
            qWarning("ОШИБКА: график не изменился при смене показателя");
            ok = false;
        } else {
            qInfo("график изменился при смене показателя: да");
        }

        // --- 2. Смена канала: у цепи без АЦП списка показателей нет ----
        // (состав повторяет сам УТР: у И/ОИ и ЗС/ОЗС измерителя тока нет —
        // список показателей пуст и отключён, под графиком только
        // направление и напряжение)
        const int idxAdc2 = ind->findText(QStringLiteral("АЦП, ед"));
        ind->setCurrentIndex(idxAdc2 >= 0 ? idxAdc2 : 0);
        app.processEvents();
        win.setChannel(utr::ChIOi);   // И/ОИ — без АЦП
        app.processEvents();
        if (ind->count() == 0 && !ind->isEnabled()) {
            qInfo("у цепи без АЦП показатели отключены (состав — как в УТР): да");
        } else {
            qWarning("ОШИБКА: у цепи без АЦП список показателей не отключён "
                     "(элементов %d)", ind->count());
            ok = false;
        }

        // --- 3. Возврат на цепь с АЦП восстанавливает показатель ------
        win.setChannel(utr::ChNOn);   // Н/ОН — с измерителем тока
        app.processEvents();
        if (ind->isEnabled()
            && ind->currentText() == QStringLiteral("АЦП, ед")) {
            qInfo("показатель восстановлен при возврате на цепь с АЦП: да");
        } else {
            qWarning("ОШИБКА: показатель потерян при возврате на цепь с АЦП "
                     "(индекс %d, текст «%s»)", ind->currentIndex(),
                     qPrintable(ind->currentText()));
            ok = false;
        }
        feeder.stop();
        app.quit();
    });
    QTimer::singleShot(2600, [&]() { s2.start(); });

    const int rc = app.exec();
    printf(ok ? "INDICATOR TEST: OK\n" : "INDICATOR TEST: FAILED\n");
    return ok ? (rc ? 2 : 0) : 1;
}
