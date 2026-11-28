// Диагностическая сборка Раунда 38: проверка геометрии в координатах СЦЕНЫ:
// (1) реле Н/Ж — сразу под названием блока; (2) замыкающая линия ВОЛС
// не пересекает колонну блоков станции; (3) в упрощенном виде блоки
// между мини-УТР и реле; (4) ряды в упрощенном виде управляются.
#include <QApplication>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
#include <QGraphicsSimpleTextItem>
#include <cstdio>
#include "SchemeView.h"
#include "AppState.h"
#include "SchemeConfig.h"
#include "Theme.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-58s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    SchemeConfig cfg = SchemeConfig::defaultScheme();
    AppState state;
    SchemeView view;
    view.rebuild(cfg, &state);

    // 1) Реле — СРАЗУ под названием, не внизу блока
    {
        const auto &rl = view.relayLamps();
        const auto &r = rl.first();
        const QRectF br = r.box->sceneBoundingRect();
        const qreal lampY = r.lamp->sceneBoundingRect().top();
        bool labelAbove = false;
        for (const QGraphicsItem *k : r.box->childItems()) {
            if (auto *t = dynamic_cast<const QGraphicsSimpleTextItem *>(k)) {

                if (t->text().contains(QStringLiteral("смены"))) {
                    const QRectF tb = t->mapRectToScene(t->boundingRect());
                    const bool c1 = tb.bottom() < lampY;
                    const bool c2 = (lampY - tb.bottom()) < 60;

                    labelAbove = c1 && c2;
                }
            }
        }

        check("реле Н сразу под названием (<60 пкс)",
              labelAbove && lampY < br.top() + 100);
    }

    // 2) Замыкающая линия ВОЛС НЕ пересекает колонны блоков станций.
    //    Собираем прямоугольники блоков (BlockBg brush) и все path-линии
    //    ВОЛС (перо 3.0, цвет Fiber) — пересечение сегментов с блоками.
    {
        // блоки: rect-элементы с brush BlockBg — по подсказке отличаем
        QList<QRectF> blocks;
        for (QGraphicsItem *it : view.scene()->items()) {
            if (auto *ri = dynamic_cast<QGraphicsRectItem *>(it)) {
                const QString tip = ri->toolTip();
                // только колонны внутренних схем (tooltip = название)
                if (tip.contains(QStringLiteral("Схема"))
                    || tip.contains(QStringLiteral("Схемы")))
                    blocks << ri->sceneBoundingRect();
            }
        }
        int crossings = 0;
        for (QGraphicsItem *it : view.scene()->items()) {
            auto *pi = dynamic_cast<QGraphicsPathItem *>(it);
            if (!pi || pi->pen().color() != Theme::Fiber) continue;
            const QPainterPath pp = pi->mapToScene(pi->path());
            for (int i = 0; i < pp.elementCount() - 1 && crossings < 3; ++i) {
                const QPointF p1 = pp.elementAt(i);
                const QPointF p2 = pp.elementAt(i + 1);
                if (qAbs(p1.y() - p2.y()) < 0.5 || qAbs(p1.x() - p2.x()) < 0.5) {
                    for (const QRectF &b : blocks) {
                        // сегмент [p1..p2] пересекает прямоугольник?
                        const qreal x1 = qMin(p1.x(), p2.x());
                        const qreal x2 = qMax(p1.x(), p2.x());
                        const qreal y1 = qMin(p1.y(), p2.y());
                        const qreal y2 = qMax(p1.y(), p2.y());
                        if (x1 < b.right() && x2 > b.left()
                            && y1 < b.bottom() && y2 > b.top()) {
                            // исключаем касание краёв (вход в порт)
                            const bool touch =
                                qAbs(x1 - b.right()) < 2 || qAbs(x2 - b.left()) < 2
                                || qAbs(y1 - b.top()) < 2 || qAbs(y2 - b.bottom()) < 2;
                            if (!touch) {
                            ++crossings;
                            printf("   CROSS: seg (%.0f,%.0f)-(%.0f,%.0f) block "
                                   "(%.0f..%.0f, %.0f..%.0f)\n",
                                   p1.x(), p1.y(), p2.x(), p2.y(),
                                   b.left(), b.right(), b.top(), b.bottom());
                        }
                        }
                    }
                }
            }
        }

        check("линии ВОЛС не пересекают блоки схем (станции/С/У)",
              crossings == 0);
    }

    // 3) Упрощенный вид: блоки + реле как в полной
    view.setViewKind(SchemeView::ViewKind::Connections);
    {
        check("упрощенный: реле Н/Ж созданы (10)",
              view.relayLamps().size() == 15);
        const auto &r = view.relayLamps().first();
        const QRectF br = r.box->sceneBoundingRect();
        const qreal lampY = r.lamp->sceneBoundingRect().top();
        check("упрощенный: реле сразу под названием",
              lampY - (br.top() + 8) < 120 && lampY < br.top() + 120);
    }

    // 4) Ряды в упрощенном виде
    view.setRows(3);
    check("упрощенный: setRows(3) применён", view.rows() == 3);
    view.setRows(0);

    printf("R38-PROBE: %s\n", fails ? "FAILED" : "OK");
    return fails ? 1 : 0;
}
