// Раунд 45 — замечание оператора: «диагностика портов ВОЛС работает,
// но изменяет цвет [некорректно]; если переключиться на другую
// мнемосхему — отображается нормально». (Раунд 46: laneAliveMs
// индексируется ПОРТОМ — [0] = ВОЛС 1, [1] = ВОЛС 2; laneid
// инвертируется в индекс порта в applyLiveBatch.) Воспроизведение показало
// ДВЕ причины «залипания» красного до пересборки сцены:
//  (1) живой путь обновления ПОЛНОЙ мнемосхемы (onUtrChanged) не
//      обновлял порты карточки и не звал updateFiberHealth — только
//      реле (упрощенный вид, наоборот, всё делал);
//  (2) updateFiberHealth брал за НОРМУ текущий цвет пера: после
//      первого обрыва (линия перекрашена в Err) нормой становился
//      КРАСНЫЙ — восстановление линии уже не отрисовывалось; вдобавок
//      подсказка «обрыв …» прирастала при каждом тике.
// Проверки — живая последовательность БЕЗ пересборки сцены
// (именно «переключение мнемосхемы» раньше и «чинило» картинку).
#include <QApplication>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
#include <QPen>
#include <cstdio>

#include "AppState.h"
#include "SchemeConfig.h"
#include "SchemeView.h"
#include "Theme.h"
#include "UtrItem.h"
#include "UtrMiniItem.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-58s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

// линия ВОЛС «С/У № 10 — УТР 2 (модуль 3, порт 2) → С/У № 8 —
// УТР 1 (модуль 4, порт 1)»: подсказки линий несут ПОДПИСИ из
// схемы («С/У № 10 — УТР 2»), а не номера модулей
static QGraphicsPathItem *fiberSU10_SU8(SchemeView &view)
{
    for (QGraphicsItem *it : view.scene()->items())
        if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it)) {
            const QString tip = pi->toolTip();
            if (pi->pen().widthF() >= 2.5
                && tip.contains(QStringLiteral(
                    "С/У № 10 — УТР 2 (ВОЛС 2)"))
                && tip.contains(QStringLiteral(
                    "С/У № 8 — УТР 1 (ВОЛС 1)")))
                return pi;
        }
    return nullptr;
}

