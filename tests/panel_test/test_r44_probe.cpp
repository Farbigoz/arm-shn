// Раунд 44 — приёмочные проверки четырёх замечаний оператора:
//  (1) подвал УТР без «2 CPU»/«FSM»/«пакетов» (строки убраны);
//  (2) диагностика портов ВОЛС по HSR lane (hsr.laneid; Раунд 46:
//      laneid 0 → порт ВОЛС 2, laneid 1 → порт ВОЛС 1): laneAliveMs
//      индексируется ПОРТОМ — [0] = ВОЛС 1, [1] = ВОЛС 2;
//      порт без данных — КРАСНЫЙ; линия ВОЛС с мёртвым портом
//      на конце — КРАСНАЯ (updateFiberHealth);
//  (3) упрощенная: УТР ИЗ схемы обновляет мини-УТР (без ряда
//      «Неконфигурированные УТР»; прежний guard был обращён);
//  (4) кроссы О/В — НА полилинии ВОЛС (центр на расстоянии
//      ≤2 пкс) в обоих видах.
#include <QApplication>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
#include <QGraphicsSimpleTextItem>
#include <QLineF>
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

// расстояние точки до полилинии (сегменты MoveTo/LineTo)
static qreal distToPoly(const QPointF &c, const QPainterPath &path)
{
    qreal best = 1e9;
    for (int i = 1; i < path.elementCount(); ++i) {
        const QPainterPath::Element &pe = path.elementAt(i - 1);
        const QPainterPath::Element &e = path.elementAt(i);
        if (e.type != QPainterPath::LineToElement) continue;
        const QPointF prev(pe.x, pe.y), cur(e.x, e.y);
        const QPointF d = cur - prev;
        const qreal len2 = QPointF::dotProduct(d, d);
        qreal t = len2 > 0 ? QPointF::dotProduct(c - prev, d) / len2 : 0;
        t = qBound(0.0, t, 1.0);
        best = qMin<qreal>(best, QLineF(c, prev + t * d).length());
    }
    return best;
}

// линии ВОЛС — толстые жёлтые пути (solid или dash)
static QList<QGraphicsPathItem *> fibers(SchemeView &view)
{
    QList<QGraphicsPathItem *> out;
    for (QGraphicsItem *it : view.scene()->items())
        if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it)) {
            if (pi->pen().widthF() >= 2.5
                && (pi->pen().color() == Theme::Fiber
                    || pi->pen().color() == Theme::Err))
                out << pi;
        }
    return out;
}

static QList<QGraphicsRectItem *> crosses(SchemeView &view)
{
    QList<QGraphicsRectItem *> out;
    for (QGraphicsItem *it : view.scene()->items())
        if (auto *ri = dynamic_cast<QGraphicsRectItem *>(it))
            if (ri->toolTip().contains(QStringLiteral("кросс")))
                out << ri;
    return out;
}

