// Раунд 56: замечания оператора — закрепление тестом.
// П1 «Мнемосхема упрощенная. АРМ сделай такой же высоты как и на
//     Мнемосхема полная»: высота блока АРМ — ЕДИНАЯ 66 пкс в обоих
//     видах (ширина: упрощенная 100 = мини-УТР, полная 200 = УТР).
// П2 «Подключение АРМ должно быть видно, ВОЛС от него до места
//     подключения, не скрывай подключения за УТР»: точка отвода —
//     НА ЛИНИИ ВОЛС ВНЕ прямоугольника УТР; путь отвода не
//     пересекает модуль УТР (идёт по зоне под УТР).
// П3 «Линии ВОЛС могут пересекать Блок станции (пунктирное
//     обозначение) или Блок С/У только в двух местах. Опять
//     происходит наложение внешних линий ВОЛС на блоки»: каждая
//     внешняя линия ВОЛС входит в каждую пунктирную рамку ≤2 раз
//     (24 комбинации: полная + упрощенная обычная/компакт × rows).
#include <QApplication>
#include <QImage>
#include <QPainter>
#include <QGraphicsRectItem>
#include <QGraphicsPathItem>
#include <QGraphicsSimpleTextItem>
#include <QGraphicsScene>
#include <cstdio>
#include <cmath>

#include "AppState.h"
#include "SchemeView.h"
#include "Theme.h"
#include "UtrItem.h"
#include "UtrMiniItem.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-64s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

struct Scene {
    QList<QRectF> frames;                        // пунктирные рамки
    QList<QPair<QPainterPath, QString>> fibers;  // линии ВОЛС
    QList<QPainterPath> taps;                    // отводы АРМ
    QRectF armBox;
    QList<QRectF> utrRects;                      // модули УТР
};

static Scene collect(SchemeView &v)
{
    Scene s;
    const auto items = v.scene()->items();
    for (QGraphicsItem *it : items) {
        if (auto *p = qgraphicsitem_cast<QGraphicsPathItem *>(it)) {
            const QPen pen = p->pen();
            const QPainterPath pp = p->mapToScene(p->path());
            if (pen.brush() == QBrush(Theme::Fiber) && pen.widthF() >= 2.5)
                s.fibers << qMakePair(pp, p->toolTip());
            else if (pen.brush() == QBrush(Theme::ArmWire))
                s.taps << pp;
            else if (pen.style() == Qt::DashLine && pen.widthF() < 2.0
                     && pp.boundingRect().width() > 100)
                s.frames << pp.boundingRect();
        } else if (auto *r = qgraphicsitem_cast<QGraphicsRectItem *>(it)) {
            if (r->toolTip().startsWith(QStringLiteral("АРМ-ШН")))
                s.armBox = r->sceneBoundingRect();
        } else if (dynamic_cast<UtrItem *>(it)) {
            s.utrRects << QRectF(it->scenePos(),
                                 QSizeF(UtrItem::W, UtrItem::H));
        } else if (dynamic_cast<UtrMiniItem *>(it)) {
            s.utrRects << QRectF(it->scenePos(),
                                 QSizeF(UtrMiniItem::W, UtrMiniItem::H));
        }
    }
    return s;
}

static int enters(const QPainterPath &pp, const QRectF &rc)
{
    int cnt = 0;
    const int n = pp.elementCount();
    for (int i = 1; i < n; ++i) {
        const QPointF a = pp.elementAt(i - 1), b = pp.elementAt(i);
        const int steps = int(QLineF(a, b).length() / 2.0) + 1;
        bool prevIn = false;
        for (int k = 0; k <= steps; ++k) {
            const QPointF pt = QLineF(a, b).pointAt(k / qreal(steps));
            const bool in = rc.contains(pt);
            if (in && !prevIn) ++cnt;
            prevIn = in;
        }
    }
    return cnt;
}

