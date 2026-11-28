// Раунд 53 — два замечания оператора:
// П1 «АРМ подключи к оптике в пределах станции. В Мнемосхема
//    полная отображение АРМ сделай такое же» — в полной
//    мнемосхеме мини-блок АРМ 56×24 внутри рамки станции (под её
//    УТР), отвод — точка на линии порта 2 + Г-образная линия к
//    блоку, каскад (ответвитель → медиаконвертер) — в подсказке;
// П2 «пунктирная ВОЛС … проходит через блоки С/У … и станции
//    (наложение) на последнем ряду» — легенда полной схемы
//    (прежде «правее последнего ряда» на высоте ряда) при
//    коротком последнем ряду стояла на замыкающей линии; теперь
//    легенда — ПОД замыкающей, ниже нижней дорожки.
// Проверяется: полная (rows 0..7) + упрощенная (rows 0..7 ×
// обычный/компакт) — 24 комбинации пересечений ВОЛС×{блоки,
// легенда} + мини-АРМ.
#include <QApplication>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
#include <QImage>
#include <QPainter>
#include <QPen>
#include <cstdio>

#include "AppState.h"
#include "SchemeConfig.h"
#include "SchemeView.h"
#include "Theme.h"
#include "UtrItem.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-70s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

struct Scene {
    QList<QRectF> blocks;      // блоки схем + легенда
    QList<QGraphicsPathItem *> fibers;
    QList<QRectF> frames;
    QRectF armBox;
    QString armTip;
    QList<QGraphicsPathItem *> armWires;
};

static Scene collect(SchemeView &v)
{
    Scene s;
    for (QGraphicsItem *it : v.scene()->items()) {
        if (auto *ri = dynamic_cast<QGraphicsRectItem *>(it)) {
            const QString tip = ri->toolTip();
            if (tip.isEmpty()) continue;
            if (tip.startsWith(QStringLiteral("АРМ-ШН"))) {
                s.armBox = ri->sceneBoundingRect();
                s.armTip = tip;
                continue;
            }
            if (tip == QStringLiteral("О/В")) continue;
            if (tip.contains(QStringLiteral("ответвител"))) continue;
            s.blocks << ri->sceneBoundingRect();
        } else if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it)) {
            const QPen p = pi->pen();
            if (p.style() == Qt::DashLine && p.widthF() < 2.0)
                s.frames << pi->sceneBoundingRect();
            else if (pi->toolTip().startsWith(QStringLiteral("ВОЛС:"))
                     || pi->toolTip().startsWith(
                         QStringLiteral("Отдельная линия")))
                s.fibers << pi;
            else if (pi->toolTip().contains(QStringLiteral("ответвител")))
                s.armWires << pi;
        }
    }
    return s;
}

