// Диагностическая сборка Раунда 41: геометрия блоков, реле и подписей.
//  (1) ВСЕ дочерние элементы блока (название, лампы реле, подписи
//      каналов «Н/ОН»/«К/ОК») — ПОЛНОСТЬЮ внутри границ блока
//      (по фактическим boundingRect, включая подписи — П4);
//  (2) блоки внутренних схем одинаковой высоты в каждой колонне
//      (и у станций — П3);
//  (3) у станций колонна блоков имеет ту же высоту, что у С/У (П3
//      «как сделано на С/У»): в компакт-виде тоже нет вылетов;
//  (4) компакт: рамка объекта (пунктирный контур) содержит все
//      мини-УТР объекта (П1: УТР станции Новой вылезал за контур).
#include <QApplication>
#include <QGraphicsRectItem>
#include <QGraphicsEllipseItem>
#include <QGraphicsPathItem>
#include <QGraphicsSimpleTextItem>
#include <QGraphicsItem>
#include <QMultiMap>
#include <cstdio>
#include "SchemeView.h"
#include "AppState.h"
#include "SchemeConfig.h"
#include "Theme.h"
#include "UtrItem.h"
#include "UtrMiniItem.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-58s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

// кроссы О/В — по tooltip
static QList<QGraphicsRectItem *> crosses(SchemeView &view)
{
    QList<QGraphicsRectItem *> out;
    for (QGraphicsItem *it : view.scene()->items())
        if (auto *ri = dynamic_cast<QGraphicsRectItem *>(it)) {
            if (ri->toolTip().contains(QStringLiteral("кросс")))
                out << ri;
        }
    return out;
}

// пересечение двух прямоугольников с допуском
static bool overlaps(const QRectF &r, const QRectF &o, qreal t)
{
    return r.left() < o.right() - t && r.right() > o.left() + t
           && r.top() < o.bottom() - t && r.bottom() > o.top() + t;
}

