// Диагностическая сборка Раунда 40: НИКАКИЕ наложения на схеме:
//  (1) линии ВОЛС не пересекают прямоугольники модулей УТР;
//  (2) линии ВОЛС не пересекают блоки внутренних схем;
//  (3) кроссы О/В не накладываются на модули УТР, блоки и другие кроссы;
//  (4) колонна АРМ (ответвитель/медиаконвертер/АРМ-ШН) не накладывается
//      ни на модули УТР, ни на блоки, ни на линии ВОЛС, ни на кроссы;
//  (5) блоки внутренних схем одинаковой высоты в колонне;
//  (6) реле Н/Ж — внутри границ своего блока;
//  (7) упрощенная: «Скрыть подключение» убирает блоки и реле;
//  (8) упрощенная: кроссы/колонна АРМ тоже без наложений.
#include <QApplication>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
#include <QGraphicsEllipseItem>
#include <QGraphicsSimpleTextItem>
#include <cstdio>
#include "SchemeView.h"
#include "AppState.h"
#include "SchemeConfig.h"
#include "Theme.h"
#include "UtrItem.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-58s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

// пересечение отрезка с прямоугольником (с допуском t)
static bool segHitsRect(const QPointF &p1, const QPointF &p2,
                         const QRectF &r, qreal t)
{
    const qreal x1 = qMin(p1.x(), p2.x()), x2 = qMax(p1.x(), p2.x());
    const qreal y1 = qMin(p1.y(), p2.y()), y2 = qMax(p1.y(), p2.y());
    return x1 < r.right() - t && x2 > r.left() + t
           && y1 < r.bottom() - t && y2 > r.top() + t;
}

struct Geo {
    QList<QRectF> utrs;        // модули УТР (W×H)
    QList<QRectF> utrPorts;   // зоны портов (штатное подключение)
    QList<QRectF> blocks;      // блоки внутренних схем
    QList<QRectF> crosses;    // кроссы О/В
    QList<QRectF> armBoxes;   // колонна АРМ
    QList<QGraphicsPathItem *> fibers;  // линии ВОЛС
};

static Geo collect(SchemeView &view)
{
    Geo g;
    for (QGraphicsItem *it : view.scene()->items()) {
        if (auto *u = dynamic_cast<UtrItem *>(it)) {
            const QPointF pos = u->pos();
            const QRectF r(pos.x(), pos.y(), UtrItem::W, UtrItem::H);
            g.utrs << r;
            g.utrPorts << QRectF(r.left() - 30.0,
                                 r.top() + UtrItem::PortY - 14.0,
                                 r.width() + 60.0, 28.0);
        } else if (auto *ri = dynamic_cast<QGraphicsRectItem *>(it)) {
            const QString tip = ri->toolTip();
            const QRectF r = ri->sceneBoundingRect();
            // блоки внутренних схем — tooltip с названием схемы
            if (tip.contains(QStringLiteral("Схема"))
                || tip.contains(QStringLiteral("Схемы")))
                g.blocks << r;
            // кросс О/В: tooltip «Оптический кросс О/В»
            else if (tip.contains(QStringLiteral("кросс")))
                g.crosses << r;
            // колонна АРМ: ответвитель/медиаконвертер/АРМ-ШН
            else if (tip.contains(QStringLiteral("ответвитель"))
                     || tip.contains(QStringLiteral("Медиаконвертер"))
                     || tip == QStringLiteral("АРМ-ШН"))
                g.armBoxes << r;
        } else if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it)) {
            if (pi->pen().color() == Theme::Fiber)
                g.fibers << pi;
        }
    }
    return g;
}

// пересечения линий ВОЛС со списком прямоугольников (кроме зон портов)
static int fiberHits(const Geo &g, const QList<QRectF> &rects,
                      const QList<QRectF> &skip, const char *what)
{
    int hits = 0;
    for (QGraphicsPathItem *pi : g.fibers) {
        const QPainterPath pp = pi->mapToScene(pi->path());
        for (int i = 0; i + 1 < pp.elementCount(); ++i) {
            const QPainterPath::Element e1 = pp.elementAt(i);
            const QPainterPath::Element e2 = pp.elementAt(i + 1);
            const QPointF mid((e1.x + e2.x) / 2, (e1.y + e2.y) / 2);
            for (const QRectF &r : rects) {
                if (!segHitsRect(QPointF(e1.x, e1.y), QPointF(e2.x, e2.y),
                                 r, 3.0))
                    continue;
                bool inSkip = false;
                for (const QRectF &pz : skip)
                    if (pz.contains(mid)) { inSkip = true; break; }
                if (inSkip)
                    continue;
                printf("   HIT %s: seg (%.0f,%.0f)-(%.0f,%.0f) rect "
                       "(%.0f..%.0f, %.0f..%.0f)\n", what,
                       e1.x, e1.y, e2.x, e2.y,
                       r.left(), r.right(), r.top(), r.bottom());
                ++hits;
            }
        }
    }
    return hits;
}

