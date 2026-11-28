// Раунд 55 (П3/П4): диагностика «до» — упрощенная мнемосхема
// (обычная/компакт, rows 0..7) и полная (rows 0..7): ширина сцены,
// высоты блоков/колонн, пересечения ВОЛС×блоки (правило ≤2),
// положение/размер АРМ. Снимки «до» для сравнения.
#include <QApplication>
#include <QImage>
#include <QPainter>
#include <QGraphicsRectItem>
#include <QGraphicsPathItem>
#include <QGraphicsScene>
#include <cstdio>
#include <cmath>

#include "AppState.h"
#include "SchemeView.h"
#include "Theme.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-58s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

struct Scene {
    QList<QRectF> blocks;
    QList<QPainterPath> fibers;
    QRectF armBox;
    QList<QRectF> frames;
};

// Раскладка полилинии пути на горизонтальные/вертикальные сегменты
static QList<QLineF> segments(const QPainterPath &p)
{
    QList<QLineF> out;
    const int n = p.elementCount();
    for (int i = 1; i < n; ++i) {
        const QPointF a = p.elementAt(i - 1), b = p.elementAt(i);
        if (qAbs(a.x() - b.x()) > 0.5 || qAbs(a.y() - b.y()) > 0.5)
            out.append(QLineF(a, b));
    }
    return out;
}

// Число «входов» линии в прямоугольник (пересечения границы)
static int enters(const QList<QLineF> &segs, const QRectF &rc)
{
    int cnt = 0;
    for (const QLineF &s : segs) {
        // грубая сетка по сегменту: точки через 2 пкс
        const int steps = int(s.length() / 2.0) + 1;
        bool prevIn = false;
        for (int i = 0; i <= steps; ++i) {
            const QPointF pt = s.pointAt(i / qreal(steps));
            const bool in = rc.contains(pt);
            if (in && !prevIn) ++cnt;
            prevIn = in;
        }
    }
    return cnt;
}

static Scene collect(SchemeView &v)
{
    Scene s;
    const auto items = v.scene()->items();
    for (QGraphicsItem *it : items) {
        if (auto *r = qgraphicsitem_cast<QGraphicsRectItem *>(it)) {
            const QRectF br = r->sceneBoundingRect();
            const bool arm = !r->toolTip().isEmpty()
                && r->toolTip().contains(QStringLiteral("АРМ-ШН"));
            if (arm) { s.armBox = br; continue; }
            // блоки схем: Brush=BlockBg (не пустая), рамки — DashLine
            const QPen pen = r->pen();
            if (r->brush().style() != Qt::NoBrush)
                s.blocks << br;
            else if (pen.style() == Qt::DashLine && br.width() > 100)
                s.frames << br;
        } else if (auto *p = qgraphicsitem_cast<QGraphicsPathItem *>(it)) {
            const QPen pen = p->pen();
            if (pen.brush() == QBrush(Theme::Fiber) && pen.widthF() >= 2.5)
                s.fibers << p->path();
        }
    }
    return s;
}