static int hits(const QList<QGraphicsPathItem *> &fibers,
                const QList<QRectF> &rects)
{
    int n = 0;
    for (QGraphicsPathItem *pi : fibers) {
        const QPainterPath pp = pi->mapToScene(pi->path());
        for (const QRectF &r : rects)
            for (int i = 0; i + 1 < pp.elementCount(); ++i) {
                const QPointF e1(pp.elementAt(i).x, pp.elementAt(i).y);
                const QPointF e2(pp.elementAt(i + 1).x,
                                 pp.elementAt(i + 1).y);
                const qreal x1 = qMin(e1.x(), e2.x());
                const qreal x2 = qMax(e1.x(), e2.x());
                const qreal y1 = qMin(e1.y(), e2.y());
                const qreal y2 = qMax(e1.y(), e2.y());
                if (x1 < r.right() - 3 && x2 > r.left() + 3
                    && y1 < r.bottom() - 3 && y2 > r.top() + 3)
                    ++n;
            }
    }
    return n;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-r53"));
    Theme::setLight(false);
    const SchemeConfig cfg0 = SchemeConfig::defaultScheme();
    char nm[128];

    // --- П1: полная мнемосхема, rows 0..7 ------------------------------
    for (int rows = 0; rows <= 7; ++rows) {
        if (rows == 1) continue;   // одна строка — rebuildLinear (linear_layout_test)
        AppState state;
        SchemeConfig cfg = cfg0;
        cfg.rows = rows;
        state.setScheme(cfg);
        SchemeView v;
        v.setViewKind(SchemeView::ViewKind::Mnemo);
        v.rebuild(cfg, &state);
        const Scene s = collect(v);

        snprintf(nm, sizeof(nm),
                 "П1: полная rows=%d — мини-АРМ нарисован", rows);
        check(nm, !s.armBox.isNull());

        // мини-АРМ ВНУТРИ пунктирной рамки станции
        bool inside = false;
        for (const QRectF &f : s.frames)
            if (f.contains(s.armBox))
                inside = true;
        snprintf(nm, sizeof(nm),
                 "П1: полная rows=%d — АРМ в пределах станции", rows);
        check(nm, inside);

        // Раунд 55 (П1): блок АРМ — шириной с УТР (200), высота 66
        snprintf(nm, sizeof(nm),
                 "П1: полная rows=%d — АРМ крупный 200×66", rows);
        check(nm, qAbs(s.armBox.width() - 200.0) < 2.0
                      && qAbs(s.armBox.height() - 66.0) < 2.0);

        // каскад в подсказке
        const QString low = s.armTip.toLower();
        snprintf(nm, sizeof(nm),
                 "П1: полная rows=%d — каскад в подсказке АРМ", rows);
        check(nm, low.contains(QStringLiteral("ответвител"))
                      && low.contains(QStringLiteral("медиаконвертер")));

        // отвод от оптики: провод от линии к блоку
        snprintf(nm, sizeof(nm),
                 "П1: полная rows=%d — отвод от оптики к АРМ", rows);
        check(nm, s.armWires.size() >= 1);

        // АРМ не накладывается на блоки схем
        int over = 0;
        for (const QRectF &b : s.blocks)
            if (s.armBox.left() < b.right() - 3
                && s.armBox.right() > b.left() + 3
                && s.armBox.top() < b.bottom() - 3
                && s.armBox.bottom() > b.top() + 3)
                ++over;
        snprintf(nm, sizeof(nm),
                 "П1: полная rows=%d — АРМ без наложений на блоки",
                 rows);
        check(nm, over == 0);

        // П2: ВОЛС не пересекает блоки схем И легенду
        snprintf(nm, sizeof(nm),
                 "П2: полная rows=%d — ВОЛС не режет блоки/легенду",
                 rows);
        check(nm, hits(s.fibers, s.blocks) == 0);
    }

    // --- П2: упрощенная мнемосхема, rows 0..7 × обычный/компакт -------
    for (int variant = 0; variant < 16; ++variant) {
        const bool compact = variant >= 8;
        const int rows = variant % 8;
        if (rows == 1) continue;   // одна строка — rebuildLinear (linear_layout_test)
        AppState state;
        SchemeConfig cfg = cfg0;
        cfg.rows = rows;
        state.setScheme(cfg);
        SchemeView v;
        v.setCompact(compact);
        v.setViewKind(SchemeView::ViewKind::Connections);
        v.rebuild(cfg, &state);
        const Scene s = collect(v);
        snprintf(nm, sizeof(nm),
                 "П2: упрощенная %s rows=%d — ВОЛС не режет "
                 "блоки/легенду",
                 compact ? "компакт" : "обычный", rows);
        check(nm, hits(s.fibers, s.blocks) == 0);
    }

    // Снимки для оператора: полная (АРМ в станции) rows=0 и rows=4
    // (короткий последний ряд — прежде легенда под замыкающей)
    {
        const int rowsList[] = { 0, 4 };
        const char *names[] = { "r53_full_arm.png",
                                "r53_full_rows4.png" };
        for (int i = 0; i < 2; ++i) {
            AppState state;
            SchemeConfig cfg = cfg0;
            cfg.rows = rowsList[i];
            state.setScheme(cfg);
            SchemeView v;
            v.setViewKind(SchemeView::ViewKind::Mnemo);
            v.rebuild(cfg, &state);
            const QRectF sr = v.scene()->sceneRect();
            QImage img(1600, 1000, QImage::Format_ARGB32);
            QPainter ptr(&img);
            ptr.setRenderHint(QPainter::Antialiasing, true);
            ptr.fillRect(0, 0, 1600, 1000, Qt::white);
            v.scene()->render(&ptr, QRectF(0, 0, 1600, 1000),
                              sr.adjusted(-8, -8, 8, 8));
            ptr.end();
            char path[160];
            snprintf(path, sizeof(path),
                     "/home/z/my-project/download/%s", names[i]);
            img.save(QString::fromUtf8(path));
            printf("снимок: %s\n", path);
        }
    }

    if (fails == 0) {
        printf("R53-PROBE: OK\n");
        return 0;
    }
    printf("R53-PROBE: FAILED (%d)\n", fails);
    return 1;
}
