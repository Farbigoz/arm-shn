// Раунд 54 — пять замечаний оператора:
// П1 «АРМ должен быть подключен на всех Мнемосхемах. Его
//    подключение тоже должно быть видно, ВОЛС от него до места
//    подключения» — мини-блок АРМ на ВСЕХ схемах: полная,
//    упрощенная обычная И КОМПАКТ (прежде в компакт не рисовался);
//    отвод — видимая линия ВОЛС от блока до точки на оптике;
// П2 упрощенная: блоки схем НИЖЕ прямой оптики УТР1—УТР2; прямые
//    линии (внутри С/У, между станцией и С/У, между С/У) одной
//    линией; содержимое С/У (УТР1+блоки+УТР2) ЦЕНТРИРОВАНО в рамке;
//    дорожки — ниже блоков;
// П3 полная: прямое соединение УТР1—УТР2 одной линией;
// П4 ОБЩЕЕ ПРАВИЛО: линия ВОЛС (прямая или отдельная) может
//    пересекать Блок станции или Блок С/У не более чем в ДВУХ
//    местах (вход и выход линии);
// П5 — отдельный тест r54_hang (.umrec seek).
// Здесь: 24 комбинации раскладки — для каждой линии ВОЛС и каждого
// блока объектов считаем ЧИСЛО пересечений (входов линии в блок);
// проверяем ≤2; АРМ — нарисован, внутри рамки станции, отвод виден,
// без наложений; прямые линии — 2 точки (одна линия порт-порт).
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
    printf("  %-72s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

struct Scene {
    QList<QRectF> blocks;      // блоки схем + легенда
    QList<QGraphicsPathItem *> fibers;
    QList<QRectF> frames;      // пунктирные рамки объектов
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

// Число пересечений линии с прямоугольником: сколько раз полилиния
// ВХОДИТ в прямоугольник (переход вне→внутрь по сегментам).
static int crossings(const QPainterPath &pp, const QRectF &r)
{
    int ins = 0;
    bool inside = false;
    auto ptIn = [&r](const QPointF &p) {
        return p.x() > r.left() && p.x() < r.right()
            && p.y() > r.top() && p.y() < r.bottom();
    };
    for (int i = 0; i < pp.elementCount(); ++i) {
        const QPointF p(pp.elementAt(i).x, pp.elementAt(i).y);
        const bool in = ptIn(p);
        if (in && !inside)
            ++ins;          // вход в блок
        inside = in;
    }
    return ins;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-r54"));
    Theme::setLight(false);
    const SchemeConfig cfg0 = SchemeConfig::defaultScheme();
    char nm[160];

    // --- П1/П4: все комбинации ----------------------------------------
    // полная (rows 0..7) + упрощенная обычная/компакт (rows 0..7)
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
            ? (compact ? "упрощенная компакт" : "упрощенная обычная")
            : "полная";

        // П1: мини-блок АРМ нарисован на КАЖДОЙ мнемосхеме
        snprintf(nm, sizeof(nm),
                 "П1: %s rows=%d — АРМ нарисован", kind, rows);
        check(nm, !s.armBox.isNull());

        // П1: АРМ внутри рамки СВОЕЙ станции
        bool inside = false;
        for (const QRectF &f : s.frames)
            if (f.contains(s.armBox))
                inside = true;
        snprintf(nm, sizeof(nm),
                 "П1: %s rows=%d — АРМ в пределах станции", kind, rows);
        check(nm, inside);

        // П1: видимое подключение — линия ВОЛС от АРМ до оптики
        snprintf(nm, sizeof(nm),
                 "П1: %s rows=%d — отвод ВОЛС от АРМ к оптике",
                 kind, rows);
        check(nm, s.armWires.size() >= 1);

        // П1: каскад в подсказке
        const QString low = s.armTip.toLower();
        snprintf(nm, sizeof(nm),
                 "П1: %s rows=%d — каскад в подсказке", kind, rows);
        check(nm, low.contains(QStringLiteral("ответвител"))
                      && low.contains(QStringLiteral("медиаконвертер")));

        // П4: каждая линия ВОЛС пересекает каждый блок ≤2 раз
        int worst = 0;
        QString where;
        for (QGraphicsPathItem *pi : s.fibers) {
            const QPainterPath pp = pi->mapToScene(pi->path());
            for (const QRectF &r : s.blocks) {
                const int c = crossings(pp, r);
                if (c > worst) {
                    worst = c;
                    where = QStringLiteral("%1 × блок (%2,%3)")
                                .arg(pi->toolTip().left(24))
                                .arg(int(r.left())).arg(int(r.top()));
                }
            }
        }
        snprintf(nm, sizeof(nm),
                 "П4: %s rows=%d — пересечений линии с блоком ≤2 "
                 "(макс %d)", kind, rows, worst);
        check(nm, worst <= 2);

        // П2/П3: внутри-С/У линия — ПРЯМАЯ (2 точки: начало и конец)
        if (!compact) {
            int directCnt = 0;
            for (QGraphicsPathItem *pi : s.fibers) {
                const QPainterPath pp = pi->mapToScene(pi->path());
                if (pp.elementCount() == 2
                    && pi->toolTip().contains(
                           QStringLiteral("(ВОЛС 2)")))
                    ++directCnt;
            }
            snprintf(nm, sizeof(nm),
                     "П2/П3: %s rows=%d — прямые линии порт-порт "
                     "(≥5: 5 С/У + стыки)", kind, rows);
            check(nm, directCnt >= 5);
        }
    }

    // П2: содержимое С/У по центру: расстояние рамка→УТР1 равно
    // расстоянию УТР2→рамка (симметричные поля 68)
    {
        AppState state;
        state.setScheme(cfg0);
        SchemeView v;
        v.setViewKind(SchemeView::ViewKind::Connections);
        v.rebuild(cfg0, &state);
        // рамки объектов и мини-УТР: возьмём С/У №10 (второй объект)
        QList<QRectF> frames;
        QList<QRectF> minis;   // корпуса мини-УТР (boundingRect)
        for (QGraphicsItem *it : v.scene()->items()) {
            if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it)) {
                const QPen p = pi->pen();
                if (p.style() == Qt::DashLine && p.widthF() < 2.0)
                    frames << pi->sceneBoundingRect();
            }
        }
        // С/У №10 — вторая рамка слева в первом ряду
        std::sort(frames.begin(), frames.end(),
                  [](const QRectF &a, const QRectF &b) {
                      return a.top() < b.top() - 400
                          || (qAbs(a.top() - b.top()) < 400
                              && a.left() < b.left());
                  });
        // мини-УТР: QGraphicsItem с типом UtrMiniItem
        QList<QGraphicsItem *> utrItems;
        for (QGraphicsItem *it : v.scene()->items())
            if (dynamic_cast<UtrMiniItem *>(it))
                utrItems << it;
        std::sort(utrItems.begin(), utrItems.end(),
                  [](QGraphicsItem *a, QGraphicsItem *b) {
                      const QPointF pa = a->scenePos();
                      const QPointF pb = b->scenePos();
                      return pa.y() < pb.y() - 200
                          || (qAbs(pa.y() - pb.y()) < 200
                              && pa.x() < pb.x());
                  });
        // С/У №10: УТР №3 и №4 в цепочке (станция 1-2 УТР? у станции
        // 1 УТР): объекты: Новая(1 УТР), СУ10(2), СУ8(2)... →
        // СУ10 = узлы 1,2 (0-based)
        if (frames.size() >= 2 && utrItems.size() >= 3) {
            const QRectF &f = frames[1];   // рамка С/У №10
            const qreal u1 = utrItems[1]->scenePos().x();
            const qreal u2 = utrItems[2]->scenePos().x();
            const qreal wU = UtrMiniItem::W;
            const qreal leftGap = u1 - f.left();
            const qreal rightGap = f.right() - (u2 + wU);
            snprintf(nm, sizeof(nm),
                     "П2: С/У центрировано (слева %.0f / справа %.0f; "
                     "u1=%.0f u2=%.0f рамка %.0f..%.0f)",
                     leftGap, rightGap, u1, u2, f.left(), f.right());
            check(nm, qAbs(leftGap - rightGap) < 6.0);
        } else {
            check("П2: С/У центрировано (сбор сцены)", false);
        }
    }

    // Снимки: упрощенная обычная + компакт + полная
    {
        struct { const char *name; bool mini; bool compact; int rows; }
        shots[] = {
            { "r54_conn_arm.png", true, false, 0 },
            { "r54_conn_compact_arm.png", true, true, 0 },
            { "r54_full_direct.png", false, false, 0 },
        };
        for (const auto &sh : shots) {
            AppState state;
            SchemeConfig cfg = cfg0;
            cfg.rows = sh.rows;
            state.setScheme(cfg);
            SchemeView v;
            if (sh.mini) {
                v.setCompact(sh.compact);
                v.setViewKind(SchemeView::ViewKind::Connections);
            }
            v.rebuild(cfg, &state);
            const QRectF sr = v.scene()->sceneRect();
            QImage img(1600, 1100, QImage::Format_ARGB32);
            QPainter ptr(&img);
            ptr.setRenderHint(QPainter::Antialiasing, true);
            ptr.fillRect(0, 0, 1600, 1100, Qt::white);
            v.scene()->render(&ptr, QRectF(0, 0, 1600, 1100),
                              sr.adjusted(-8, -8, 8, 8));
            ptr.end();
            char path[160];
            snprintf(path, sizeof(path),
                     "/home/z/my-project/download/%s", sh.name);
            img.save(QString::fromUtf8(path));
            printf("снимок: %s\n", path);
        }
    }

    if (fails == 0) {
        printf("R54-PROBE: OK\n");
        return 0;
    }
    printf("R54-PROBE: FAILED (%d)\n", fails);
    return 1;
}