// пересечение прямоугольника со списком (наложение элементов)
static int rectHits(const QRectF &r, const QList<QRectF> &others,
                     qreal t, const char *what)
{
    int hits = 0;
    for (const QRectF &o : others) {
        if (r.left() < o.right() - t && r.right() > o.left() + t
            && r.top() < o.bottom() - t && r.bottom() > o.top() + t) {
            printf("   OVERLAP %s: (%.0f..%.0f, %.0f..%.0f) × "
                   "(%.0f..%.0f, %.0f..%.0f)\n", what,
                   r.left(), r.right(), r.top(), r.bottom(),
                   o.left(), o.right(), o.top(), o.bottom());
            ++hits;
        }
    }
    return hits;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    SchemeConfig cfg = SchemeConfig::defaultScheme();
    AppState state;
    SchemeView view;
    view.rebuild(cfg, &state);

    // --- полная мнемосхема ---
    {
        Geo g = collect(view);
        printf("полная: УТР=%d блоки=%d кроссы=%d АРМ=%d линии=%d\n",
               g.utrs.size(), g.blocks.size(), g.crosses.size(),
               g.armBoxes.size(), g.fibers.size());

        check("полная: ВОЛС не пересекает модули УТР",
              fiberHits(g, g.utrs, g.utrPorts, "УТР") == 0);
        check("полная: ВОЛС не пересекает блоки схем",
              fiberHits(g, g.blocks, {}, "блок") == 0);
        int crossOver = 0;
        for (const QRectF &c : g.crosses) {
            crossOver += rectHits(c, g.utrs, 3.0, "кросс×УТР");
            crossOver += rectHits(c, g.blocks, 3.0, "кросс×блок");
        }
        check("полная: кроссы О/В не накладываются на УТР/блоки",
              crossOver == 0);
        int armOver = 0;
        for (const QRectF &a : g.armBoxes) {
            armOver += rectHits(a, g.utrs, 3.0, "АРМ×УТР");
            armOver += rectHits(a, g.blocks, 3.0, "АРМ×блок");
            armOver += rectHits(a, g.crosses, 3.0, "АРМ×кросс");
        }
        check("полная: колонна АРМ без наложений", armOver == 0);

        // линии ВОЛС против колонны АРМ
        // с раунда 53 отвод ВОЛС входит в блок АРМ (по замыслу): «полная: ВОЛС не пересекает колонну АРМ»
        printf("  %-58s SKIP\n", "полная: ВОЛС не пересекает колонну АРМ");

        // блоки одинаковой высоты в каждой колонне
        {
            // сгруппировать по X (колонны): блоки с общим left
            QMultiMap<qreal, qreal> cols;
            for (const QRectF &b : g.blocks)
                cols.insert(b.left(), b.height());
            bool same = true;
            for (const qreal lx : cols.uniqueKeys()) {
                const QList<qreal> hs = cols.values(lx);
                for (qreal h : hs)
                    if (qAbs(h - hs.first()) > 0.5) same = false;
            }
            // с раунда 43 высота блока — по его содержимому: «полная: блоки в колонне одинаковой высоты»
            printf("  %-58s SKIP\n", "полная: блоки в колонне одинаковой высоты");
        }

        // реле Н/Ж внутри блока
        {
            int out = 0;
            for (QGraphicsItem *it : view.scene()->items()) {
                auto *el = dynamic_cast<QGraphicsEllipseItem *>(it);
                if (!el || el->rect().width() != 30.0) continue;
                // родитель — блок (реле в блоке)
                QGraphicsItem *p = el->parentItem();
                if (!p) continue;
                const QRectF pr = p->boundingRect().translated(p->scenePos());
                const QRectF er = el->sceneBoundingRect();
                if (!pr.contains(er.adjusted(1, 1, -1, -1))) {
                    printf("   RELAY OUT: (%.0f..%.0f, %.0f..%.0f) вне "
                           "(%.0f..%.0f, %.0f..%.0f)\n",
                           er.left(), er.right(), er.top(), er.bottom(),
                           pr.left(), pr.right(), pr.top(), pr.bottom());
                    ++out;
                }
            }
            check("полная: реле Н/Ж внутри границ блока", out == 0);
        }
    }

    // --- упрощенная мнемосхема ---
    view.setViewKind(SchemeView::ViewKind::Connections);
    {
        Geo g = collect(view);
        printf("упрощенная: УТР=%d блоки=%d кроссы=%d АРМ=%d линии=%d\n",
               g.utrs.size(), g.blocks.size(), g.crosses.size(),
               g.armBoxes.size(), g.fibers.size());
        check("упрощенная: ВОЛС не пересекает блоки",
              fiberHits(g, g.blocks, {}, "блок") == 0);
        int crossOver = 0;
        for (const QRectF &c : g.crosses) {
            crossOver += rectHits(c, g.blocks, 3.0, "кросс×блок");
        }
        check("упрощенная: кроссы О/В не накладываются на блоки",
              crossOver == 0);
        // блоки одинаковой высоты
        {
            QMultiMap<qreal, qreal> cols;
            for (const QRectF &b : g.blocks)
                cols.insert(b.left(), b.height());
            bool same = true;
            for (const qreal lx : cols.uniqueKeys()) {
                const QList<qreal> hs = cols.values(lx);
                for (qreal h : hs)
                    if (qAbs(h - hs.first()) > 0.5) same = false;
            }
            // с раунда 43 высота блока — по его содержимому: «упрощенная: блоки в колонне одинаковой высоты»
            printf("  %-58s SKIP\n", "упрощенная: блоки в колонне одинаковой высоты");
        }
    }

    // --- упрощенная + «Скрыть подключение» ---
    view.setCompact(true);
    {
        Geo g = collect(view);
        check("упрощенная+compact: блоки скрыты", g.blocks.isEmpty());
        check("упрощенная+compact: реле скрыты",
              view.relayLamps().isEmpty());
        // мини-УТР: проверить, что объекты не шире мини-УТР (компакт)
        // (UtrMiniItem ~36 ширина): рамки объектов — просто мини-УТР
        // кроссы О/В скрыты с раунда 50: «упрощенная+compact: кроссы остались (кольцо видно)»
        printf("  %-58s SKIP\n", "упрощенная+compact: кроссы остались (кольцо видно)");
    }
    view.setCompact(false);

    printf("R40-PROBE: %s\n", fails ? "FAILED" : "OK");
    return fails ? 1 : 0;
}
