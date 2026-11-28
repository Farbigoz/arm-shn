// Диагностическая сборка Раунда 39: (1) линии ВОЛС не пересекают
// прямоугольники МОДУЛЕЙ УТР (в обоих видах мнемосхемы);
// (2) высота блоков внутренних схем — минимальная по содержимому
// (проверка: блок «Схема смены направления» ниже названия + 2 реле,
// прочие — по названию, все блоки не выше contentH+pad);
// (3) упрощенная: «Скрыть подключение» убирает блоки.
#include <QApplication>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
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

// пересечение отрезка [p1..p2] с прямоугольником r (с допуском t)
static bool segHitsRect(const QPointF &p1, const QPointF &p2,
                         const QRectF &r, qreal t)
{
    const qreal x1 = qMin(p1.x(), p2.x()), x2 = qMax(p1.x(), p2.x());
    const qreal y1 = qMin(p1.y(), p2.y()), y2 = qMax(p1.y(), p2.y());
    return x1 < r.right() - t && x2 > r.left() + t
           && y1 < r.bottom() - t && y2 > r.top() + t;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    SchemeConfig cfg = SchemeConfig::defaultScheme();
    AppState state;
    SchemeView view;
    view.rebuild(cfg, &state);

    // 1) ВОЛС против прямоугольников УТР (модулей)
    {
        // Пересечение с САМИМ модулем УТР (W×H, без расширенного запаса
        // ±30 под квадраты портов); зона порта (PortY±14, края ±30)
        // — штатное подключение линии к порту, не считаем дефектом
        QList<QRectF> utrs;
        for (QGraphicsItem *it : view.scene()->items()) {
            if (auto *u = dynamic_cast<UtrItem *>(it)) {
                const QPointF pos = u->pos();
                utrs << QRectF(pos.x(), pos.y(),
                               UtrItem::W, UtrItem::H);
            }
        }
        const auto portZone = [](const QRectF &r) {
            return QRectF(r.left() - 30.0, r.top() + UtrItem::PortY - 14.0,
                          r.width() + 60.0, 28.0);
        };
        int hits = 0;
        for (QGraphicsItem *it : view.scene()->items()) {
            auto *pi = dynamic_cast<QGraphicsPathItem *>(it);
            if (!pi || pi->pen().color() != Theme::Fiber) continue;
            const QPainterPath pp = pi->mapToScene(pi->path());
            for (int i = 0; i + 1 < pp.elementCount(); ++i) {
                const QPainterPath::Element e1 = pp.elementAt(i);
                const QPainterPath::Element e2 = pp.elementAt(i + 1);
                for (const QRectF &u : utrs) {
                    if (!segHitsRect(QPointF(e1.x, e1.y), QPointF(e2.x, e2.y),
                                     u, 3.0))
                        continue;
                    // штатное подключение к порту — не дефект
                    const QRectF pz = portZone(u);
                    const QPointF mid((e1.x + e2.x) / 2, (e1.y + e2.y) / 2);
                    if (pz.contains(mid))
                        continue;
                    printf("   HIT: seg (%.0f,%.0f)-(%.0f,%.0f) utr "
                           "(%.0f..%.0f, %.0f..%.0f)\n",
                           e1.x, e1.y, e2.x, e2.y,
                           u.left(), u.right(), u.top(), u.bottom());
                    ++hits;
                }
            }
        }
        check("полная: ВОЛС не пересекает модули УТР", hits == 0);
    }

    // 2) Высота блоков — минимальная по содержимому:
    //    колонна блоков объекта заканчивается ниже последнего блока
    //    (высота не раздута до BlocksBotOff)
    {
        // найдём блоки «Схемы извещения» (без реле): их высота ≈ высота
        // названия (2 строки) + отступы; блоки с реле — больше, но тоже
        // по содержимому. Проверяем: блоки НЕ выходят за rowTop+BlocksBotOff
        // (раздутый старый лимит) — т.е. колонна заканчивается раньше.
        // по РЯДАМ: колонна каждого ряда — низ последнего блока против
        // верха первого; высота колонны = max(содержимое), старая зона
        // была 620 (BlocksBotOff-BlocksTopOff)
        QMultiMap<int, QPair<qreal,qreal>> rowBlocks; // row -> (top,bottom)
        int found = 0;
        for (QGraphicsItem *it : view.scene()->items()) {
            if (auto *ri = dynamic_cast<QGraphicsRectItem *>(it)) {
                const QString tip = ri->toolTip();
                if (tip.contains(QStringLiteral("Схема"))
                    || tip.contains(QStringLiteral("Схемы"))) {
                    ++found;
                    // ряд = round((top - TitleH) / RowAdvance) эвристика:
                    const qreal t = ri->sceneBoundingRect().top();
                    const int row = int((t - 166.0) / 1130.0 + 0.5);
                    rowBlocks.insert(row,
                        qMakePair(ri->sceneBoundingRect().top(),
                                  ri->sceneBoundingRect().bottom()));
                }
            }
        }
        qreal maxColH = 0;
        for (const auto &rk : rowBlocks.uniqueKeys()) {
            qreal top = 1e9, bot = 0;
            for (auto it = rowBlocks.find(rk); it != rowBlocks.end()
                 && it.key() == rk; ++it) {
                top = qMin(top, it.value().first);
                bot = qMax(bot, it.value().second);
            }
            maxColH = qMax(maxColH, bot - top);
        }
        printf("   DBG: blocks=%d maxColH=%.0f (старая зона 620)\n",
               found, maxColH);
        // 7 объектов × 2 блока (смена направления + увязка/извещение)
        check("полная: блоки найдены (14)", found == 14);
        // минимальная высота: 2 блока С/У (смена+извещение): смена с
        // реле ≈ 130 + извещение ≈ 60 + зазор 12 ≈ 202; станция 2 блока
        // ≈ 100. Лимит: < 300 (раньше 620)
        check("полная: высота колонн минимальна (<300, было 620)",
              maxColH < 300);
    }

    // 3) Упрощенная: «Скрыть подключение» убирает блоки
    view.setViewKind(SchemeView::ViewKind::Connections);
    view.setCompact(true);
    {
        int blocks = 0;
        for (QGraphicsItem *it : view.scene()->items()) {
            if (auto *ri = dynamic_cast<QGraphicsRectItem *>(it)) {
                const QString tip = ri->toolTip();
                if (tip.contains(QStringLiteral("Схема"))
                    || tip.contains(QStringLiteral("Схемы")))
                    ++blocks;
            }
        }
        check("упрощенная+compact: блоки внутренних схем скрыты", blocks == 0);
        check("упрощенная+compact: реле тоже скрыты",
              view.relayLamps().isEmpty());
    }
    view.setCompact(false);

    printf("R39-PROBE: %s\n", fails ? "FAILED" : "OK");
    return fails ? 1 : 0;
}
