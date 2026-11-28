// Раунд 55: замечания оператора — закрепление тестом.
// П1 «сделай АРМ шириной с УТР и повыше, текст внутри больше,
//     сейчас похоже, что он не подключен»: блок АРМ — ширина
//     как УТР (упрощенная 100, полная 200), высота 1.5×/крупная,
//     текст fontBig «АРМ-ШН», отвод — видимая линия ВОЛС.
// П2 «Отдельная линия ВОЛС станция—станция пусть выходит прямым
//     ЛУЧОМ из Блока станции, а не за УТР»: замыкающая выходит
//     горизонталью НА ВЫСОТЕ ПОРТА из Блока станции (через рамку)
//     до правого поля сцены; вертикали спуска — только ЗА схемой.
// П3 «упрощенную сделай компактнее по ширине; Блоки Станции/С/У
//     компактнее по высоте»: поля объекта 30 (симметрия сохранена),
//     зазоры 40; блоки: строка 14, паддинги 6, реле 26.
// П4 (инвариант): ВОЛС×блоки ≤2 пересечений на 24 комбинациях.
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
#include "UtrMiniItem.h"
#include "UtrItem.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-64s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

struct Scene {
    QList<QRectF> blocks;       // блоки схем (кисть BlockBg)
    QList<QGraphicsPathItem *> fibers;
    QRectF armBox;              // блок АРМ-ШН
    QString armTip;
    QList<QGraphicsPathItem *> armWires;
    QList<QGraphicsSimpleTextItem *> armTexts;
    QList<QRectF> frames;       // пунктирные рамки объектов
};

static Scene collect(SchemeView &v)
{
    Scene s;
    const auto items = v.scene()->items();
    for (QGraphicsItem *it : items) {
        if (auto *r = qgraphicsitem_cast<QGraphicsRectItem *>(it)) {
            const QString tip = r->toolTip();
            if (tip.startsWith(QStringLiteral("АРМ-ШН"))) {
                s.armBox = r->sceneBoundingRect();
                s.armTip = tip;
                continue;
            }
            if (r->brush().style() != Qt::NoBrush)
                s.blocks << r->sceneBoundingRect();
        } else if (auto *p = qgraphicsitem_cast<QGraphicsPathItem *>(it)) {
            const QPen pen = p->pen();
            if (pen.brush() == QBrush(Theme::Fiber) && pen.widthF() >= 2.5)
                s.fibers << p;
            else if (pen.brush() == QBrush(Theme::ArmWire))
                s.armWires << p;
            else if (pen.style() == Qt::DashLine && pen.widthF() < 2.0
                     && p->sceneBoundingRect().width() > 100)
                s.frames << p->sceneBoundingRect();
        } else if (auto *t = qgraphicsitem_cast<QGraphicsSimpleTextItem *>(it)) {
            if (t->text() == QStringLiteral("АРМ-ШН"))
                s.armTexts << t;
        }
    }
    return s;
}

