#include <QApplication>
#include <QGraphicsPathItem>
#include <QPen>
#include <QLineF>
#include <QtMath>
#include <cstdio>
#include "AppState.h"
#include "SchemeConfig.h"
#include "SchemeView.h"
#include "Theme.h"

// П4: центр кросса — РЯДОМ с полилинией какой-то линии ВОЛС
// (QPainterPath нулевой толщины — contains() ложно возвращает
// false для точек НА пути; меряем расстояние до сегментов)
static qreal distToPoly(const QPointF &c, const QPainterPath &path)
{
    qreal best = 1e9;
    for (int i = 0; i < path.elementCount(); ++i) {
        const QPainterPath::Element &e = path.elementAt(i);
        QPointF prev;
        bool hasPrev = false;
        if (e.type == QPainterPath::MoveToElement) {
            prev = QPointF(e.x, e.y);
            hasPrev = true;
            continue;
        }
        // линия — только прямые сегменты (LineTo): берём отрезки
        QPointF cur(e.x, e.y);
        if (e.type != QPainterPath::LineToElement) continue;
        // prev установлен предыдущим MoveTo/LineTo
        // (упрощённо: через elementAt(i-1))
        const QPainterPath::Element &pe = path.elementAt(i - 1);
        prev = QPointF(pe.x, pe.y);
        Q_UNUSED(hasPrev);
        // расстояние точка-отрезок
        const QPointF d = cur - prev;
        const qreal len2 = QPointF::dotProduct(d, d);
        qreal t = len2 > 0 ? QPointF::dotProduct(c - prev, d) / len2 : 0;
        t = qBound(0.0, t, 1.0);
        const QPointF proj = prev + t * d;
        best = qMin<qreal>(best, QLineF(c, proj).length());
    }
    return best;
}

static bool centerOnPath(const QPointF &c, QList<QGraphicsPathItem *> fs)
{
    for (QGraphicsPathItem *f : fs)
        if (distToPoly(c, f->path()) <= 2.0) return true;
    return false;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(false);
    SchemeConfig cfg = SchemeConfig::defaultScheme();
    AppState state;
    SchemeView view;
    view.rebuild(cfg, &state);

    for (int kind = 0; kind < 2; ++kind) {
        if (kind)
            view.setViewKind(SchemeView::ViewKind::Connections);
        const char *nm = kind ? "УПРОЩЕННАЯ" : "ПОЛНАЯ";
        QList<QGraphicsRectItem *> crosses;
        QList<QGraphicsPathItem *> fibers;
        for (QGraphicsItem *it : view.scene()->items()) {
            if (auto *r = dynamic_cast<QGraphicsRectItem *>(it))
                if (r->toolTip().contains("кросс"))
                    crosses << r;
            if (auto *p = dynamic_cast<QGraphicsPathItem *>(it)) {
                // линии ВОЛС: толстые (>=2.5), цвет Fiber/Err
                if (p->pen().widthF() >= 2.5 && p->pen().color() == Theme::Fiber)
                    fibers << p;
            }
        }
        printf("%s: кроссов=%d линий ВОЛС=%d\n", nm, crosses.size(), fibers.size());
        int off = 0;
        for (QGraphicsRectItem *c : crosses) {
            const QPointF ctr = c->sceneBoundingRect().center();
            if (!centerOnPath(ctr, fibers)) {
                ++off;
                printf("  КРОСС ВНЕ ЛИНИИ: центр (%.0f, %.0f)\n",
                       ctr.x(), ctr.y());
            }
        }
        printf("%s: кроссов вне линии ВОЛС: %d\n", nm, off);
        // детально: полилинии линий ВОЛС
        for (QGraphicsPathItem *f : fibers) {
            const QPainterPath &path = f->path();
            printf("  ВОЛС: ");
            for (int i = 0; i < path.elementCount(); ++i) {
                const QPainterPath::Element &e = path.elementAt(i);
                printf("(%.0f,%.0f)%s", e.x, e.y,
                       e.type == QPainterPath::MoveToElement ? " M " : " L ");
            }
            printf("\n");
        }
        // детально: мин. дистанция каждого кросса до линий
        for (QGraphicsRectItem *c : crosses) {
            const QPointF ctr = c->sceneBoundingRect().center();
            qreal best = 1e9;
            QPointF near1;
            for (QGraphicsPathItem *f : fibers) {
                const QPainterPath &path = f->path();
                for (int i = 1; i < path.elementCount(); ++i) {
                    const QPainterPath::Element &pe = path.elementAt(i - 1);
                    const QPainterPath::Element &e = path.elementAt(i);
                    if (e.type != QPainterPath::LineToElement) continue;
                    const QPointF prev(pe.x, pe.y), cur(e.x, e.y);
                    const QPointF d = cur - prev;
                    const qreal len2 = QPointF::dotProduct(d, d);
                    qreal t = len2 > 0
                        ? QPointF::dotProduct(ctr - prev, d) / len2 : 0;
                    t = qBound(0.0, t, 1.0);
                    const QPointF proj = prev + t * d;
                    const qreal dist = QLineF(ctr, proj).length();
                    if (dist < best) { best = dist; near1 = proj; }
                }
            }
            printf("  кросс (%.0f, %.0f): дист=%.1f (ближ. точка %.0f,%.0f)\n",
                   ctr.x(), ctr.y(), best, near1.x(), near1.y());
        }
    }
    return 0;
}
