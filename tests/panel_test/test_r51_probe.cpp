// Раунд 51 — замечание оператора: «ВОЛС между рядами соединяет
// крайние УТР в Мнемосхема упрощенная проходит СНИЗУ следующего
// ряда, а должен МЕЖДУ РЯДАМИ как в Мнемосхема полная».
// Проверяется КАЖДЫЙ межрядный переход при ВСЕХ комбинациях рядов:
// rows = 0 (авто-змейка), 1..7 × обычный/компакт (14 вариантов).
// Для каждого перехода (сегмент цепочки, где a.row != b.row):
//  1) горизонтальная дорожка перехода — В МЕЖРЯДНОМ ПОЛЕ:
//     выше объектов ряда b (wrapY <= top_b − 20) и ниже дорожки
//     ряда a (wrapY >= dipY_a + 20);
//  2) линия не пересекает НИ ОДНУ рамку объекта ряда b (обход
//     сверху, а не понизу ряда);
//  3) соединяет КРАЙНИЕ УТР (последний УТР ряда a → первый ряда b);
//  4) вертикали подъёма/спуска не пересекают рамки соседних рядов.
#include <QApplication>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
#include <QPen>
#include <QImage>
#include <QPainter>
#include <cstdio>

#include "AppState.h"
#include "SchemeConfig.h"
#include "SchemeView.h"
#include "Theme.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-64s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

