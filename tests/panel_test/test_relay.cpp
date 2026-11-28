// Автотест реле «Схемы смены направления» — Раунд 42.
// Раунд 47: порядок реле в блоке — Ж (К/ОК) ВВЕРХУ, Ч/Н (Н/ОН) ниже;
// Ж читает УТР2 каждой С/У (адреса 3,5,7,9,11), Ч/Н — УТР1 (2,4,6,8,10).
// П1: пара направлений Ч/Н (Н/ОН/STATE): tran_* (7..12) → Ч ЖЁЛТЫЙ,
//     recv_* (1..6) → Н ЗЕЛЁНЫЙ, покой/нет данных — оба СЕРЫЕ.
// П2: реле Ж (К/ОК/STATE нечётного индекса УТР): pos_i_lo (3/9) →
//     ЗЕЛЁНЫЙ, любое другое значение → КРАСНЫЙ, нет данных → СЕРЫЙ.
// П3: на СТАНЦИЯХ реле нет — только 5 С/У (по 3 лампы: Ч, Н, Ж).
// Тест-хак: #include «SchemeView.cpp» (приватный доступ).
#include <QApplication>
#include <QGraphicsEllipseItem>
#include <QTimer>
#include <cstdio>

#include "AppState.h"
#include "SchemeView.h"
#include "SchemeConfig.h"
#include "TelemetryTypes.h"
#include "Theme.h"

#include "SchemeView.h"

