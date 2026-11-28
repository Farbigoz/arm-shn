// v1.2: мнемосхема «в одну линию» (rows = 1, SchemeView::rebuildLinear) —
// полная и упрощённая:
//   * все УТР — на одной высоте (одна линия);
//   * «Схема смены направления» каждой С/У — ПОД её УТР, с тремя лампами
//     (Ж, Ч, Н);
//   * кольцо ВОЛС: линии между соседними УТР + пунктирная линия
//     станция — станция;
//   * блок АРМ — под станцией с АРМ (первой или последней);
//   * легенда на схеме не рисуется (отдельное окно).
#include <QApplication>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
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
    printf("  %-70s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

static void runCase(const char *tag, bool mini, bool armLast)
{
    SchemeConfig cfg = SchemeConfig::defaultScheme();
    cfg.rows = 1;
    int armIdx = -1;
    for (int i = 0; i < cfg.objects.size(); ++i)
        cfg.objects[i].arm = false;
    for (int i = 0; i < cfg.objects.size(); ++i)
        if (cfg.objects[i].type == SchemeObject::Station) {
            armIdx = i;
            if (!armLast)
                break;
        }
    cfg.objects[armIdx].arm = true;

    AppState state;
    state.setScheme(cfg);
    SchemeView v;
    v.setViewKind(mini ? SchemeView::ViewKind::Connections
                       : SchemeView::ViewKind::Mnemo);
    v.rebuild(cfg, &state);
    char nm[200];

    // УТР в одну линию
    QList<QRectF> utrRects;
    if (mini)
        for (UtrMiniItem *it : v.miniItems())
            utrRects << it->mapRectToScene(QRectF(0, 0, UtrMiniItem::W, UtrMiniItem::H));
    else
        for (UtrItem *it : v.items())
            utrRects << it->mapRectToScene(QRectF(0, 0, UtrItem::W, UtrItem::H));
    int nUtr = 0;
    for (const SchemeObject &o : cfg.objects)
        nUtr += o.utrs.size();
    snprintf(nm, sizeof(nm), "%s: все %d УТР на схеме", tag, nUtr);
    check(nm, utrRects.size() == nUtr);
    bool oneLine = !utrRects.isEmpty();
    qreal utrBottom = 0;
    for (const QRectF &r : utrRects) {
        oneLine = oneLine && qAbs(r.top() - utrRects.first().top()) < 0.5;
        utrBottom = qMax(utrBottom, r.bottom());
    }
    snprintf(nm, sizeof(nm), "%s: УТР в одну линию (одна высота)", tag);
    check(nm, oneLine);

    // «Схема смены направления» под УТР, лампы
    int nSu = 0;
    for (const SchemeObject &o : cfg.objects)
        if (o.type == SchemeObject::SignalPoint
            && o.innerBlocks.contains(QStringLiteral("Схема смены направления")))
            ++nSu;
    int dirBlocks = 0;
    bool belowUtr = true;
    QRectF armBox;
    int linkLines = 0;
    QGraphicsPathItem *closing = nullptr;
    for (QGraphicsItem *it : v.scene()->items()) {
        if (auto *ri = dynamic_cast<QGraphicsRectItem *>(it)) {
            if (ri->toolTip().startsWith(QStringLiteral("Схема смены направления"))) {
                ++dirBlocks;
                belowUtr = belowUtr
                           && ri->sceneBoundingRect().top() >= utrBottom - 0.5;
            }
            if (ri->toolTip().startsWith(QStringLiteral("АРМ-ШН")))
                armBox = ri->sceneBoundingRect();
        }
        if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it)) {
            if (pi->toolTip().startsWith(QStringLiteral("ВОЛС:")))
                ++linkLines;
            if (pi->toolTip().startsWith(QStringLiteral("Линия ВОЛС станция — станция")))
                closing = pi;
        }
    }
    snprintf(nm, sizeof(nm), "%s: «Схема смены направления» у каждой С/У и станций (≥ %d)",
             tag, nSu);
    check(nm, dirBlocks >= nSu && nSu > 0);
    snprintf(nm, sizeof(nm), "%s: блоки схем — ПОД УТР", tag);
    check(nm, belowUtr);
    snprintf(nm, sizeof(nm), "%s: лампы Ж/Ч/Н — по 3 на С/У (%d)", tag,
             int(v.relayLamps().size()));
    check(nm, v.relayLamps().size() == nSu * 3);

    snprintf(nm, sizeof(nm), "%s: линии ВОЛС между соседями — %d (ждём %d)",
             tag, linkLines, nUtr - 1);
    check(nm, linkLines == nUtr - 1);
    snprintf(nm, sizeof(nm), "%s: линия станция — станция пунктиром", tag);
    check(nm, closing && closing->pen().style() == Qt::DashLine);

    // АРМ под станцией с АРМ
    QRectF armUtr;
    {
        const int m = cfg.objects[armIdx].utrs.first().module;
        if (mini && v.miniItems().value(m))
            armUtr = v.miniItems().value(m)->mapRectToScene(
                QRectF(0, 0, UtrMiniItem::W, UtrMiniItem::H));
        if (!mini && v.items().value(m))
            armUtr = v.items().value(m)->mapRectToScene(QRectF(0, 0, UtrItem::W, UtrItem::H));
    }
    snprintf(nm, sizeof(nm), "%s: блок АРМ нарисован", tag);
    check(nm, !armBox.isNull());
    snprintf(nm, sizeof(nm), "%s: АРМ под УТР станции с АРМ (%s)", tag,
             armLast ? "последняя" : "первая");
    check(nm, !armBox.isNull() && !armUtr.isNull()
              && armBox.top() >= armUtr.bottom()
              && qAbs(armBox.center().x() - armUtr.center().x()) < 60);

    snprintf(nm, sizeof(nm), "%s: легенды на схеме нет", tag);
    check(nm, v.legendRect().isNull());
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(true);
    runCase("полная, АРМ на первой станции", false, false);
    runCase("полная, АРМ на последней станции", false, true);
    runCase("упрощённая, АРМ на первой станции", true, false);
    runCase("упрощённая, АРМ на последней станции", true, true);
    if (fails == 0) {
        printf("LINEAR LAYOUT: OK\n");
        return 0;
    }
    printf("LINEAR LAYOUT: FAILED (%d)\n", fails);
    return 1;
}