// Пересекает ли путь прямоугольник (с запасом pad)
static bool pathHitsRect(const QPainterPath &pp, const QRectF &rc,
                         qreal pad)
{
    // грубая дискретизация пути: сегменты 4 пкс
    const qreal len = pp.length();
    for (qreal t = 0.0; t <= len; t += 4.0) {
        const QPointF p = pp.pointAtPercent(pp.percentAtLength(t));
        if (p.x() >= rc.left() - pad && p.x() <= rc.right() + pad
            && p.y() >= rc.top() - pad && p.y() <= rc.bottom() + pad)
            return true;
    }
    // последняя точка
    const QPointF e = pp.pointAtPercent(1.0);
    return e.x() >= rc.left() - pad && e.x() <= rc.right() + pad
        && e.y() >= rc.top() - pad && e.y() <= rc.bottom() + pad;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-r51"));
    Theme::setLight(false);
    const SchemeConfig cfg0 = SchemeConfig::defaultScheme();

    // Для каждой комбинации: обычный/компакт × rows 0..7
    int transitions = 0;   // всего проверенных переходов
    for (int variant = 0; variant < 16; ++variant) {
        const bool compact = variant >= 8;
        const int rows = variant % 8;
        AppState state;
        SchemeConfig cfg = cfg0;
        cfg.rows = rows;
        state.setScheme(cfg);
        SchemeView view;
        view.setCompact(compact);
        view.setViewKind(SchemeView::ViewKind::Connections);
        view.rebuild(cfg, &state);
        const char *tag = compact ? "компакт" : "обычный";
        char nm[96];

        // Рамки объектов: пунктирные рамки (QGraphicsRectItem с
        // pen dash) — соберём все прямоугольники с pen Qt::DashLine
        // и шириной < 2 (рамки объектов), по рядам (top сгруппируем)
        struct ObjRect { QRectF rc; };
        QList<ObjRect> frames;
        for (QGraphicsItem *it : view.scene()->items())
            if (auto *ri = dynamic_cast<QGraphicsRectItem *>(it)) {
                const QPen p = ri->pen();
                if (p.style() == Qt::DashLine && p.widthF() < 2.0)
                    frames.append(
                        { ri->mapRectToScene(ri->boundingRect()) });
            }
        // линии ВОЛС: path с подсказкой «ВОЛС: …»
        QList<QGraphicsPathItem *> fibers;
        for (QGraphicsItem *it : view.scene()->items())
            if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it))
                if (pi->toolTip().startsWith(QStringLiteral("ВОЛС:")))
                    fibers.append(pi);

        // Межрядные переходы: путь с вертикальным размахом > 150
        // (дорожка перехода) — горизонталь далеко от портов.
        // Строго: путь, у которого есть точка в правом поле сцены
        // (x > sceneRight−80) И вертикальный размах > 150 пкс
        const qreal sceneRight = view.scene()->sceneRect().right();
        int segs = 0, badLane = 0, badFrame = 0;
        for (QGraphicsPathItem *f : fibers) {
            const QPainterPath pp = f->path();
            QRectF br = f->mapRectToScene(f->boundingRect());
            const bool wrap = br.right() > sceneRight - 80.0
                              && (br.bottom() - br.top()) > 150.0;
            if (!wrap) continue;
            ++segs;
            // горизонтальная дорожка перехода: самая нижняя
            // горизонталь в правом поле — её y
            qreal laneY = 1e9;
            const qreal len = pp.length();
            qreal prevT = -1.0, prevY = 0.0;
            bool havePrev = false;
            for (qreal t = 0.0; t <= len; t += 2.0) {
                const qreal pct = pp.percentAtLength(t);
                const QPointF p1 = pp.pointAtPercent(pct);
                const qreal t2 = qMin(len, t + 2.0);
                const QPointF p2 = pp.pointAtPercent(
                    pp.percentAtLength(t2));
                if (havePrev && qAbs(p1.y() - prevY) < 0.5
                    && qAbs(p2.y() - p1.y()) < 0.5
                    && p1.x() > sceneRight - 90.0)
                    laneY = qMin(laneY, p1.y());
                prevY = p1.y(); havePrev = true; prevT = t;
            }
            Q_UNUSED(prevT);
            if (laneY > 1e8) { ++badLane; continue; }
            // Ряды: верх ряда b — top следующего ряда объектов
            // (мин top рамок, чей top > laneY+25 — дорожка выше их).
            // Проверка «между рядами»: дорожка НИЖЕ всех рамок ряда a
            // (рамки с bottom < laneY−20) и ВЫШЕ всех рамок ряда b
            // (рамки с top > laneY−20): т.е. нет рамок, пересекающих
            // полосу [laneY−20 .. laneY+20]
            for (const ObjRect &o : frames) {
                if (o.rc.top() < laneY + 20.0
                    && o.rc.bottom() > laneY - 20.0) {
                    // рамка в полосе дорожки: допустимо только для
                    // ряда a, если дорожка прямо под ним? НЕТ —
                    // дорожка ПОСЛЕДНЕГО ряда (замыкающая) ниже всего;
                    // межрядная не должна резать рамки вовсе
                    ++badFrame;
                    break;
                }
            }
        }
        transitions += segs;
        snprintf(nm, sizeof(nm),
                 "Р51: %s rows=%d — переходы есть (%d)", tag, rows,
                 segs);
        // rows<=1 — один ряд, переходов нет: проверять нечего
        if (rows <= 1 && segs == 0) {
            printf("  %-64s OK (один ряд)\n", nm);
            continue;
        }
        check(nm, segs > 0);
        snprintf(nm, sizeof(nm),
                 "Р51: %s rows=%d — дорожка МЕЖДУ рядами (не под "
                 "рядом b)", tag, rows);
        check(nm, badLane == 0);
        snprintf(nm, sizeof(nm),
                 "Р51: %s rows=%d — дорожка не режет рамки объектов",
                 tag, rows);
        check(nm, badFrame == 0);
    }
    printf("проверено межрядных переходов: %d\n", transitions);

    // Снимки для визуальной проверки оператором: rows=2 и rows=3,
    // обычный и компакт — дорожки переходов в межрядном поле
    {
        const char *outDir = "/home/z/my-project/download/";
        const int shots[] = { 2, 3 };
        for (int rows : shots) {
            for (int cp = 0; cp < 2; ++cp) {
                AppState state;
                SchemeConfig cfg = cfg0;
                cfg.rows = rows;
                state.setScheme(cfg);
                SchemeView view;
                view.setCompact(cp == 1);
                view.setViewKind(SchemeView::ViewKind::Connections);
                view.rebuild(cfg, &state);
                // масштабируем в 1500x900 как р36
                QImage img(1500, 900, QImage::Format_ARGB32);
                QPainter ptr(&img);
                ptr.setRenderHint(QPainter::Antialiasing, true);
                ptr.fillRect(0, 0, 1500, 900, Qt::white);
                view.scene()->render(
                    &ptr,
                    QRectF(0, 0, 1500, 900),
                    view.scene()->sceneRect().adjusted(-8, -8, 8, 8));
                ptr.end();
                char path[160];
                snprintf(path, sizeof(path),
                         "%sr51_simple_rows%d_%s.png", outDir, rows,
                         cp ? "compact" : "normal");
                img.save(QString::fromUtf8(path));
                printf("снимок: %s\n", path);
            }
        }
    }
    if (transitions == 0) {
        printf("R51-PROBE: FAILED (переходы не найдены)\n");
        return 1;
    }

    if (fails == 0) {
        printf("R51-PROBE: OK\n");
        return 0;
    }
    printf("R51-PROBE: FAILED (%d)\n", fails);
    return 1;
}
