// v1.0.6: тест управления USB-реле MP709 (mock-режим, без железа).
//
// Проверяется контракт «реле включается при ошибках, выключается когда
// ошибок нет», «мониторинг всегда» (в т.ч. при воспроизведении архива):
//   A) конфиг: выключено — контроль не активен;
//   B) включено (мок): без данных все УТР «пропали» → реле ВКЛ;
//   C) данные пошли от всех УТР → ошибок нет → реле ВЫКЛ;
//   D) один УТР замолчал (TTL истёк) → реле ВКЛ;
//   E) порт ВОЛС умер (lane-часы просрочены, УТР жив) → реле ВКЛ;
//   F) при воспроизведении архива живой приём мониторится (реле
//      реагирует на пропажу ЖИВОГО УТР во время просмотра архива);
//   G) invert: ошибки → ВЫКЛ, нет ошибок → ВКЛ;
//   H) антидребезг: повторные тики без смены состояния не «пишут»
//      в реле (stateChanged не излучается повторно).
#include <QApplication>
#include <QTemporaryDir>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cstdio>

#include "AppState.h"
#include "Umrec.h"
#include "PlaybackDriver.h"
#include "RelayController.h"
#include "SchemeConfig.h"
#include "TelemetryTypes.h"
#include "UdpTelemetry.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-58s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