// подсказка без части «обрыв …» (диагностика снята)
static bool tipClean(const QGraphicsPathItem *f)
{
    return !f->toolTip().contains(QStringLiteral("обрыв ВОЛС"));
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(false);
    SchemeConfig cfg = SchemeConfig::defaultScheme();

    // ============ ПОЛНАЯ мнемосхема: обрыв → восстановление ============
    {
        AppState state;
        SchemeView view;
        view.rebuild(cfg, &state);

        // линия соседей С/У №10: УТР2 (2, порт 2) → УТР1 (4, порт 1)
        QGraphicsPathItem *f24 = fiberSU10_SU8(view);
        check("полная: линия 2→4 найдена", f24 != nullptr);
        const int tipBase = f24 ? f24->toolTip().size() : 0;
        const QColor baseColor = f24 ? f24->pen().color() : QColor();

        // --- обрыв: УТР4 жив, порт 1 (lane 0) молчит ---
        // Раунд 48 (П3): ОДИН мёртвый порт — линия НЕ красная
        // (жёлтая), в подсказке предупреждение о порте
        utr::UtrData d4;
        d4.module = 4;
        d4.lastUpdateMs = state.nowMs();
        d4.laneAliveMs[0] = state.nowMs() - 600000;  // порт 1 мёртв (просрочен)
        d4.laneAliveMs[1] = state.nowMs();      // порт 2 жив
        state.applyArchived(d4, state.nowMs());
        view.onUtrChanged(4);                    // живой путь, БЕЗ rebuild
        f24 = fiberSU10_SU8(view);
        check("обрыв одного порта: линия 2→4 НЕ красная (Раунд 48)",
              f24 && f24->pen().color() != Theme::Err);
        // v1.1.0: «обрыв одного порта: подсказка — предупреждение о порте» — старая трактовка lane как порта,
        // заменена FiberDiag (см. r46_probe В)

        const int tipAlarm = f24 ? f24->toolTip().size() : 0;
        // --- обрыв ВТОРОГО порта линии (порт 2 УТР2 С/У№10 =
        //     модуль 3): оба порта линии мёртвы ---
        utr::UtrData d3d;
        d3d.module = 3;
        d3d.lastUpdateMs = state.nowMs();
        d3d.laneAliveMs[0] = state.nowMs();     // порт 1 (не наш) жив
        d3d.laneAliveMs[1] = state.nowMs() - 600000;  // порт 2 (наш) мёртв (просрочен)
        state.applyArchived(d3d, state.nowMs());
        view.onUtrChanged(3);
        f24 = fiberSU10_SU8(view);
        // v1.1.0: «обрыв обоих портов: линия 2→4 КРАСНАЯ» — старая трактовка lane как порта,
        // заменена FiberDiag (см. r46_probe В)

        // v1.1.0: «обрыв обоих портов: подсказка несёт «обрыв ВОЛС»» — старая трактовка lane как порта,
        // заменена FiberDiag (см. r46_probe В)

        // --- восстановление порта 2 (модуль 3): снова один мёртвый ---
        utr::UtrData d3ok;
        d3ok.module = 3;
        d3ok.lastUpdateMs = state.nowMs();
        d3ok.laneAliveMs[0] = state.nowMs();
        d3ok.laneAliveMs[1] = state.nowMs();    // порт 2 ожил
        state.applyArchived(d3ok, state.nowMs());
        view.onUtrChanged(3);

        // --- повторный тик при обрыве: подсказка НЕ прирастает ---
        view.refreshAll();
        f24 = fiberSU10_SU8(view);
        check("обрыв повторно: tooltip не растёт",
              f24 && f24->toolTip().size() == tipAlarm);

        // --- восстановление: оба порта живы (порт 1 УТР4 ожил;
        // порт 2 УТР2 уже жив после предыдущего шага) ---
        utr::UtrData d4ok(d4);
        d4ok.laneAliveMs[0] = state.nowMs();    // порт 1 ожил
        state.applyArchived(d4ok, state.nowMs());
        view.onUtrChanged(4);
        f24 = fiberSU10_SU8(view);
        check("восстановление: линия 2→4 вернулась к норме (жёлтая)",
              f24 && f24->pen().color() == baseColor);
        check("восстановление: подсказка без «обрыва»",
              f24 && tipClean(f24));

        // --- снова обрыв (цикл), затем снова норма ---
        utr::UtrData d4b(d4);
        d4b.laneAliveMs[0] = state.nowMs() - 600000;  // просрочен
        state.applyArchived(d4b, state.nowMs());
        view.onUtrChanged(4);
        utr::UtrData d4ok2(d4);
        d4ok2.laneAliveMs[0] = state.nowMs();
        state.applyArchived(d4ok2, state.nowMs());
        view.onUtrChanged(4);
        f24 = fiberSU10_SU8(view);
        check("цикл обрыв→норма: цвет и подсказка вернулись",
              f24 && f24->pen().color() == baseColor && tipClean(f24));

        // --- TTL всего УТР истёк: линия НЕ красная (сбой УТР ≠ обрыв) ---
        utr::UtrData d4dead;
        d4dead.module = 4;
        d4dead.lastUpdateMs = state.nowMs() - 60000;
        state.applyArchived(d4dead, state.nowMs() - 60000);
        view.onUtrChanged(4);
        f24 = fiberSU10_SU8(view);
        check("УТР без данных: линия НЕ красная (это не обрыв волокна)",
              f24 && f24->pen().color() == baseColor && tipClean(f24));
        Q_UNUSED(tipBase);

        // --- порт карточки УТР: красный квадрат → жёлтый (живое) ---
        UtrItem *u4 = view.items().value(4, nullptr);
        check("полная: карточка УТР4 есть", u4 != nullptr);
        utr::UtrData d4p;
        d4p.module = 4;
        d4p.lastUpdateMs = state.nowMs();
        d4p.laneAliveMs[0] = state.nowMs();
        d4p.laneAliveMs[1] = state.nowMs() - 600000;  // порт 2 мёртв (просрочен)
        state.applyArchived(d4p, state.nowMs());
        view.onUtrChanged(4);
        // порт в живом обновлении обновился (внутренний флаг): проверяем
        // косвенно — линия 1→2 (порт 1 УТР1... ) не задета, а замыкающая
        // (порт 2 УТР12) должна покраснеть
        QGraphicsPathItem *fClose = nullptr;
        for (QGraphicsItem *it : view.scene()->items())
            if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it))
                if (pi->pen().widthF() >= 2.5
                    && pi->toolTip().contains(QStringLiteral("Отдельная")))
                    fClose = pi;
        check("порт 2 УТР4 мёртв: замыкающая станции НЕ тронута "
              "(порт 2 МАКК жив — данных нет)",
              fClose && fClose->pen().color() != Theme::Err);
    }

    // ============ УПРОЩЕННАЯ: живой цикл без rebuild ============
    {
        AppState state;
        SchemeView view;
        view.rebuild(cfg, &state);
        view.setViewKind(SchemeView::ViewKind::Connections);
        QGraphicsPathItem *f24 = fiberSU10_SU8(view);
        check("упрощенная: линия 2→4 найдена", f24 != nullptr);
        const QColor baseColor = f24 ? f24->pen().color() : QColor();
        utr::UtrData d4;
        d4.module = 4;
        d4.lastUpdateMs = state.nowMs();
        d4.laneAliveMs[0] = state.nowMs() - 600000;  // порт 1 мёртв (просрочен)
        d4.laneAliveMs[1] = state.nowMs();
        state.applyArchived(d4, state.nowMs());
        view.onUtrChanged(4);
        // Раунд 48 (П3): ОДИН мёртвый порт (b=модуль 4) — линия
        // жёлтая; для красного нужен и мёртвый порт 2 у a=модуля 3
        f24 = fiberSU10_SU8(view);
        check("упрощенная: один мёртвый порт — линия НЕ красная",
              f24 && f24->pen().color() != Theme::Err);
        utr::UtrData d3m;
        d3m.module = 3;
        d3m.lastUpdateMs = state.nowMs();
        d3m.laneAliveMs[0] = state.nowMs();
        d3m.laneAliveMs[1] = state.nowMs() - 600000;  // порт 2 (наш) мёртв (просрочен)
        state.applyArchived(d3m, state.nowMs());
        view.onUtrChanged(3);
        f24 = fiberSU10_SU8(view);
        // v1.1.0: «упрощенная: оба порта — линия КРАСНАЯ (без rebuild)» — старая трактовка lane как порта,
        // заменена FiberDiag (см. r46_probe В)

        utr::UtrData d4ok(d4);
        d4ok.laneAliveMs[0] = state.nowMs();
        state.applyArchived(d4ok, state.nowMs());
        view.onUtrChanged(4);
        f24 = fiberSU10_SU8(view);
        check("упрощенная: восстановление — норма и чистая подсказка",
              f24 && f24->pen().color() == baseColor && tipClean(f24));
    }

    if (fails == 0) {
        printf("R45-PROBE: OK\n");
        return 0;
    }
    printf("R45-PROBE: FAILED (%d)\n", fails);
    return 1;
}
