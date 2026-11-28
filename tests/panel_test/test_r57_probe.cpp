// Раунд 57: замечания оператора — закрепление тестом.
// П1 «Исходники выкладывай полностью в архиве» — деливерибл
// (zip всего проекта arm-shn), проверяется скриптом поставки.
// П2 «Мнемосхема упрощенная. АРМ размести под УТР»: блок АРМ
//     центрирован ПОД мини-УТР станции (|центр АРМ − центр УТР|
//     ≤ 1 пкс), верх АРМ ниже низа мини-УТР.
// П3 «Размеры блоков станции и С/У по содержимому, но оставь их
//     одинаковые по высоте. То опять оптика повторно проходит по
//     этим блокам»: (а) высота ВСЕХ рамок одинакова в пределах
//     вида; (б) рамка не сильно выше содержимого (≤ 40 пкс над
//     фактическим низом контента: УТР/блоки/АРМ); (в) дорожки
//     ВОЛС (горизонтали переходов/замыкающей) НЕ проходят по
//     внутренности рамок: каждая внешняя ВОЛС входит в рамку
//     ≤2 раз (проверка Р56 сохраняется) и сегменты-«дорожки»
//     (длинные горизонтали на y вне зоны портов) не лежат внутри
//     рамки вовсе.
#include <QApplication>
#include <QImage>
#include <QPainter>
#include <QGraphicsRectItem>
#include <QGraphicsPathItem>
#include <QGraphicsSimpleTextItem>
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
    printf("  %-66s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

struct Scene {
    QList<QRectF> frames;
    QList<QPair<QPainterPath, QString>> fibers;
    QList<QPair<QPainterPath, QString>> taps;
    QRectF armBox;
    QList<QRectF> utrRects;   // (мини-)УТР модули
    QList<QRectF> blocks;     // блоки внутренних схем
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
            const QString tip = r->toolTip();
            const QRectF rc = r->rect().translated(r->scenePos());
            if (tip.startsWith(QStringLiteral("АРМ-ШН")))
                s.armBox = rc;
            else if (rc.width() >= 100 && rc.width() <= 130
                     && r->brush().style() != Qt::NoBrush && tip.size()
                     && tip.at(0).isUpper())
                s.blocks << rc;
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

// «дорожка» — горизонтальный сегмент длиной > 150, лежащий ВНУТРИ
// рамки по Y (ниже зоны портов) и накрывающий её по X, при этом НЕ
// внутренняя линия объекта (внутренние: обе точки в ОДНОЙ рамке —
// прямая оптика УТР1—УТР2, луч из порта — они не «дорожки»)
static bool laneInside(const QPainterPath &pp, const QRectF &fr,
                       const QList<QRectF> &frames,
                       const QList<QRectF> &utrRects)
{
    const int n = pp.elementCount();
    // «порт» — x края УТР (±34) на высоте порта (у мини PortY 44,
    // у полной 360 — берём всю вертикаль УТР ±8)
    auto nearPort = [&utrRects](const QPointF &pt) -> bool {
        for (const QRectF &u : utrRects) {
            if (pt.y() < u.top() - 8 || pt.y() > u.bottom() + 8)
                continue;
            if (qAbs(pt.x() - u.left()) <= 34.0
                || qAbs(pt.x() - u.right()) <= 34.0)
                return true;
        }
        return false;
    };
    for (int i = 1; i < n; ++i) {
        const QPointF a = pp.elementAt(i - 1), b = pp.elementAt(i);
        if (qAbs(a.y() - b.y()) > 0.5) continue;          // не горизонталь
        if (qAbs(a.x() - b.x()) < 150) continue;          // короткая
        if (a.y() < fr.top() + 130) continue;             // зона портов
        if (a.y() > fr.bottom() + 0.5) continue;
        if (a.x() >= fr.right() || b.x() <= fr.left()) continue;
        bool internal = false;   // обе точки в одной (любой) рамке
        for (const QRectF &o : frames)
            if (o.contains(a) && o.contains(b)) { internal = true; break; }
        if (internal) continue;
        // подход к ПОРТУ (луч из порта / вход в порт) — не дорожка
        if (nearPort(a) || nearPort(b)) continue;
        return true;   // дорожка накрывает рамку
    }
    return false;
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
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-r57"));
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

        // ===== П3а: высота всех рамок ОДИНАКОВА ==================
        bool sameH = !s.frames.isEmpty();
        for (const QRectF &f : s.frames)
            if (qAbs(f.height() - s.frames.first().height()) > 1.0)
                sameH = false;
        snprintf(nm, sizeof(nm),
                 "П3а: %s rows=%d — рамки одной высоты (%.0f)",
                 kind, rows, s.frames.isEmpty() ? 0.0
                                                : s.frames.first().height());
        check(nm, sameH);

        // ===== П3б: рамка по содержимому (запас ≤ 40) ============
        // Низ контента рамки: max(УТР, блоки, АРМ). Рамки ряда
        // ОДИНАКОВЫ по максимуму содержимого РЯДА (замечание:
        // «по содержимому, но одинаковые по высоте») — запас
        // считается от максимума ряда: группируем рамки по полосе
        // (перекрытие по Y ± 40 = один ряд)
        int over = 0;
        QList<qreal> relBot;   // низ контента ОТНОСИТЕЛЬНО top рамки
        for (const QRectF &fr : s.frames) {
            qreal bot = 0;
            for (const QRectF &u : s.utrRects)
                if (fr.left() - 10 <= u.left() && u.right() <= fr.right() + 10
                    && u.top() >= fr.top() - 6 && u.top() < fr.top() + 120)
                    bot = qMax(bot, u.bottom() - fr.top());
            for (const QRectF &b : s.blocks)
                if (b.left() >= fr.left() - 6 && b.right() <= fr.right() + 6
                    && b.top() > fr.top() && b.top() < fr.bottom())
                    bot = qMax(bot, b.bottom() - fr.top());
            if (s.armBox.isValid() && s.armBox.left() >= fr.left() - 6
                && s.armBox.right() <= fr.right() + 6
                && s.armBox.top() > fr.top() && s.armBox.top() < fr.bottom())
                bot = qMax(bot, s.armBox.bottom() - fr.top());
            relBot << bot;
        }
        // рамки ОДИНАКОВЫ во всём виде → высота = максимум контента
        // вида (+ паддинг): запас КАЖДОЙ рамки от МАКСИМУМА ≤ 40
        // (у объектов с коротким контентом — станции: только УТР —
        // пустота внизу неизбежна при равной высоте, это не дефект)
        qreal allMax = 0;
        for (qreal b : relBot) allMax = qMax(allMax, b);
        for (int i = 0; i < relBot.size(); ++i)
            if (s.frames[i].height() - allMax > 40.0) ++over;
        snprintf(nm, sizeof(nm),
                 "П3б: %s rows=%d — рамка по содержимому (запас≤40)",
                 kind, rows);
        check(nm, over == 0);

        // ===== П3в: дорожки НЕ проходят по рамкам ================
        int lanes = 0;
        for (const auto &f : s.fibers)
            for (const QRectF &fr : s.frames)
                if (laneInside(f.first, fr, s.frames, s.utrRects))
                    ++lanes;
        snprintf(nm, sizeof(nm),
                 "П3в: %s rows=%d — дорожки ВОЛС вне рамок", kind, rows);
        check(nm, lanes == 0);

        // ===== П3г: ВОЛС входит в рамку ≤2 раз (инвариант Р56) ==
        int worst = 0;
        for (const auto &f : s.fibers)
            for (const QRectF &fr : s.frames)
                worst = qMax(worst, enters(f.first, fr));
        snprintf(nm, sizeof(nm),
                 "П3г: %s rows=%d — ВОЛС × Блок станции/С/У ≤2 "
                 "(макс %d)", kind, rows, worst);
        check(nm, worst <= 2);

        // ===== П2: АРМ упрощенной ПОД УТР ========================
        if (mini && !s.armBox.isNull()) {
            // мини-УТР станции с АРМ: модуль, чей центр по X
            // совпадает с центром АРМ ± ширина
            qreal utrCx = -1;
            for (const QRectF &u : s.utrRects)
                if (qAbs((u.left() + u.right()) / 2
                         - s.armBox.center().x()) < 60.0)
                    utrCx = (u.left() + u.right()) / 2;
            snprintf(nm, sizeof(nm),
                     "П2: %s rows=%d — АРМ ПОД УТР (центр совп., "
                     "низ УТР %.0f ≤ верх АРМ %.0f)",
                     kind, rows,
                     utrCx < 0 ? -1.0 : s.armBox.top(),
                     s.armBox.top());
            const bool under = utrCx > 0
                && qAbs(utrCx - s.armBox.center().x()) <= 1.0;
            bool below = false;
            for (const QRectF &u : s.utrRects)
                if (qAbs((u.left() + u.right()) / 2
                         - s.armBox.center().x()) < 60.0
                    && u.bottom() <= s.armBox.top() + 1.0)
                    below = true;
            check(nm, under && below);
        }
    }

    // Снимки Р57
    {
        AppState state;
        state.setScheme(cfg0);
        SchemeView v;
        v.setViewKind(SchemeView::ViewKind::Connections);
        v.rebuild(cfg0, &state);
        render(v, "/home/z/my-project/download/r57_simple.png",
               1600, 1100);
        v.setCompact(true);
        v.rebuild(cfg0, &state);
        render(v, "/home/z/my-project/download/r57_compact.png",
               1600, 900);
        SchemeView v2;
        v2.setViewKind(SchemeView::ViewKind::Mnemo);
        v2.rebuild(cfg0, &state);
        render(v2, "/home/z/my-project/download/r57_full.png",
               1600, 1400);
    }

    if (fails == 0) {
        printf("R57-PROBE: OK\n");
        return 0;
    }
    printf("R57-PROBE: FAILED (%d)\n", fails);
    return 1;
}