static void render(SchemeView &v, const char *path)
{
    const QRectF sr = v.scene()->sceneRect();
    QImage img(1600, 1000, QImage::Format_ARGB32);
    QPainter ptr(&img);
    ptr.setRenderHint(QPainter::Antialiasing, true);
    ptr.fillRect(0, 0, 1600, 1000, Qt::white);
    v.scene()->render(&ptr, QRectF(0, 0, 1600, 1000), sr.adjusted(-8, -8, 8, 8));
    ptr.end();
    img.save(QString::fromUtf8(path));
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-r55diag"));
    Theme::setLight(false);
    const SchemeConfig cfg0 = SchemeConfig::defaultScheme();
    char nm[160];

    printf("=== УПРОЩЕННАЯ (обычная + компакт), rows 0..7 ===\n");
    for (int variant = 0; variant < 16; ++variant) {
        const bool compact = variant >= 8;
        const int rows = variant % 8;
        AppState state;
        SchemeConfig cfg = cfg0;
        cfg.rows = rows;
        state.setScheme(cfg);
        SchemeView v;
        v.setViewKind(SchemeView::ViewKind::Connections);
        v.setCompact(compact);
        v.rebuild(cfg, &state);
        const Scene s = collect(v);
        const QRectF sr = v.scene()->sceneRect();
        // максимальная высота колонны блоков (только блоки схем:
        // ширина 100..130 — отсечь легенду/точки отвода)
        qreal maxColH = 0, sumBlockH = 0;
        QList<qreal> schemeBlockH;
        for (const QRectF &b : s.blocks) {
            maxColH = qMax(maxColH, b.bottom());
            sumBlockH += b.height();
            if (b.width() >= 100 && b.width() <= 130)
                schemeBlockH << b.height();
        }
        std::sort(schemeBlockH.begin(), schemeBlockH.end());
        const qreal minH = schemeBlockH.isEmpty() ? 0.0
                                                  : schemeBlockH.first();
        const qreal maxH = schemeBlockH.isEmpty() ? 0.0
                                                  : schemeBlockH.last();
        printf("compact=%d rows=%d: сцена %.0fx%.0f блоков=%d "
               "высотаБлока(схемы)=%.0f..%.0f АРМ=%.0fx%.0f\n",
               int(compact), rows, sr.width(), sr.height(),
               s.blocks.size(), minH, maxH,
               s.armBox.width(), s.armBox.height());
        // правило ≤2 пересечений
        int over = 0, maxEnters = 0;
        for (const QPainterPath &f : s.fibers) {
            const QList<QLineF> segs = segments(f);
            for (const QRectF &b : s.blocks) {
                const int e = enters(segs, b);
                maxEnters = qMax(maxEnters, e);
                if (e > 2) ++over;
            }
        }
        snprintf(nm, sizeof(nm),
                 "compact=%d rows=%d — ВОЛС×блоки ≤2 пересечений "
                 "(max=%d)", int(compact), rows, maxEnters);
        check(nm, over == 0);
    }

    printf("=== ПОЛНАЯ, rows 0..7 ===\n");
    for (int rows = 0; rows <= 7; ++rows) {
        AppState state;
        SchemeConfig cfg = cfg0;
        cfg.rows = rows;
        state.setScheme(cfg);
        SchemeView v;
        v.setViewKind(SchemeView::ViewKind::Mnemo);
        v.rebuild(cfg, &state);
        const Scene s = collect(v);
        const QRectF sr = v.scene()->sceneRect();
        int over = 0, maxEnters = 0;
        for (const QPainterPath &f : s.fibers) {
            const QList<QLineF> segs = segments(f);
            for (const QRectF &b : s.blocks) {
                const int e = enters(segs, b);
                maxEnters = qMax(maxEnters, e);
                if (e > 2) ++over;
            }
        }
        printf("rows=%d: сцена %.0fx%.0f блоков=%d АРМ=%.0fx%.0f "
               "maxEnters=%d\n", rows, sr.width(), sr.height(),
               s.blocks.size(), s.armBox.width(), s.armBox.height(),
               maxEnters);
        snprintf(nm, sizeof(nm), "полная rows=%d — ВОЛС×блоки ≤2", rows);
        check(nm, over == 0);
    }

    // Снимки «до»
    {
        AppState state;
        state.setScheme(cfg0);
        SchemeView v;
        v.setViewKind(SchemeView::ViewKind::Connections);
        v.rebuild(cfg0, &state);
        render(v, "/home/z/my-project/download/r55_before_simple.png");
        v.setCompact(true);
        v.rebuild(cfg0, &state);
        render(v, "/home/z/my-project/download/r55_before_compact.png");
        SchemeView v2;
        v2.setViewKind(SchemeView::ViewKind::Mnemo);
        v2.rebuild(cfg0, &state);
        render(v2, "/home/z/my-project/download/r55_before_full.png");
    }
    printf("снимки «до» сохранены\n");

    if (fails == 0) printf("R55-DIAG: OK\n");
    else printf("R55-DIAG: %d FAIL\n", fails);
    return fails == 0 ? 0 : 1;
}