// Число «входов» пути в прямоугольник
static int crossings(const QPainterPath &pp, const QRectF &rc)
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
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-r55"));
    Theme::setLight(false);
    const SchemeConfig cfg0 = SchemeConfig::defaultScheme();
    char nm[160];

    // ===== П1: АРМ на всех мнемосхемах, крупный, с отводом =========
    // ===== П4: ВОЛС×блоки ≤2 — 24 комбинации =======================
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

        // П1: нарисован + крупный (ширина как УТР)
        snprintf(nm, sizeof(nm),
                 "П1: %s rows=%d — АРМ нарисован", kind, rows);
        check(nm, !s.armBox.isNull());

        const qreal wantW = mini ? UtrMiniItem::W : UtrItem::W;
        // Раунд 56 (П1): высота АРМ ЕДИНАЯ 66 в обоих видах
        const qreal wantH = 66.0;
        snprintf(nm, sizeof(nm),
                 "П1: %s rows=%d — АРМ шириной с УТР %.0f, "
                 "высота %.0f", kind, rows, wantW, wantH);
        check(nm, qAbs(s.armBox.width() - wantW) < 2.0
                      && qAbs(s.armBox.height() - wantH) < 2.0);

        // П1: текст «АРМ-ШН» крупный (fontBig 20px: высота > 16)
        bool bigText = false;
        for (auto *t : s.armTexts)
            if (t->font().pixelSize() >= 20) bigText = true;
        snprintf(nm, sizeof(nm),
                 "П1: %s rows=%d — текст АРМ-ШН крупный (≥20px)",
                 kind, rows);
        check(nm, bigText && !s.armTexts.isEmpty());

        // П1: отвод — видимая линия от оптики
        snprintf(nm, sizeof(nm),
                 "П1: %s rows=%d — отвод ВОЛС виден", kind, rows);
        check(nm, s.armWires.size() >= 1);

        // П1: внутри рамки станции
        bool inside = false;
        for (const QRectF &f : s.frames)
            if (f.contains(s.armBox)) inside = true;
        snprintf(nm, sizeof(nm),
                 "П1: %s rows=%d — АРМ в пределах станции", kind, rows);
        check(nm, inside);

        // П1: каскад в подсказке
        const QString low = s.armTip.toLower();
        snprintf(nm, sizeof(nm),
                 "П1: %s rows=%d — каскад в подсказке", kind, rows);
        check(nm, low.contains(QStringLiteral("ответвител"))
                      && low.contains(QStringLiteral("медиаконвертер")));

        // П4: каждая линия ≤2 пересечений с каждым блоком
        int worst = 0;
        for (QGraphicsPathItem *pi : s.fibers) {
            const QPainterPath pp = pi->mapToScene(pi->path());
            for (const QRectF &r : s.blocks)
                worst = qMax(worst, crossings(pp, r));
        }
        snprintf(nm, sizeof(nm),
                 "П4: %s rows=%d — ВОЛС×блоки ≤2 (макс %d)",
                 kind, rows, worst);
        check(nm, worst <= 2);
    }

    // ===== П2: замыкающая — ПРЯМОЙ ЛУЧ из Блока станции ============
    // полная + упрощенная (обычная/компакт), rows 0..7: находим
    // замыкающую (подсказка «Отдельная линия ВОЛС») и проверяем:
    //  * первый сегмент — ГОРИЗОНТАЛЬ на высоте порта pa;
    //  * горизонталь доходит до правого поля сцены (x > sceneRight-80);
    //  * вертикаль спуска — ЗА рамкой последней станции (правее
    //    её правого края) — «выходит из Блока станции, не за УТР»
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
        QGraphicsPathItem *closing = nullptr;
        for (QGraphicsPathItem *pi : s.fibers)
            if (pi->toolTip().startsWith(
                    QStringLiteral("Отдельная линия ВОЛС")))
                closing = pi;
        snprintf(nm, sizeof(nm),
                 "П2: %s rows=%d — замыкающая найдена", kind, rows);
        check(nm, closing != nullptr);
        if (!closing) continue;
        const QPainterPath pp = closing->mapToScene(closing->path());
        const QPointF p0 = pp.elementAt(0);
        const QPointF p1 = pp.elementAt(1);
        const qreal sceneRight = v.scene()->sceneRect().right();
        // 1-й сегмент — горизонталь на высоте порта
        snprintf(nm, sizeof(nm),
                 "П2: %s rows=%d — выход ПРЯМЫМ ЛУЧОМ (горизонталь "
                 "на высоте порта)", kind, rows);
        check(nm, qAbs(p0.y() - p1.y()) < 1.0 && p1.x() > p0.x() + 100);
        // луч доходит до правого поля
        snprintf(nm, sizeof(nm),
                 "П2: %s rows=%d — луч до правого поля сцены",
                 kind, rows);
        check(nm, p1.x() > sceneRight - 80.0);
        // вертикаль спуска — за последним объектом: X вертикали
        // правее самой правой рамки ряда замыкающей
        qreal lastFrameRight = 0;
        for (const QRectF &f : s.frames)
            lastFrameRight = qMax(lastFrameRight, f.right());
        snprintf(nm, sizeof(nm),
                 "П2: %s rows=%d — спуск ЗА станцией (не у УТР)",
                 kind, rows);
        check(nm, p1.x() >= lastFrameRight - 1.0);
    }

    // ===== П3: компактность =========================================
    // (v1.2: одна строка — новая раскладка rebuildLinear, проверяется
    // linear_layout_test; компактность прежней раскладки — на rows=2)
    {
        AppState state;
        SchemeConfig cfg = cfg0;
        cfg.rows = 2;
        state.setScheme(cfg);
        SchemeView v;
        v.setViewKind(SchemeView::ViewKind::Connections);
        v.rebuild(cfg, &state);
        const qreal w = v.scene()->sceneRect().width();
        snprintf(nm, sizeof(nm),
                 "П3: упрощенная rows=1 — компактнее по ширине "
                 "(%.0f ≤ 4000, было 4364)", w);
        check(nm, w <= 4000.0);

        // блоки компактнее: релейный (макс) ≤ 132 (было 158),
        // минимальный (однострочный) ≤ 34 (было 40)
        const Scene s = collect(v);
        QList<qreal> hs;
        for (const QRectF &b : s.blocks)
            if (b.width() >= 100 && b.width() <= 130)
                hs << b.height();
        std::sort(hs.begin(), hs.end());
        snprintf(nm, sizeof(nm),
                 "П3: блоки схем компактнее (макс %.0f ≤ 132, "
                 "было 158)", hs.isEmpty() ? -1.0 : hs.last());
        check(nm, !hs.isEmpty() && hs.last() <= 132.0);
        // минимальный фактический блок — двухстрочный (в дефолт-
        // схеме однострочных нет): 6+2*14+6+1(перо) = 41 ≤ 42
        // (прежде 8+2*16+8+1 = 49)
        snprintf(nm, sizeof(nm),
                 "П3: минимальный блок компактнее (%.0f ≤ 42)",
                 hs.isEmpty() ? -1.0 : hs.first());
        check(nm, !hs.isEmpty() && hs.first() <= 42.0);

        // симметрия С/У сохранена (Р54): поля рамки равны
        QList<QGraphicsItem *> utrItems;
        // первая строка раскладки: УТР и рамки верхнего ряда
        qreal topY = 1e9, topF = 1e9;
        for (QGraphicsItem *it : v.scene()->items())
            if (dynamic_cast<UtrMiniItem *>(it)) topY = qMin(topY, it->scenePos().y());
        for (const QRectF &fr0 : s.frames) topF = qMin(topF, fr0.top());
        for (QGraphicsItem *it : v.scene()->items())
            if (dynamic_cast<UtrMiniItem *>(it) && qAbs(it->scenePos().y() - topY) < 1.0)
                utrItems << it;
        std::sort(utrItems.begin(), utrItems.end(),
                  [](QGraphicsItem *a, QGraphicsItem *b) {
                      return a->scenePos().x() < b->scenePos().x();
                  });
        if (s.frames.size() >= 2 && utrItems.size() >= 3) {
            // С/У №10 — вторая рамка; УТР1/УТР2 — узлы 1,2
            QRectF f;
            QList<QRectF> fr;
            for (const QRectF &fr0 : s.frames)
                if (qAbs(fr0.top() - topF) < 1.0) fr << fr0;
            std::sort(fr.begin(), fr.end(),
                      [](const QRectF &a, const QRectF &b) {
                          return a.left() < b.left();
                      });
            f = fr[1];
            const qreal u1 = utrItems[1]->scenePos().x();
            const qreal u2 = utrItems[2]->scenePos().x();
            const qreal lg = u1 - f.left();
            const qreal rg = f.right() - (u2 + UtrMiniItem::W);
            snprintf(nm, sizeof(nm),
                     "П3: С/У центрировано (%.0f/%.0f)", lg, rg);
            check(nm, qAbs(lg - rg) < 6.0);
        } else {
            check("П3: С/У центрировано (сбор сцены)", false);
        }
    }

    // Снимки: упрощенная обычная/компакт + полная
    {
        AppState state;
        state.setScheme(cfg0);
        SchemeView v;
        v.setViewKind(SchemeView::ViewKind::Connections);
        v.rebuild(cfg0, &state);
        render(v, "/home/z/my-project/download/r55_simple.png",
               1600, 1100);
        v.setCompact(true);
        v.rebuild(cfg0, &state);
        render(v, "/home/z/my-project/download/r55_compact.png",
               1600, 900);
        SchemeView v2;
        v2.setViewKind(SchemeView::ViewKind::Mnemo);
        v2.rebuild(cfg0, &state);
        render(v2, "/home/z/my-project/download/r55_full.png",
               1600, 1300);
    }

    if (fails == 0) {
        printf("R55-PROBE: OK\n");
        return 0;
    }
    printf("R55-PROBE: FAILED (%d)\n", fails);
    return 1;
}
