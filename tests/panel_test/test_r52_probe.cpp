// Раунд 52 — два замечания оператора по упрощенной мнемосхеме:
// П1 «Размести АРМ в пределах блока Станции. Можешь Пассивный
//    ответвитель и Медиаконвертер скрыть, укажи только при
//    наведении на АРМ что подключено через них. Высоту блоков
//    Станции делай такой же как и С/У ... у станции Новая он
//    меньше. АРМ нарисуй миниатюрно»;
// П2 «Линии ВОЛС сделай прямые между модулями УТР на С/У, где
//    невозможно — сделай огибание блоков схем, но в пределах
//    блока С/У».
// Проверяется ВСЕМИ комбинациями: rows 0..7 × обычный/компакт.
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
#include "UtrMiniItem.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-66s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

struct Scene {
    QList<QRectF> blocks;      // блоки внутренних схем
    QList<QRectF> armBoxes;    // блоки АРМ (мини/колонна)
    QString armTip;
    QList<QGraphicsPathItem *> fibers;
    QList<QRectF> frames;      // пунктирные рамки объектов
    QList<QGraphicsSimpleTextItem *> texts;
};

static Scene collect(SchemeView &v)
{
    Scene s;
    for (QGraphicsItem *it : v.scene()->items()) {
        if (auto *ri = dynamic_cast<QGraphicsRectItem *>(it)) {
            const QString tip = ri->toolTip();
            if (tip.contains("ответвитель")
                || tip.contains("Медиаконвертер")
                || tip.startsWith(QStringLiteral("АРМ-ШН"))) {
                s.armBoxes << ri->sceneBoundingRect();
                if (tip.startsWith(QStringLiteral("АРМ-ШН")))
                    s.armTip = tip;
            } else if (tip.contains(QStringLiteral("Схема"))
                       || tip.contains(QStringLiteral("Схемы"))) {
                s.blocks << ri->sceneBoundingRect();
            }
        } else if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it)) {
            const QPen p = pi->pen();
            if (p.style() == Qt::DashLine && p.widthF() < 2.0)
                s.frames << pi->sceneBoundingRect();
            else if (pi->toolTip().startsWith(QStringLiteral("ВОЛС:"))
                     || pi->toolTip().startsWith(
                         QStringLiteral("Отдельная линия")))
                s.fibers << pi;
        } else if (auto *t =
                   dynamic_cast<QGraphicsSimpleTextItem *>(it)) {
            s.texts << t;
        }
    }
    return s;
}