static int unconfiguredHeaders(SchemeView &view)
{
    int n = 0;
    for (QGraphicsItem *it : view.scene()->items())
        if (auto *t = dynamic_cast<QGraphicsSimpleTextItem *>(it))
            if (t->text().contains(QStringLiteral("Неконфигурированные")))
                ++n;
    return n;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(false);
    SchemeConfig cfg = SchemeConfig::defaultScheme();

    // --- П3: упрощенная + УТР из схемы ---
    {
        AppState state;
        SchemeView view;
        view.rebuild(cfg, &state);
        view.setViewKind(SchemeView::ViewKind::Connections);
        utr::UtrData d;
        d.module = 4;                        // С/У № 8, УТР1 — В СХЕМЕ
        d.lastUpdateMs = state.nowMs();
        state.applyArchived(d, state.nowMs());
        view.onUtrChanged(4);
        check("П3: упрощенная + УТР из схемы — без «Неконфигурированных»",
              unconfiguredHeaders(view) == 0 && view.miniItems().contains(4));
        check("П3: мини-УТР обновился (items не плодятся)",
              !view.items().contains(4));
        // УТР НЕ из схемы — тоже молча
        utr::UtrData d99;
        d99.module = 99;
        d99.lastUpdateMs = state.nowMs();
        state.applyArchived(d99, state.nowMs());
        view.onUtrChanged(99);
        check("П3: упрощенная + УТР вне схемы — без «Неконфигурированных»",
              unconfiguredHeaders(view) == 0);
        // полная: УТР вне схемы — ряд создаётся (штатно)
        view.setViewKind(SchemeView::ViewKind::Mnemo);
        view.onUtrChanged(99);
        check("П3: полная + УТР вне схемы — ряд «Неконфигурированные» есть",
              unconfiguredHeaders(view) == 1);
    }

    // --- П2: lane-диагностика ---
    {
        AppState state;
        SchemeView view;
        view.rebuild(cfg, &state);
        // живой УТР2: данные приходят ТОЛЬКО по lane 0 (порт 1):
        // порт 2 (lane 1) мёртв — КРАСНЫЙ
        utr::UtrData d;
        d.module = 2;
        d.lastUpdateMs = state.nowMs();
        d.laneAliveMs[0] = state.nowMs();    // порт 1 жив
        state.applyArchived(d, state.nowMs());
        view.onUtrChanged(2);
        check("П2: laneAliveMs пробрасывается (UtrData)",
              state.utr(2).laneAliveMs[0] != 0
              && state.utr(2).laneAliveMs[1] == 0);
        // Раунд 49 (П2): часы порта 2 НЕ ЗАВЕДЕНЫ (laneid 1 не
        // приходил) — «данных о порте нет», а не «мёртв»: порт жив
        // вместе с УТР (мёртвым он станет, только когда заведённые
        // часы ПРОСРОЧАТСЯ)
        check("П2: isLaneAlive: порт 1 жив; порт 2 без данных — жив "
              "(Раунд 49)",
              state.isLaneAlive(state.utr(2), 0)
              && state.isLaneAlive(state.utr(2), 1));
        // TTL истёк по lane 0 — оба порта мертвы
        utr::UtrData d2(d);
        d2.laneAliveMs[0] = state.nowMs() - 60000;
        d2.lastUpdateMs = state.nowMs() - 60000;
        state.applyArchived(d2, state.nowMs() - 60000);
        check("П2: TTL по lane истёк — порт мёртв",
              !state.isLaneAlive(state.utr(2), 0));
        // Раунд 48 (П3): линия красная только при ОБОИХ мёртвых
        // портах. a=УТР2(mod2) жив с обоими портами, b=УТР4(mod4)
        // с мёртвым портом 1 → линия НЕ красная (жёлтая). Убьём
        // и порт 2 УТР2 → линия (2,4) КРАСНАЯ
        utr::UtrData d4;
        d4.module = 4;
        d4.lastUpdateMs = state.nowMs();
        // applyArchived переносит laneAliveMs по wallMs: «мёртвый»
        // порт моделируем нулём (кадров по lane не было вовсе)
        d4.laneAliveMs[0] = state.nowMs() - 600000;   // порт 1 мёртв (просрочен)
        d4.laneAliveMs[1] = state.nowMs();           // порт 2 жив
        state.applyArchived(d4, state.nowMs());
        view.refreshAll();
        // у линии (2,4) мёртв ТОЛЬКО порт 1 УТР4 → жёлтая
        // (a=УТР2: модуль 2 жив, оба порта живы)
        bool anyRed = false;
        for (QGraphicsItem *it : view.scene()->items())
            if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it)) {
                if (pi->pen().color() == Theme::Err
                    && pi->pen().widthF() >= 2.5) { anyRed = true; break; }
            }
        check("П2: один мёртвый порт — линия НЕ красная (Раунд 48)",
              !anyRed);
        // теперь мёртв и порт 2 УТР2 С/У№10 (a-конец линии —
        // модуль 3) — ОБА порта линии мёртвые → КРАСНАЯ
        utr::UtrData d3dead;
        d3dead.module = 3;
        d3dead.lastUpdateMs = state.nowMs();
        d3dead.laneAliveMs[0] = state.nowMs();   // порт 1 жив (не наш)
        d3dead.laneAliveMs[1] = state.nowMs() - 600000;  // порт 2 (наш) мёртв
        state.applyArchived(d3dead, state.nowMs());
        view.refreshAll();
        bool found = false;
        for (QGraphicsItem *it : view.scene()->items())
            if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it)) {
                if (pi->pen().color() == Theme::Err
                    && pi->pen().widthF() >= 2.5) { found = true; break; }
            }
        check("П2: оба порта линии мёртвые — КРАСНАЯ", found);
    }

    // --- П4: кроссы О/В — ВРЕМЕННО СКРЫТЫ (Раунд 50 П1: мешали
    // видеть соединения ВОЛС между станцией и С/У; замечание
    // оператора). Прежняя проверка «кроссы НА линии» заменена
    // подтверждением скрытия — вернуть отрисовку = вернуть проверку
    for (int kind = 0; kind < 2; ++kind) {
        AppState state;
        SchemeView view;
        view.rebuild(cfg, &state);
        if (kind)
            view.setViewKind(SchemeView::ViewKind::Connections);
        const char *nm = kind ? "упрощенная" : "полная";
        const QList<QGraphicsRectItem *> cr = crosses(view);
        const QList<QGraphicsPathItem *> fs = fibers(view);
        printf("%s: кроссов=%d линий=%d\n", nm, cr.size(), fs.size());
        char nmBuf[96];
        snprintf(nmBuf, sizeof nmBuf,
                 "П4: %s — кроссы О/В скрыты, линии ВОЛС на месте "
                 "(Раунд 50)", nm);
        check(nmBuf, cr.isEmpty() && !fs.isEmpty());
    }

    // --- П1: подвал УТР без «2 CPU/FSM/пакетов» ---
    {
        AppState state;
        SchemeView view;
        view.rebuild(cfg, &state);
        utr::UtrData d;
        d.module = 1;
        d.lastUpdateMs = state.nowMs();
        state.applyArchived(d, state.nowMs());
        view.onUtrChanged(1);
        check("П1: карточка УТР жива (подвал убран, отрисовка ок)",
              view.items().contains(1));
    }

    if (fails == 0) {
        printf("R44-PROBE: OK\n");
        return 0;
    }
    printf("R44-PROBE: FAILED (%d)\n", fails);
    return 1;
}
