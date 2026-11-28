// Раунд 56 (диагностика «до»): пересечения ЛИНИЙ ВОЛС (внешние:
// кольцо/прямые/замыкающая/переходы + отвод АРМ) с ПУНКТИРНЫМИ
// рамками станций и С/У (Блок станции / Блок С/У по терминологии
// оператора). Правило: ≤2 пересечения (входа) на пару линия×рамка.
// 24 комбинации: полная rows 0..7 + упрощенная обычная/компакт
// rows 0..7. Также: проходит ли отвод АРМ за УТР (по границам
// мини-УТР/УТР в сцене).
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
#include "UtrItem.h"
#include "UtrMiniItem.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-64s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

struct Scene {
    QList<QRectF> frames;                 // пунктирные рамки объектов
    QList<QPair<QPainterPath, QString>> fibers;  // линии ВОЛС + подсказка
    QList<QPair<QPainterPath, QString>> taps;    // отводы АРМ (ArmWire)
    QRectF armBox;
    QList<QRectF> utrRects;               // модули УТР/мини-УТР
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
                s.taps << qMakePair(pp, p->toolTip());
            else if (pen.style() == Qt::DashLine && pen.widthF() < 2.0
                     && pp.boundingRect().width() > 100)
                s.frames << pp.boundingRect();
        } else if (auto *r = qgraphicsitem_cast<QGraphicsRectItem *>(it)) {
            if (r->toolTip().startsWith(QStringLiteral("АРМ-ШН")))
                s.armBox = r->sceneBoundingRect();
        } else if (dynamic_cast<UtrItem *>(it) || dynamic_cast<UtrMiniItem *>(it)) {
            s.utrRects << QRectF(it->scenePos(),
                                 dynamic_cast<UtrItem *>(it)
                                     ? QSizeF(UtrItem::W, UtrItem::H)
                                     : QSizeF(UtrMiniItem::W, UtrMiniItem::H));
        }
    }
    return s;
}

// Число «входов» пути в прямоугольник (пересечения границы изнутри)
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

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-r56diag"));
    Theme::setLight(false);
    const SchemeConfig cfg0 = SchemeConfig::defaultScheme();
    char nm[180];
    int totalBad = 0;

    for (int variant = 0; variant < 24; ++variant) {
        const bool mini = variant >= 8;
        const bool compact = variant >= 16;
        const int rows = variant % 8;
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

        // ВОЛС (внешние линии) × рамки объектов
        int bad = 0;
        for (const auto &f : s.fibers)
            for (const QRectF &fr : s.frames) {
                const int e = enters(f.first, fr);
                if (e > 2) {
                    ++bad;
                    printf("   [%s rows=%d] ВОЛС «%s» × рамка "
                           "(%g..%g, %g..%g) = %d входов\n",
                           kind, rows,
                           qPrintable(f.second.left(46)),
                           fr.left(), fr.right(), fr.top(), fr.bottom(),
                           e);
                }
            }
        snprintf(nm, sizeof(nm),
                 "%s rows=%d — внешние ВОЛС × рамки ≤2", kind, rows);
        check(nm, bad == 0);
        totalBad += bad;

        // Отвод АРМ (ArmWire): не проходит сквозь модуль УТР
        if (!s.armBox.isNull()) {
            int tapThru = 0;
            for (const auto &t : s.taps)
                for (const QRectF &u : s.utrRects)
                    if (enters(t.first, u.adjusted(-2, -2, 2, 2)) > 0)
                        ++tapThru;
            snprintf(nm, sizeof(nm),
                     "%s rows=%d — отвод АРМ не сквозь УТР", kind, rows);
            check(nm, tapThru == 0);
            if (tapThru > 0)
                printf("   [%s rows=%d] отвод проходит через УТР: "
                       "%d случ.\n", kind, rows, tapThru);
        }
    }
    printf("ИТОГО превышений ВОЛС×рамки: %d\n", totalBad);
    if (fails == 0) printf("R56-DIAG: OK\n");
    else printf("R56-DIAG: %d FAIL\n", fails);
    return fails == 0 ? 0 : 1;
}