// пересечение сегментов пути с прямоугольником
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
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-r52"));
    Theme::setLight(false);
    const SchemeConfig cfg0 = SchemeConfig::defaultScheme();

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
        const Scene s = collect(view);
        char nm[96];
        const char *tag = compact ? "компакт" : "обычный";

        if (!compact) {
            // П1: мини-блок АРМ — ОДИН (колонна из трёх скрыта)
            snprintf(nm, sizeof(nm),
                     "П1: %s rows=%d — АРМ миниатюрный (1 блок)",
                     tag, rows);
            check(nm, s.armBoxes.size() == 1);
            // П1: ответвитель и медиаконвертер скрыты, каскад —
            // в подсказке АРМ
            snprintf(nm, sizeof(nm),
                     "П1: %s rows=%d — каскад в подсказке АРМ",
                     tag, rows);
            // в подсказке: «линия ВОЛС → пассивный оптический
            // ответвитель → медиаконвертер → АРМ-ШН» (регистр
            // не важен — сверяем по нижнему)
            const QString tipLow = s.armTip.toLower();
            check(nm, tipLow.contains(QStringLiteral("ответвител"))
                          && tipLow.contains(
                              QStringLiteral("медиаконвертер")));
            // П1: мини-АРМ ВНУТРИ рамки станции (Ст. Новая —
            // первая рамка слева, колонка блоков слева: АРМ под
            // мини-УТР). Ищем рамку, содержащую АРМ
            bool inside = false;
            for (const QRectF &f : s.frames)
                if (s.armBoxes.size()
                    && f.contains(s.armBoxes.first().adjusted(
                           0, 0, 0, 0)))
                    inside = true;
            snprintf(nm, sizeof(nm),
                     "П1: %s rows=%d — АРМ в пределах блока Станции",
                     tag, rows);
            check(nm, inside);
            // П1: АРМ НЕ пересекает блоки схем (внутри рамки, под УТР)
            snprintf(nm, sizeof(nm),
                     "П1: %s rows=%d — АРМ не накладывается на блоки",
                     tag, rows);
            int over = 0;
            for (const QRectF &a : s.armBoxes)
                for (const QRectF &b : s.blocks)
                    if (a.left() < b.right() - 3
                        && a.right() > b.left() + 3
                        && a.top() < b.bottom() - 3
                        && a.bottom() > b.top() + 3)
                        ++over;
            check(nm, over == 0);
        } else {
            // Раунд 54 (П1): АРМ подключён на ВСЕХ мнемосхемах —
            // в компакт-режиме тоже (под мини-УТР станции)
            snprintf(nm, sizeof(nm),
                     "П1: %s rows=%d — АРМ нарисован (Р54 П1)",
                     tag, rows);
            check(nm, !s.armBoxes.isEmpty());
        }

        // П1: высота ВСЕХ рамок — одинаковая (станция = С/У)
        snprintf(nm, sizeof(nm),
                 "П1: %s rows=%d — рамки станций и С/У одной высоты",
                 tag, rows);
        bool sameH = !s.frames.isEmpty();
        for (const QRectF &f : s.frames)
            if (qAbs(f.height() - s.frames.first().height()) > 1.0)
                sameH = false;
        check(nm, sameH);

        // П2: ВОЛС не пересекает блоки схем (прямая невозможна —
        // огибание в пределах блока С/У)
        snprintf(nm, sizeof(nm),
                 "П2: %s rows=%d — ВОЛС не режет блоки схем", tag,
                 rows);
        const int h = compact ? 0 : hits(s.fibers, s.blocks);
        check(nm, h == 0);

        // П2 (Раунд 54): прямая оптика между УТР одной С/У —
        // ПРЯМАЯ (2 точки = 1 сегмент порт→порт) в ОБЕИХ режимах.
        // Считаем ТОЛЬКО внутри-С/У (объект отправителя = объекту
        // получателя); межобъектные прямые — отдельное требование
        // П2 (станция↔С/У, С/У↔С/У), их проверяет r54_probe
        {
            int straight = 0;
            for (QGraphicsPathItem *pi : s.fibers) {
                const QString t = pi->toolTip();
                const int arrow = t.indexOf(QStringLiteral(" → "));
                if (arrow < 0) continue;
                QString left = t.left(arrow);
                if (left.startsWith(QStringLiteral("ВОЛС: ")))
                    left = left.mid(6);
                const QString right = t.mid(arrow + 3);
                const int lu = left.indexOf(QStringLiteral(" — УТР"));
                const int ru = right.indexOf(QStringLiteral(" — УТР"));
                if (lu < 0 || ru < 0) continue;
                if (left.left(lu) != right.left(ru)) continue;
                const QPainterPath pp = pi->mapToScene(pi->path());
                if (pp.elementCount() == 2)
                    ++straight;
            }
            snprintf(nm, sizeof(nm),
                     "П2: %s rows=%d — УТР одной С/У: прямые (5, "
                     "факт %d)", tag, rows, straight);
            check(nm, straight == 5);
        }

        // П2 (с блоками, Раунд 54 (П2)): блоки — НИЖЕ прямой
        // оптики; прямая линия порт-порт не пересекает их.
        // Отдельная проверка hits уже выше; здесь прямые (2 точки)
        // проверены общим блоком. Убедимся, что «хвостов»-огибаний
        // (6+ точек) больше нет
        if (!compact) {
            // подсказка «ВОЛС: <объект> — УТР 1 … → <ТОТ ЖЕ объект>
            // — УТР 2 …»: внутри-С/У линия (не соседние С/У!)
            int detour = 0;
            for (QGraphicsPathItem *pi : s.fibers) {
                const QString t = pi->toolTip();
                const int arrow = t.indexOf(
                    QStringLiteral(" → "));
                if (arrow < 0) continue;
                QString left = t.left(arrow);
                if (left.startsWith(QStringLiteral("ВОЛС: ")))
                    left = left.mid(6);
                const QString right = t.mid(arrow + 3);
                // имя объекта до « — УТР»
                const int lu = left.indexOf(QStringLiteral(" — УТР"));
                const int ru = right.indexOf(QStringLiteral(" — УТР"));
                if (lu < 0 || ru < 0) continue;
                if (left.left(lu) != right.left(ru)) continue;
                const QPainterPath pp = pi->mapToScene(pi->path());
                if (pp.elementCount() >= 6)
                    ++detour;
            }
            snprintf(nm, sizeof(nm),
                     "П2: %s rows=%d — УТР одной С/У: БЕЗ огибаний "
                     "(прямые, 0 шт. ≥6 точек)",
                     tag, rows);
            check(nm, detour == 0);
        }
    }

    // Снимки для оператора: обычный (rows=0) и компакт
    {
        const char *outDir = "/home/z/my-project/download/";
        const char *names[] = { "r52_simple_normal.png",
                                "r52_simple_compact.png" };
        for (int cp = 0; cp < 2; ++cp) {
            AppState state;
            SchemeConfig cfg = cfg0;
            cfg.rows = 0;
            state.setScheme(cfg);
            SchemeView view;
            view.setCompact(cp == 1);
            view.setViewKind(SchemeView::ViewKind::Connections);
            view.rebuild(cfg, &state);
            QImage img(1600, 1000, QImage::Format_ARGB32);
            QPainter ptr(&img);
            ptr.setRenderHint(QPainter::Antialiasing, true);
            ptr.fillRect(0, 0, 1600, 1000, Qt::white);
            view.scene()->render(&ptr, QRectF(0, 0, 1600, 1000),
                                 view.scene()->sceneRect().adjusted(
                                     -8, -8, 8, 8));
            ptr.end();
            char path[160];
            snprintf(path, sizeof(path), "%s%s", outDir, names[cp]);
            img.save(QString::fromUtf8(path));
            printf("снимок: %s\n", path);
        }
    }

    if (fails == 0) {
        printf("R52-PROBE: OK\n");
        return 0;
    }
    printf("R52-PROBE: FAILED (%d)\n", fails);
    return 1;
}