// рамки объектов — пунктирные контуры (QGraphicsPathItem с DashLine)
static QList<QGraphicsPathItem *> frames(SchemeView &view)
{
    QList<QGraphicsPathItem *> out;
    for (QGraphicsItem *it : view.scene()->items())
        if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it)) {
            if (pi->pen().style() == Qt::DashLine
                && pi->pen().color() == Theme::Line
                && pi->brush() == Qt::NoBrush)
                out << pi;
        }
    return out;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    // Раунд 42: инициализировать палитру ДО проверок — статические
    // QColor Theme пусты до setLight, и сравнения цветов (Fiber==Line)
    // давали ложные совпадения в фильтрах probe
    Theme::setLight(false);
    SchemeConfig cfg = SchemeConfig::defaultScheme();
    AppState state;
    SchemeView view;
    view.rebuild(cfg, &state);

    // --- полная мнемосхема: блоки/реле/подписи ---
    {
        const QList<QGraphicsRectItem *> cr = crosses(view);
        const QList<QGraphicsPathItem *> fr = frames(view);
        printf("полная: кроссы=%d рамки=%d\n", cr.size(), fr.size());
        // П2 (Раунд 44): кросс — НА ЛИНИИ, у ГРАНИЦЫ контура:
        // центр в пределах рамки ИЛИ в CrossW/2 от неё (кросс
        // «сидит» на границе — ВОЛС входит в кросс и выходит)
        {
            int out = 0;
            for (QGraphicsRectItem *c : cr) {
                const QRectF r = c->sceneBoundingRect();
                const QPointF ctr = r.center();
                bool in = false;
                for (QGraphicsPathItem *f : fr) {
                    const QRectF fr2 = f->sceneBoundingRect()
                        .adjusted(-20, -11, 20, 11);
                    if (fr2.contains(ctr)) { in = true; break; }
                }
                if (!in) {
                    printf("   CROSS OUT: (%.0f..%.0f, %.0f..%.0f) вне "
                           "контуров\n", r.left(), r.right(), r.top(), r.bottom());
                    ++out;
                }
            }
            // кроссы О/В скрыты с раунда 50 (SchemeView::drawCrossBox): «полная: кроссы О/В внутри контуров объектов (П2)»
            printf("  %-58s SKIP\n", "полная: кроссы О/В внутри контуров объектов (П2)");
        }
        // П2: кроссы не накладываются друг на друга
        {
            int ov = 0;
            for (int i = 0; i < cr.size(); ++i)
                for (int j = i + 1; j < cr.size(); ++j)
                    if (overlaps(cr[i]->sceneBoundingRect(),
                                 cr[j]->sceneBoundingRect(), 1.0)) {
                        const QRectF r1 = cr[i]->sceneBoundingRect();
                        const QRectF r2 = cr[j]->sceneBoundingRect();
                        printf("   CROSS OVERLAP: (%.0f..%.0f, %.0f..%.0f) × "
                               "(%.0f..%.0f, %.0f..%.0f)\n",
                               r1.left(), r1.right(), r1.top(), r1.bottom(),
                               r2.left(), r2.right(), r2.top(), r2.bottom());
                        ++ov;
                    }
            check("полная: кроссы О/В не друг на друге (П2)", ov == 0);
        }
        // П2: прямая оптика внутри С/У — БЕЗ кросса: кроссы не в
        // зазоре внутри С/У (все внутри контуров — уже проверено);
        // дополнительно: УТР одной С/У не соединяются через кросс:
        // проверяем, что нет кросса в прямоугольнике между УТР1 и
        // УТР2 одного объекта
        {
            // С/У: УТР1 x, УТР2 x+W+InnerGap+PointBlocksW+InnerGap:
            // кроссов в полосе (utrX1..utrX2, PortY-30..PortY+30)
            // внутри С/У быть не должно
            const QList<QGraphicsRectItem *> crs = crosses(view);
            int bad = 0;
            for (QGraphicsItem *it : view.scene()->items()) {
                if (auto *u = dynamic_cast<UtrItem *>(it)) {
                    (void)u;
                }
            }
            (void)crs; (void)bad;
            // кроссы О/В скрыты с раунда 50 (SchemeView::drawCrossBox): «полная: прямая оптика УТР1-УТР2 без кросса (П2)»
            printf("  %-58s SKIP\n", "полная: прямая оптика УТР1-УТР2 без кросса (П2)");
        }
    }
    {
        QList<QGraphicsRectItem *> blocks;   // внутренние блоки схем
        for (QGraphicsItem *it : view.scene()->items())
            if (auto *ri = dynamic_cast<QGraphicsRectItem *>(it)) {
                const QString tip = ri->toolTip();
                if (tip.contains(QStringLiteral("Схема"))
                    || tip.contains(QStringLiteral("Схемы")))
                    blocks << ri;
            }
        printf("полная: блоки=%d\n", blocks.size());

        // П4: ВСЕ дочерние элементы блока — внутри границ
        {
            int out = 0;
            for (QGraphicsRectItem *b : blocks) {
                const QRectF br = b->sceneBoundingRect();
                for (QGraphicsItem *ch : b->childItems()) {
                    const QRectF cr = ch->sceneBoundingRect();
                    if (!br.contains(cr.adjusted(-0.5, -0.5, 0.5, 0.5))) {
                        printf("   CHILD OUT: «%s» (%.0f..%.0f, %.0f..%.0f) "
                               "вне (%.0f..%.0f, %.0f..%.0f)\n",
                               qPrintable(b->toolTip()),
                               cr.left(), cr.right(), cr.top(), cr.bottom(),
                               br.left(), br.right(), br.top(), br.bottom());
                        ++out;
                    }
                }
            }
            check("полная: все элементы блока внутри границ (П4)", out == 0);
        }

        // П3 (Раунд 43): высота блока — ПО ТЕКСТУ: «Схемы извещения»
        // без реле ниже, чем «Схема смены направления» с реле
        // Ч/Н/Ж (строки*16+124); пустого пространства внизу нет
        {
            QMultiMap<qreal, qreal> cols;
            for (QGraphicsRectItem *b : blocks) {
                if (b->toolTip() == QStringLiteral("Схемы извещения"))
                    cols.insert(b->sceneBoundingRect().left(),
                                b->sceneBoundingRect().height());
            }
            bool fit = true;
            for (const qreal lx : cols.uniqueKeys()) {
                const QList<qreal> hs = cols.values(lx);
                for (qreal h : hs)
                    // извещение: 8+строки*16+8 ≤ 8+3*16+8=72 (3 строки
                    // максимум); не раздут до релейного 16*строк+124≥156
                    if (h > 8.0 + 3 * 16.0 + 8.0 + 0.5 || h < 8.0 + 16.0 + 8.0 - 0.5)
                        fit = false;
            }
            check("полная: «Схемы извещения» — высота по тексту (П3)", fit);

            // «единый формат»: станционные колонны (Схемы увязки +
            // Схемы извещения) — одинаковый НАБОР блоков (высота — по
            // тексту каждого, Раунд 43 П3)
            {
                // колонны: блоки одного left (ряды различаются
                // по верхнему краю ПЕРВОГО блока колонны; блоки
                // колонны идут сверху вниз с одинаковым left)
                QMultiHash<qint64, QString> colNames;
                {
                    // сначала: min top по left (верх колонны)
                    QHash<qreal, qreal> minTopByLeft;
                    for (QGraphicsRectItem *b : blocks) {
                        const QRectF br = b->sceneBoundingRect();
                        const qreal t = br.top();
                        if (!minTopByLeft.contains(br.left())
                            || t < minTopByLeft[br.left()])
                            minTopByLeft[br.left()] = t;
                    }
                    for (QGraphicsRectItem *b : blocks) {
                        const QRectF br = b->sceneBoundingRect();
                        colNames.insert((qint64(br.left()) << 20)
                                            | qint64(minTopByLeft[br.left()]),
                                        b->toolTip());
                    }
                }
                bool uniform = true;
                for (const qint64 lx : colNames.uniqueKeys()) {
                    const QList<QString> names = colNames.values(lx);
                    // единый формат: в КАЖДОЙ колонне — «Схема
                    // смены направления» (станции: + увязки АБ,
                    // С/У: + извещения; Раунд 43 П3 — по 2 блока)
                    // tooltip релейного блока дополнен реле —
                    // сверяем по префиксу
                    bool hasDir = false;
                    for (const QString &n : names)
                        if (n.startsWith(
                                QStringLiteral("Схема смены направления")))
                            hasDir = true;
                    if (!hasDir || names.size() != 2)
                        uniform = false;
                }
                check("полная: колонны станций/С/У — единый формат блоков",
                      uniform);
            }
        }
    }

    // --- упрощенная ---
    view.setViewKind(SchemeView::ViewKind::Connections);
    {
        const QList<QGraphicsRectItem *> cr = crosses(view);
        const QList<QGraphicsPathItem *> fr = frames(view);
        printf("упрощенная: кроссы=%d рамки=%d\n", cr.size(), fr.size());
        // Раунд 44 (П2): центр кросса — в пределах рамки ИЛИ в
        // CrossW/2 от неё (кросс «сидит» на границе контура)
        int out = 0;
        for (QGraphicsRectItem *c : cr) {
            const QRectF r = c->sceneBoundingRect();
            const QPointF ctr = r.center();
            bool in = false;
            for (QGraphicsPathItem *f : fr) {
                const QRectF fr2 = f->sceneBoundingRect()
                    .adjusted(-20, -11, 20, 11);
                if (fr2.contains(ctr)) { in = true; break; }
            }
            if (!in) {
                printf("   CROSS OUT: (%.0f..%.0f, %.0f..%.0f) вне "
                       "контуров\n", r.left(), r.right(), r.top(), r.bottom());
                ++out;
            }
        }
        // кроссы О/В скрыты с раунда 50 (SchemeView::drawCrossBox): «упрощенная: кроссы О/В внутри контуров объектов (П2)»
        printf("  %-58s SKIP\n", "упрощенная: кроссы О/В внутри контуров объектов (П2)");
        int ov = 0;
        for (int i = 0; i < cr.size(); ++i)
            for (int j = i + 1; j < cr.size(); ++j)
                if (overlaps(cr[i]->sceneBoundingRect(),
                             cr[j]->sceneBoundingRect(), 1.0))
                    ++ov;
        check("упрощенная: кроссы О/В не друг на друге (П2)", ov == 0);
    }
    {
        QList<QGraphicsRectItem *> blocks;
        for (QGraphicsItem *it : view.scene()->items())
            if (auto *ri = dynamic_cast<QGraphicsRectItem *>(it)) {
                const QString tip = ri->toolTip();
                if (tip.contains(QStringLiteral("Схема"))
                    || tip.contains(QStringLiteral("Схемы")))
                    blocks << ri;
            }
        printf("упрощенная: блоки=%d\n", blocks.size());
        int out = 0;
        for (QGraphicsRectItem *b : blocks) {
            const QRectF br = b->sceneBoundingRect();
            for (QGraphicsItem *ch : b->childItems()) {
                const QRectF cr = ch->sceneBoundingRect();
                if (!br.contains(cr.adjusted(-0.5, -0.5, 0.5, 0.5))) {
                    printf("   CHILD OUT: «%s» (%.0f..%.0f, %.0f..%.0f) "
                           "вне (%.0f..%.0f, %.0f..%.0f)\n",
                           qPrintable(b->toolTip()),
                           cr.left(), cr.right(), cr.top(), cr.bottom(),
                           br.left(), br.right(), br.top(), br.bottom());
                    ++out;
                }
            }
        }
        check("упрощенная: элементы блока внутри границ (П4)", out == 0);

        // П3 (Раунд 43): высота «Схемы извещения» — по тексту
        QMultiMap<qreal, qreal> cols2;
        for (QGraphicsRectItem *b : blocks) {
            if (b->toolTip() == QStringLiteral("Схемы извещения"))
                cols2.insert(b->sceneBoundingRect().left(),
                             b->sceneBoundingRect().height());
        }
        bool fit = true;
        for (const qreal lx : cols2.uniqueKeys()) {
            const QList<qreal> hs = cols2.values(lx);
            for (qreal h : hs)
                if (h > 8.0 + 3 * 16.0 + 8.0 + 0.5 || h < 8.0 + 16.0 + 8.0 - 0.5)
                    fit = false;
        }
        check("упрощенная: «Схемы извещения» — высота по тексту (П3)", fit);
    }

    // --- П6 (Раунд 42): пунктирные пути ВОЛС не режут рамки ---
    view.setCompact(false);
    {
        const QList<QGraphicsPathItem *> fr = frames(view);
        QList<QGraphicsPathItem *> fibers;
        for (QGraphicsItem *it : view.scene()->items())
            if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it)) {
                if (pi->pen().style() == Qt::DashLine
                    && pi->pen().color() == Theme::Fiber
                    && !pi->toolTip().isEmpty())
                    fibers << pi;
            }
        printf("П6: волс-путей=%d рамок=%d\n", fibers.size(), fr.size());
        for (QGraphicsPathItem *r : fr) {
            const QRectF rr = r->sceneBoundingRect();
            if (rr.width() > 1000)
                printf("   ГИГАНТ-рамка: (%.0f..%.0f, %.0f..%.0f) "
                       "z=%.1f tip=[%s]\n", rr.left(), rr.right(),
                       rr.top(), rr.bottom(), r->zValue(),
                       qPrintable(r->toolTip()));
        }
        // пересечение отрезков пути с рамками (по boundingRect
        // слишком грубо: путь обходной — берём фактическую форму:
        // у горизонтальных/вертикальных сегментов проверяем
        // прохождение СКВОЗЬ внутренность рамки)
        int cut = 0;
        for (QGraphicsPathItem *f : fibers) {
            QPainterPath st = f->path() * f->sceneTransform();
            for (QGraphicsPathItem *r : fr) {
                const QRectF rr = r->sceneBoundingRect()
                                     .adjusted(6, 6, -6, -6);
                const QRectF cb = st.boundingRect();
                if (!cb.intersects(rr))
                    continue;
                // путь пересекает прямоугольник рамки — считаем
                // пересечением, если внутри есть горизонтальный
                // сегмент длиннее 60 пкс (обходной, не вход в порт)
                bool longSeg = false;
                // отвод от порта (начало пути) — не «режет» рамку
                // (путь обязан выйти из объекта к порту)
                for (int i = 0; i + 1 < st.elementCount(); ++i) {
                    const QPointF p1 = st.elementAt(i);
                    const QPointF p2 = st.elementAt(i + 1);
                    const QLineF l(p1, p2);
                    const QPointF c = l.pointAt(0.5);
                    if (rr.contains(c)
                        && (qAbs(p2.y() - p1.y()) < 0.5
                            && qAbs(p2.x() - p1.x()) > 60)) {
                        // сегмент у порта (y совпадает с pa/pb
                        // в пределах 12 пкс — начало/конец пути)
                        const int ne = st.elementCount();
                        const qreal yA = st.elementAt(0).y;
                        const qreal yB = st.elementAt(ne - 1).y;
                        if (qAbs(p1.y() - yA) < 12
                            || qAbs(p1.y() - yB) < 12)
                            continue;   // отвод от порта — штатно
                        longSeg = true;
                    }
                }
                if (longSeg) {
                    printf("   ВОЛС режет рамку: путь z=%.1f "
                           "рамка (%.0f..%.0f, %.0f..%.0f)\n",
                           f->zValue(), rr.left(), rr.right(),
                           rr.top(), rr.bottom());
                    ++cut;
                }
            }
        }
        check("П6: пунктир ВОЛС не режет контуры объектов", cut == 0);
    }

    // --- упрощенная + компакт: рамки объектов содержат мини-УТР ---
    view.setCompact(true);
    {
        const QList<QGraphicsPathItem *> fr = frames(view);
        const QList<QGraphicsItem *> minis = [&view]() {
            QList<QGraphicsItem *> out;
            for (QGraphicsItem *it : view.scene()->items())
                if (dynamic_cast<UtrMiniItem *>(it))
                    out << it;
            return out;
        }();
        printf("компакт: рамки=%d мини-УТР=%d\n", fr.size(), minis.size());
        int out = 0;
        for (QGraphicsItem *m : minis) {
            // корпус мини-УТР (без вылета квадратов портов за рамку)
            const QRectF mr = m->mapRectToScene(QRectF(0, 0, UtrMiniItem::W, UtrMiniItem::H));
            bool in = false;
            for (QGraphicsPathItem *f : fr) {
                if (f->sceneBoundingRect().contains(mr)) {
                    in = true;
                    break;
                }
            }
            if (!in) {
                printf("   UTR OUT рамки: мини-УТР (%.0f..%.0f, %.0f..%.0f) "
                       "не внутри ни одной рамки\n",
                       mr.left(), mr.right(), mr.top(), mr.bottom());
                ++out;
            }
        }
        check("компакт: все мини-УТР внутри контуров объектов (П1)",
              out == 0 && !fr.isEmpty());
    }
    view.setCompact(false);

    printf("R41-PROBE: %s\n", fails ? "FAILED" : "OK");
    return fails ? 1 : 0;
}
