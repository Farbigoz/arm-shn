// Автотест TTL-контроля живых данных — механизм «magenta» (НЕТ ДАННЫХ):
//   1) телеметрия приходит — УТР жив (isAlive), сигнал utrRestored;
//   2) телеметрия прекращается (снятие питания / обрыв ВОЛС) — после TTL
//      модуль помечается потерянным: utrLost + isAlive == false;
//   3) данные возобновляются — модуль снова жив (utrRestored);
//   4) сигнал utrChanged для ЖИВЫХ данных коалесцируется (не чаще ~12 Гц):
//      частота сигналов при потоке 100 дейтаграммов/с ограничена.
//
// Сценарий 2 воспроизводит замечание оператора: «отключил питание от УТР,
// модули не стали magenta» — тест фиксирует, что переход в «нет данных»
// происходит автоматически через TTL после последнего дейтаграмма.

#include "AppState.h"
#include "SchemeConfig.h"
#include "TelemetryTypes.h"

#include <QApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QThread>
#include <QTimer>

#include <cstdio>

static int g_lost = 0;
static int g_restored = 0;
static int g_changed = 0;

static TelemetryBatch makeBatch(int module, int seq)
{
    TelemetryBatch b;
    TelemetryBatch::UdiagLine l;
    l.module = module;
    l.chIdx = utr::ChKOk;
    l.msgSeq = seq;
    l.data.devTime = quint32(seq * 50);
    l.data.state = 3;
    l.data.adcA = 120;
    l.data.adcB = 60;
    l.data.hasAdc = true;
    b.lines.append(l);
    return b;
}

// Прогон цикла событий ~ms миллисекунд (таймеры AppState работают)
static void spin(QApplication &app, int ms)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) {
        app.processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(10);
    }
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    bool ok = true;

    // Схема с коротким TTL — тест не должен длиться вечно
    SchemeConfig cfg = SchemeConfig::defaultScheme();
    cfg.settings.ttlMs = 600;
    AppState state;
    state.setScheme(cfg);

    QObject::connect(&state, &AppState::utrLost,
                     [](int) { ++g_lost; });
    QObject::connect(&state, &AppState::utrRestored,
                     [](int) { ++g_restored; });
    QObject::connect(&state, &AppState::utrChanged,
                     [](int) { ++g_changed; });

    // --- 1) Телеметрия идёт: модуль жив ---------------------------------
    for (int i = 1; i <= 15; ++i) {
        state.applyLiveBatch(makeBatch(2, i));
        spin(app, 40);          // 40 мс — коалесценция успевает отрисовать
    }
    if (!state.hasUtr(2)) {
        qWarning("ОШИБКА: живые данные не приняты");
        return 3;
    }
    if (!state.isAlive(state.utr(2))) {
        qWarning("ОШИБКА: модуль жив, но isAlive == false");
        ok = false;
    }
    spin(app, 150);             // дождаться отложенных сигналов
    if (g_changed <= 0) {
        qWarning("ОШИБКА: сигнал utrChanged не выдан для живых данных");
        ok = false;
    }
    qInfo("этап 1: жив, utrChanged=%d restored=%d", g_changed, g_restored);

    // --- 2) Телеметрия прекращается: через TTL — «нет данных» ------------
    const int changedBeforeSilence = g_changed;
    spin(app, 2200);            // TTL 600 мс + такт 250 мс
    if (state.isAlive(state.utr(2))) {
        qWarning("ОШИБКА: модуль молчит дольше TTL, но остаётся живым — "
                 "не станет magenta");
        ok = false;
    }
    if (g_lost < 1) {
        qWarning("ОШИБКА: сигнал utrLost не выдан");
        ok = false;
    }
    // После тишины допускаются только сигналы САМОГО ПЕРЕХОДА в «нет
    // данных» (onTick выдаёт utrChanged живым и отображаемым кэшем —
    // мнемосхема перерисовывает модуль в magenta). Дальше — тишина.
    const int transitionSignals = g_changed - changedBeforeSilence;
    if (transitionSignals < 1 || transitionSignals > 3) {
        qWarning("ОШИБКА: неожиданное число utrChanged при переходе в "
                 "«нет данных»: %d", transitionSignals);
        ok = false;
    }
    const int changedAtTransition = g_changed;
    spin(app, 600);             // ещё полсекунды тишины — сигналов нет
    if (g_changed != changedAtTransition) {
        qWarning("ОШИБКА: utrChanged продолжаются в тишине (%d -> %d)",
                 changedAtTransition, g_changed);
        ok = false;
    }
    qInfo("этап 2: потеря по TTL, utrLost=%d, isAlive=%s",
          g_lost, state.isAlive(state.utr(2)) ? "да" : "нет");

    // --- 3) Данные возобновились: модуль снова жив -----------------------
    state.applyLiveBatch(makeBatch(2, 100));
    spin(app, 400);             // дождаться такта onTick (250 мс)
    if (!state.isAlive(state.utr(2))) {
        qWarning("ОШИБКА: данные вернулись, но модуль не восстановился");
        ok = false;
    }
    if (g_restored < 2) {
        qWarning("ОШИБКА: сигнал utrRestored не выдан при возврате данных "
                 "(%d)", g_restored);
        ok = false;
    }
    qInfo("этап 3: восстановление, restored=%d", g_restored);

    // --- 4) Коалесценция: 100 дейтаграммов/с -> не более ~20 сигналов/с ---
    g_changed = 0;
    QElapsedTimer burst;
    burst.start();
    int sent = 0;
    while (burst.elapsed() < 2000) {
        state.applyLiveBatch(makeBatch(2, 1000 + sent));
        ++sent;
        app.processEvents(QEventLoop::AllEvents, 1);
        QThread::msleep(10);    // ~100 дейтаграммов в секунду
    }
    spin(app, 300);            // хвост коалесценции
    const double rate = double(g_changed) / 2.0;
    qInfo("этап 4: дейтаграммов %d за 2 с, utrChanged %d (%.1f Гц)",
          sent, g_changed, rate);
    // Без коалесценции было бы ~100 Гц; допускаем до 20 Гц
    if (g_changed > 40) {
        qWarning("ОШИБКА: коалесценция не работает — %d сигналов за 2 с "
                 "(%.1f Гц)", g_changed, rate);
        ok = false;
    }
    if (g_changed < 2) {
        qWarning("ОШИБКА: сигналы пропали совсем (%d за 2 с)", g_changed);
        ok = false;
    }

    printf(ok ? "TTL TEST: OK\n" : "TTL TEST: FAILED\n");
    return ok ? 0 : 1;
}