// Ожидание с прокачкой событий (тики таймеров контроля)
static void waitMs(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

// Кормление живого зеркала: данные УТР module (модуль жив,
// порты ВОЛС отмечены кадрами). hsrLane: 1 → порт ВОЛС 1,
// 0 → порт ВОЛС 2 (инверсия laneid), -1 → не слать кадр порта.
static void feedUtr(AppState &state, int module, quint64 nowMs,
                    int port1Lane = 1, int port2Lane = 0)
{
    TelemetryBatch b;
    TelemetryBatch::UdiagLine l;
    l.module = module;
    l.devTimeMs = 1000;
    l.msgSeq = 1;
    l.chIdx = 0;
    l.data.hasAdc = true;
    l.data.adcA = 100;
    if (port1Lane >= 0) { l.hsrLane = port1Lane; b.lines << l; }
    if (port2Lane >= 0) { l.hsrLane = port2Lane; b.lines << l; }
    state.applyLiveBatch(b);
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    AppState state;
    state.setScheme(SchemeConfig::defaultScheme());   // 12 УТР
    SchemeSettings &st = state.settings();
    st.ttlMs = 1000;                                  // короткий TTL для теста

    RelayController relay(&state);
    QStringList diag;
    QObject::connect(&relay, &RelayController::diagMessage,
                     [&diag](const QString &m) { diag << m; });

    printf("A) реле выключено конфигурацией\n");
    {
        RelayController::Config cfg;   // enabled = false
        relay.applyConfig(cfg);
        check("контроль выключен", !relay.config().enabled);
        relay.setTarget(true);
        check("мок-устройство не открывалось", !relay.relayOpen());
    }

    printf("B) включено (мок): все УТР пропали\n");
    int spy = 0;
    QObject::connect(&relay, &RelayController::stateChanged,
                     [&spy](bool, const QString &) { ++spy; });
    {
        RelayController::Config cfg;
        cfg.enabled = true;
        cfg.mock = true;
        cfg.checkMs = 200;
        relay.applyConfig(cfg);
        // v1.1: первые TTL мс после старта «нет данных» — не ошибка
        // (данные ещё не успели прийти); TTL теста — 1000 мс
        waitMs(1400);
        check("реле ВКЛ (нет данных)", relay.targetOn());
        // v1.1: при ошибке реле МИГАЕТ (полупериод blinkMs, 500 мс)
        bool sawOn = false, sawOff = false;
        for (int i = 0; i < 14; ++i) {
            waitMs(100);
            (relay.outputOn() ? sawOn : sawOff) = true;
        }
        check("при ошибке реле мигает (ВКЛ и ВЫКЛ за 1.4 с)", sawOn && sawOff);
        check("stateChanged излучён (ВКЛ)", spy >= 1);
        check("диагностика называет УТР",
              diag.join(QLatin1Char(' '))
                  .contains(QStringLiteral("УТР")));

    }

    printf("C) данные от всех УТР → ошибок нет\n");
    {
        spy = 0;
        diag.clear();
        const quint64 now = quint64(QDateTime::currentMSecsSinceEpoch());
        for (int m = 1; m <= 12; ++m)
            feedUtr(state, m, now);
        waitMs(600);
        check("реле ВЫКЛ (все УТР живы)", !relay.targetOn());
    }

    printf("D) один УТР замолчал дольше TTL\n");
    {
        spy = 0;
        const quint64 now = quint64(QDateTime::currentMSecsSinceEpoch());
        for (int m = 1; m <= 11; ++m)      // УТР 12 молчит
            feedUtr(state, m, now);
        waitMs(2200);                       // TTL 1000 мс истёк
        check("реле ВКЛ (УТР 12 пропал)", relay.targetOn());
    }

    printf("E) порт ВОЛС умер (УТР жив)\n");
    {
        spy = 0;
        const quint64 now = quint64(QDateTime::currentMSecsSinceEpoch());
        for (int m = 1; m <= 12; ++m)
            if (m == 5)
                // УТР 5: данные идут, но кадры ТОЛЬКО в порт ВОЛС 1
                feedUtr(state, m, now, 1, -1);
            else
                feedUtr(state, m, now);
        waitMs(2200);
        check("реле ВКЛ (порт ВОЛС 2 УТР 5 умер)", relay.targetOn());
    }

    printf("F) мониторинг при воспроизведении архива\n");
    {
        spy = 0;
        const quint64 now = quint64(QDateTime::currentMSecsSinceEpoch());
        for (int m = 1; m <= 12; ++m)
            feedUtr(state, m, now);
        waitMs(600);
        check("реле ВЫКЛ до архива", !relay.targetOn());
        // Архив для воспроизведения — маленький захват .umrec во
        // временном каталоге (прежде — внешний каталог bench-small)
        QTemporaryDir tmp;
        const QString umrecPath = tmp.filePath(QStringLiteral("t.umrec"));
        {
            UmrecWriter w;
            w.start(umrecPath, 1000000);
            w.writeDatagram(QByteArray(16, char(1)), 0x0AFA0001, 30000,
                            12345, 1000000);
            w.writeDatagram(QByteArray(16, char(2)), 0x0AFA0001, 30000,
                            12345, 3000000);
            w.stop();
        }
        QString err;
        state.playback()->openSync(umrecPath, &err);
        check("архив открыт", state.playback()->isOpen());
        waitMs(2200);           // живой поток молчит → ошибка
        check("реле ВКЛ при открытом архиве (живой УТР пропал)",
              relay.targetOn());
        state.playback()->close();
    }

    printf("G) инверсия\n");
    {
        RelayController::Config cfg;
        cfg.enabled = true;
        cfg.mock = true;
        cfg.invert = true;
        cfg.checkMs = 200;
        relay.applyConfig(cfg);
        waitMs(600);
        // Данных нет (после F) → ошибки → при invert реле ВЫКЛ
        check("инверсия: ошибки → ВЫКЛ", !relay.targetOn());
        const quint64 now = quint64(QDateTime::currentMSecsSinceEpoch());
        for (int m = 1; m <= 12; ++m)
            feedUtr(state, m, now);
        waitMs(600);
        check("инверсия: без ошибок → ВКЛ", relay.targetOn());
    }

    printf("H) антидребезг\n");
    {
        RelayController::Config cfg;
        cfg.enabled = true;
        cfg.mock = true;
        cfg.checkMs = 200;
        relay.applyConfig(cfg);
        // Данные не приходят: после G (invert) уровень при тех же
        // ошибках сменился на прямой — ждём УСТОЙЧИВОГО состояния
        waitMs(800);
        const bool stable = relay.targetOn();
        const int cnt1 = spy;
        waitMs(800);            // состояние не меняется (данных нет)
        check("повторные тики не дёргают stateChanged",
              spy == cnt1 && relay.targetOn() == stable);
    }

    printf("ИТОГ: ошибок %d — %s\n", fails,
           fails == 0 ? "MP709 RELAY TEST: OK" : "MP709 RELAY TEST: FAILED");
    return fails == 0 ? 0 : 1;
}