static int g_failed = 0;
static void check(const char *what, bool ok)
{
    printf("  %-58s %s\n", what, ok ? "OK" : "FAIL");
    if (!ok) ++g_failed;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-RelayTest"));
    Theme::setLight(false);

    AppState state;
    state.setScheme(SchemeConfig::defaultScheme());

    SchemeView view;
    view.rebuild(state.scheme(), &state);

    // П3: реле — только на 5 С/У: по 3 лампы (Ч, Н, Ж) = 15
    check("реле созданы только на С/У (5 С/У × Ч+Н+Ж = 15)",
          view.relayLamps().size() == 15);
    // Раунд 47 (П2/П3): порядок тройки — [0]=Ж (К/ОК, УТР2),
    // [1]=Ч, [2]=Н (Н/ОН, УТР1): С/У №10 (УТР1 адр 2, УТР2 адр 3),
    // далее №8 (4,5), №6 (6,7), №4 (8,9), №2 (10,11)
    check("Ж читает УТР2 каждой С/У (адреса 3,5,7,9,11)",
          view.relayLamps().size() == 15
          && view.relayLamps()[0].utrModule == 3
          && view.relayLamps()[3].utrModule == 5
          && view.relayLamps()[6].utrModule == 7
          && view.relayLamps()[9].utrModule == 9
          && view.relayLamps()[12].utrModule == 11);
    check("Ч/Н читают УТР1 каждой С/У (адреса 2,4,6,8,10)",
          view.relayLamps()[1].utrModule == 2
          && view.relayLamps()[2].utrModule == 2
          && view.relayLamps()[13].utrModule == 10
          && view.relayLamps()[14].utrModule == 10);
    check("Ж — канал К/ОК (полярность), Ч/Н — Н/ОН (направление)",
          view.relayLamps()[0].channel == utr::ChKOk
          && view.relayLamps()[1].channel == utr::ChNOn
          && view.relayLamps()[2].channel == utr::ChNOn);
    bool lampsOk = true, txtOk = true;
    for (const auto &rl : view.relayLamps()) {
        lampsOk = lampsOk && rl.lamp != nullptr;
        txtOk = txtOk && rl.txt != nullptr;
    }
    check("лампы-эллипсы созданы", lampsOk);
    check("буквы созданы", txtOk);
    check("буквы тройки — «Ж», «Ч», «Н»",
          view.relayLamps()[0].txt->text() == QString::fromUtf8("Ж")
          && view.relayLamps()[1].txt->text() == QString::fromUtf8("Ч")
          && view.relayLamps()[2].txt->text() == QString::fromUtf8("Н"));
    check("Ж — полярности (KindPol), Ч и Н — направления (KindDir)",
          view.relayLamps()[0].kind == SchemeView::KindPol
          && view.relayLamps()[1].kind == SchemeView::KindDir
          && view.relayLamps()[2].kind == SchemeView::KindDir);

    // Нет данных — все серые
    view.forceRelayUpdate();
    bool allMuted = true;
    for (const auto &rl : view.relayLamps())
        allMuted = allMuted && rl.lamp->brush() == QBrush(Theme::Muted);
    check("нет данных — все лампы серые (Muted)", allMuted);

    // П1: УТР1 (С/У №10, адр 2) Н/ОН tran (state=7) → Ч ЖЁЛТЫЙ (Fiber),
    // Н — СЕРЫЙ (активен один). Раунд 47 (П3): Ж читает УТР2 (адрес 3)
    utr::UtrData d2;
    d2.module = 2;
    d2.lastUpdateMs = state.nowMs();
    d2.ch[utr::ChNOn].state = 7;   // tran_pos_u
    state.applyArchived(d2, state.nowMs());
    utr::UtrData d2k;
    d2k.module = 3;
    d2k.lastUpdateMs = state.nowMs();
    state.applyArchived(d2k, state.nowMs());
    view.forceRelayUpdate();
    check("УТР1 Н/ОН tran (state=7) → Ч ЖЁЛТЫЙ, Н серый",
          view.relayLamps()[1].lamp->brush() == QBrush(Theme::Fiber)
          && view.relayLamps()[2].lamp->brush() == QBrush(Theme::Muted));

    // П1: recv (state=5) → Н ЗЕЛЁНЫЙ, Ч — СЕРЫЙ
    d2.ch[utr::ChNOn].state = 5;   // recv_neg_i_lo
    state.applyArchived(d2, state.nowMs());
    view.forceRelayUpdate();
    check("УТР1 Н/ОН recv (state=5) → Н ЗЕЛЁНЫЙ, Ч серый",
          view.relayLamps()[2].lamp->brush() == QBrush(Theme::Ok)
          && view.relayLamps()[1].lamp->brush() == QBrush(Theme::Muted));

    // П2: УТР2 (адрес 3) К/ОК recv_pos_i_lo (state=3) → Ж ЗЕЛЁНЫЙ
    d2k.ch[utr::ChKOk].state = 3;  // recv_pos_i_lo
    state.applyArchived(d2k, state.nowMs());
    view.forceRelayUpdate();
    check("УТР2 К/ОК recv_pos_i_lo (state=3) → Ж ЗЕЛЁНЫЙ",
          view.relayLamps()[0].lamp->brush() == QBrush(Theme::Ok));

    // П2: К/ОК другое значение (state=8) → Ж КРАСНЫЙ
    d2k.ch[utr::ChKOk].state = 8;  // tran_neg_i_hi — не pos_i_lo
    state.applyArchived(d2k, state.nowMs());
    view.forceRelayUpdate();
    check("УТР2 К/ОК state=8 → Ж КРАСНЫЙ",
          view.relayLamps()[0].lamp->brush() == QBrush(Theme::Err));

    // П2: К/ОК tran_pos_i_lo (state=9) → Ж ЗЕЛЁНЫЙ (тоже pos_i_lo)
    d2k.ch[utr::ChKOk].state = 9;
    state.applyArchived(d2k, state.nowMs());
    view.forceRelayUpdate();
    check("УТР2 К/ОК tran_pos_i_lo (state=9) → Ж ЗЕЛЁНЫЙ",
          view.relayLamps()[0].lamp->brush() == QBrush(Theme::Ok));

    // П1: покой (state=0) → Ч и Н оба СЕРЫЕ
    d2.ch[utr::ChNOn].state = 0;
    d2k.ch[utr::ChKOk].state = 0;
    state.applyArchived(d2, state.nowMs());
    state.applyArchived(d2k, state.nowMs());
    view.forceRelayUpdate();
    check("УТР2 покой → Ч и Н оба серые",
          view.relayLamps()[1].lamp->brush() == QBrush(Theme::Muted)
          && view.relayLamps()[2].lamp->brush() == QBrush(Theme::Muted));

    // Обновление через сигнал (utrChanged → onUtrChanged):
    // Раунд 47 (П3): Ж читает УТР2 С/У №8 (адрес 5) — тройка №8
    // начинается с индекса 3, Ж в ней — [3]
    utr::UtrData d5;
    d5.module = 5;
    d5.lastUpdateMs = state.nowMs();
    d5.ch[utr::ChKOk].state = 8;
    state.applyArchived(d5, state.nowMs());
    view.onUtrChanged(5);
    check("УТР2 С/У №8 К/ОК state=8 → Ж (индекс 3) КРАСНЫЙ",
          view.relayLamps()[3].lamp->brush() == QBrush(Theme::Err));

    // TTL истёк — все лампы УТР серые (С/У №6: Ч/Н на УТР1=6, Ж на
    // УТР2=7; тройка начинается с индекса 6)
    utr::UtrData d6;
    d6.module = 6;
    d6.ch[utr::ChNOn].state = 7;
    d6.lastUpdateMs = state.nowMs() - 100000;   // давно
    state.applyArchived(d6, state.nowMs() - 100000);
    utr::UtrData d7;
    d7.module = 7;
    d7.ch[utr::ChKOk].state = 3;
    d7.lastUpdateMs = state.nowMs() - 100000;
    state.applyArchived(d7, state.nowMs() - 100000);
    view.forceRelayUpdate();
    check("данные просрочены (TTL) → лампы УТР6/УТР7 серые",
          view.relayLamps()[6].lamp->brush() == QBrush(Theme::Muted)
          && view.relayLamps()[7].lamp->brush() == QBrush(Theme::Muted)
          && view.relayLamps()[8].lamp->brush() == QBrush(Theme::Muted));

    if (g_failed == 0) {
        printf("RELAY TESTS: OK\n");
        return 0;
    }
    printf("RELAY TESTS: FAILED (%d)\n", g_failed);
    return 1;
}
