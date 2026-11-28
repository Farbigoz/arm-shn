// Раунд 57 (замер): фактический низ содержимого объектов
// (УТР/мини-УТР, колонки блоков, АРМ) относительно верха ряда —
// для рамок «по содержимому». Полная + упрощенная, rows 0..7.
#include <QApplication>
#include <QGraphicsRectItem>
#include <QGraphicsPathItem>
#include <cstdio>
#include "AppState.h"
#include "SchemeView.h"
#include "Theme.h"
#include "UtrItem.h"
#include "UtrMiniItem.h"

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(false);
    const SchemeConfig cfg0 = SchemeConfig::defaultScheme();
    for (int variant = 0; variant < 16; ++variant) {
        const bool mini = variant >= 8;
        const int rows = variant % 8;
        AppState state;
        SchemeConfig cfg = cfg0;
        cfg.rows = rows;
        state.setScheme(cfg);
        SchemeView v;
        if (mini) v.setViewKind(SchemeView::ViewKind::Connections);
        v.rebuild(cfg, &state);
        // рамки: верх ряда = frame.top+2; содержимое —_items сцены
        struct Cnt { qreal topRow, bot; };
        QList<QPair<qreal, qreal>> frames;   // (topRow, frameBottom)
        QList<QPair<qreal, qreal>> utr;      // (top, bottom)
        QList<QPair<qreal, qreal>> blk;      // блоки схем (rect 100..130 шир.)
        QList<QPair<qreal, qreal>> arm;      // АРМ-ШН
        for (QGraphicsItem *it : v.scene()->items()) {
            if (auto *p = qgraphicsitem_cast<QGraphicsPathItem *>(it)) {
                QPen pen = p->pen();
                if (pen.style() == Qt::DashLine && pen.widthF() < 2.0
                    && p->sceneBoundingRect().width() > 100)
                    frames << qMakePair(p->sceneBoundingRect().top() + 2,
                                        p->sceneBoundingRect().bottom());
            } else if (auto *r = qgraphicsitem_cast<QGraphicsRectItem *>(it)) {
                const QRectF rc = r->sceneBoundingRect();
                if (r->toolTip().startsWith(QStringLiteral("АРМ-ШН")))
                    arm << qMakePair(rc.top(), rc.bottom());
                else if (rc.width() >= 100 && rc.width() <= 130
                         && r->brush().style() != Qt::NoBrush)
                    blk << qMakePair(rc.top(), rc.bottom());
            } else if (auto *u = dynamic_cast<UtrItem *>(it)) {
                Q_UNUSED(u);
                utr << qMakePair(it->scenePos().y(),
                                 it->scenePos().y() + UtrItem::H);
            } else if (dynamic_cast<UtrMiniItem *>(it)) {
                utr << qMakePair(it->scenePos().y(),
                                 it->scenePos().y() + UtrMiniItem::H);
            }
        }
        qreal worst = 0;
        for (const auto &f : frames) {
            const qreal topRow = f.first;
            qreal bot = 0;
            for (const auto &u : utr)
                if (u.first >= topRow - 4 && u.first < topRow + 120)
                    bot = qMax(bot, u.second - topRow);
            for (const auto &b : blk)
                if (b.first >= topRow - 4 && b.first < topRow + 700)
                    bot = qMax(bot, b.second - topRow);
            for (const auto &a : arm)
                if (a.first >= topRow - 4 && a.first < topRow + 700)
                    bot = qMax(bot, a.second - topRow);
            worst = qMax(worst, bot);
        }
        printf("%s rows=%d: рамок %d, макс содержимое от верха ряда = %.0f\n",
               mini ? "упрощенная" : "полная   ", rows, frames.size(), worst);
    }
    return 0;
}