static void render(SchemeView &v, const char *path, int w, int h)
{
    const QRectF sr = v.scene()->sceneRect();
    QImage img(w, h, QImage::Format_ARGB32);
    QPainter ptr(&img);
    ptr.setRenderHint(QPainter::Antialiasing, true);
    ptr.fillRect(0, 0, w, h, Qt::white);
    v.scene()->render(&ptr, QRectF(0, 0, w, h), sr.adjusted(-8, -8, 8, 8));
    ptr.end();
    img.save(QString::fromUtf8(path));
    printf("снимок: %s\n", path);
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-r56"));
    Theme::setLight(false);
    const SchemeConfig cfg0 = SchemeConfig::defaultScheme();
    char nm[170];

    for (int variant = 0; variant < 24; ++variant) {
        const bool mini = variant >= 8;
        const bool compact = variant >= 16;
        const int rows = variant % 8;
        if (rows == 1) continue;   // одна строка — rebuildLinear (linear_layout_test)
        AppState state;
        SchemeConfig cfg = cfg0;
        cfg.rows = rows;
        state.setScheme(cfg);
        SchemeView v;
        if (mini) {
            v.setCompact(compact);
            v.setViewKind(SchemeView::ViewKind::Connections);
        }
        v.rebuild(cfg, &state);
        const Scene s = collect(v);
        const char *kind = mini
            ? (compact ? "компакт" : "упрощенная") : "полная";

        // ===== П1: АРМ той же высоты, что в полной (66) =========
        snprintf(nm, sizeof(nm),
                 "П1: %s rows=%d — АРМ нарисован", kind, rows);
        check(nm, !s.armBox.isNull());
        const qreal wantW = mini ? UtrMiniItem::W : UtrItem::W;
        snprintf(nm, sizeof(nm),
                 "П1: %s rows=%d — АРМ высота 66 КАК В ПОЛНОЙ "
                 "(ширина %.0f)", kind, rows, wantW);
        check(nm, qAbs(s.armBox.height() - 66.0) < 2.0
                      && qAbs(s.armBox.width() - wantW) < 2.0);

        // ===== П2: отвод виден, не сквозь УТР ====================
        snprintf(nm, sizeof(nm),
                 "П2: %s rows=%d — отвод АРМ нарисован", kind, rows);
        check(nm, !s.taps.isEmpty());
        int tapThru = 0;
        for (const QPainterPath &t : s.taps)
            for (const QRectF &u : s.utrRects)
                if (enters(t, u.adjusted(-2, -2, 2, 2)) > 0)
                    ++tapThru;
        snprintf(nm, sizeof(nm),
                 "П2: %s rows=%d — отвод НЕ скрыт за УТР", kind, rows);
        check(nm, tapThru == 0);

        // ===== П3: внешние ВОЛС × пунктирные рамки ≤2 ============
        int worst = 0;
        QString where;
        for (const auto &f : s.fibers)
            for (const QRectF &fr : s.frames) {
                const int e = enters(f.first, fr);
                if (e > worst) {
                    worst = e;
                    where = QStringLiteral("%1 × рамка (%2,%3)")
                                .arg(f.second.left(40))
                                .arg(int(fr.left())).arg(int(fr.top()));
                }
            }
        snprintf(nm, sizeof(nm),
                 "П3: %s rows=%d — ВОЛС × Блок станции/С/У ≤2 "
                 "(макс %d)", kind, rows, worst);
        check(nm, worst <= 2);
        if (worst > 2)
            printf("     где: %s\n", qPrintable(where));

        // Инвариант Раунда 55 (П4): ВОЛС × блоки схем ≤2
        int blockWorst = 0;
        for (const auto &f : s.fibers)
            for (QGraphicsItem *it : v.scene()->items())
                if (auto *r = qgraphicsitem_cast<QGraphicsRectItem *>(it)) {
                    if (r->brush().style() == Qt::NoBrush) continue;
                    const QRectF br = r->sceneBoundingRect();
                    if (br.width() < 100 || br.width() > 130) continue;
                    blockWorst = qMax(blockWorst,
                                      enters(f.first, br));
                }
        snprintf(nm, sizeof(nm),
                 "И55: %s rows=%d — ВОЛС × блоки схем ≤2 (макс %d)",
                 kind, rows, blockWorst);
        check(nm, blockWorst <= 2);
    }

    // Снимки: упрощенная обычная/компакт + полная
    {
        AppState state;
        state.setScheme(cfg0);
        SchemeView v;
        v.setViewKind(SchemeView::ViewKind::Connections);
        v.rebuild(cfg0, &state);
        render(v, "/home/z/my-project/download/r56_simple.png",
               1600, 1100);
        v.setCompact(true);
        v.rebuild(cfg0, &state);
        render(v, "/home/z/my-project/download/r56_compact.png",
               1600, 900);
        SchemeView v2;
        v2.setViewKind(SchemeView::ViewKind::Mnemo);
        v2.rebuild(cfg0, &state);
        render(v2, "/home/z/my-project/download/r56_full.png",
               1600, 1400);
    }

    if (fails == 0) {
        printf("R56-PROBE: OK\n");
        return 0;
    }
    printf("R56-PROBE: FAILED (%d)\n", fails);
    return 1;
}
