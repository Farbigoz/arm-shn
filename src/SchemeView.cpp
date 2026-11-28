#include "SchemeView.h"
#include "Theme.h"
#include "UtrItem.h"
#include "UtrMiniItem.h"

#include <QGraphicsEllipseItem>
#include <QTimer>
#include <QFontMetricsF>
#include <QGraphicsItemGroup>
#include <QGraphicsLineItem>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
#include <QGraphicsSimpleTextItem>
#include <QMouseEvent>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>
#include <QSet>
#include <QSettings>
#include <QTransform>
#include <QVector>
#include <QWheelEvent>

#include <algorithm>

SchemeView::SchemeView(QWidget *parent)
    : QGraphicsView(parent)
{
    m_scene = new QGraphicsScene(this);
    setScene(m_scene);
    setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    setBackgroundBrush(Theme::Bg);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setResizeAnchor(QGraphicsView::AnchorUnderMouse);
    setDragMode(QGraphicsView::ScrollHandDrag);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setMouseTracking(false);
    connect(m_scene, &QGraphicsScene::selectionChanged,
            this, &SchemeView::onSelectionChanged);
}

void SchemeView::rebuild(const SchemeConfig &cfg, AppState *state)
{
    // После перестройки (любой из раскладок) — вписать схему в окно
    QTimer::singleShot(0, this, [this]() {
        if (m_autoFit)
            fitScene();
    });
    m_cfg = cfg;
    m_state = state;
    m_items.clear();
    m_miniItems.clear();
    m_fiberLinks.clear();    // Раунд 44 (П2): линии ВОЛС пересоздаются
    m_scene->clear();        // удаляет и декор, и УТР
    m_decor.clear();
    m_armItems.clear();
    m_unconfiguredHeader = nullptr;
    m_unconfiguredCount = 0;
    m_unconfiguredY = 0;
    m_armLed = nullptr;
    m_armBox = nullptr;
    m_armFrame = QRectF();
    m_armUtrBottom = 0;
    m_armMiniUtrX = 0;
    m_relayLamps.clear();
    m_hdrDirBox = nullptr;
    m_hdrDirText = nullptr;
    m_hdrCtlBox = nullptr;
    m_hdrCtlText = nullptr;

    // Вид «Схема с подключениями»: своя компактная раскладка,
    // миниатюрные УТР и кольцо ВОЛС (без диагностики каналов)
    if (m_viewKind == ViewKind::Connections) {
        if (cfg.rows == 1)
            rebuildLinear(cfg, true);   // в одну линию — общая раскладка
        else
            rebuildConnections();
        refreshAll();
        updateRelayLamps();
        return;
    }

    // Перегон в одну линию — своя раскладка (блоки схем под УТР)
    if (cfg.rows == 1) {
        rebuildLinear(cfg, false);
        return;
    }

    // --- Раскладка объектов по рядам ----------------------------------------
    // Настраиваемое расположение (файл схемы, поле «layout» у объекта):
    //   * «row» — объект попадает в указанный ряд (с нуля); такие ряды
    //     не используются автоматической раскладкой;
    //   * «x»   — координата левого края в ряду.
    // Объекты без настройки раскладываются автоматически:
    //   * «rows» в файле схемы (1 — перегон в одну линию, 3 — в три ряда
    //     и т.д.) — равномерное распределение по указанному числу рядов
    //     с сохранением порядка объектов;
    //   * иначе — «змейка» с жадным заполнением рядов по MaxRowWidth.
    // Внутри ряда объекты упорядочиваются по x; пересечения
    // устраняются сдвигом вправо (наложения не допускаются).
    const bool compact = m_compact;   // «скрыть подключение» — без блоков
    struct ObjPlan { int idx; qreal width; };
    QList<ObjPlan> plans;
    QSet<int> explicitRows;              // ряды с явно размещёнными объектами
    int maxExplicitRow = -1;
    for (int i = 0; i < cfg.objects.size(); ++i) {
        const SchemeObject &obj = cfg.objects[i];
        ObjPlan p;
        p.idx = i;
        if (compact) {
            // без блоков схем: только УТР в одну линию — компактно
            // и читаемо для оператора
            p.width = UtrItem::W * obj.utrs.size()
                    + CompactUtrGap * qMax(0, obj.utrs.size() - 1);
        } else if (obj.type == SchemeObject::Station) {
            p.width = StationBlocksW + 24 + UtrItem::W;
        } else {
            p.width = UtrItem::W + InnerGap + PointBlocksW + InnerGap
                      + UtrItem::W;
        }
        plans.append(p);
        if (obj.layoutRow >= 0) {
            explicitRows.insert(obj.layoutRow);
            maxExplicitRow = qMax(maxExplicitRow, obj.layoutRow);
        }
    }
    auto objWidth = [&plans](int idx) -> qreal {
        for (const ObjPlan &p : plans)
            if (p.idx == idx) return p.width;
        return 0;
    };

    // Желаемое размещение: ряд → {объект, x}
    struct Placement { int idx; qreal x; };
    QMap<int, QList<Placement>> rowWant;

    // 1) Явно размещённые объекты
    for (int i = 0; i < cfg.objects.size(); ++i) {
        const SchemeObject &obj = cfg.objects[i];
        if (obj.layoutRow < 0)
            continue;
        // без «x» — в конец ряда (после всего, что там уже есть)
        qreal wantX = obj.layoutX >= 0 ? obj.layoutX : 1e9;
        rowWant[obj.layoutRow].append({ i, wantX });
    }

    // 2) Автоматическая раскладка (ряды с явными объектами пропускаются)
    if (cfg.rows > 0) {
        // Заданное число рядов («rows» в файле схемы): объекты делятся
        // на группы подряд (первые ряды получают на один больше),
        // порядок слева направо сохраняется: ряд 0 → ряд 1 → …
        const int nRows = cfg.rows;
        QList<int> autoIdx;
        for (const ObjPlan &p : plans)
            if (cfg.objects[p.idx].layoutRow < 0)
                autoIdx.append(p.idx);
        const int per = autoIdx.size() / nRows;
        const int extra = autoIdx.size() % nRows;
        int i = 0;
        for (int r = 0; r < nRows; ++r) {
            const int cnt = per + (r < extra ? 1 : 0);
            qreal x = MarginL;
            for (int k = 0; k < cnt && i < autoIdx.size(); ++k, ++i) {
                rowWant[r].append({ autoIdx[i], x });
                x += objWidth(autoIdx[i]) + ObjGap;
            }
            maxExplicitRow = qMax(maxExplicitRow, r);
        }
    } else {
        int row = 0;
        qreal x = MarginL;
        for (const ObjPlan &p : plans) {
            if (explicitRows.contains(cfg.objects[p.idx].layoutRow)
                && cfg.objects[p.idx].layoutRow >= 0)
                continue;   // явный объект — уже размещён выше
            while (explicitRows.contains(row)) {
                ++row;
                x = MarginL;
            }
            const bool rowHasContent = rowWant.contains(row)
                                       && !rowWant[row].isEmpty();
            if (rowHasContent && x - MarginL + p.width > qreal(MaxRowWidth)) {
                ++row;
                while (explicitRows.contains(row))
                    ++row;
                x = MarginL;
            }
            rowWant[row].append({ p.idx, x });
            x += p.width + ObjGap;
        }
        maxExplicitRow = qMax(maxExplicitRow,
                              rowWant.isEmpty() ? -1 : rowWant.lastKey());
    }

    // 3) Разрешение пересечений: сортировка по x, сдвиг вправо
    struct RowObj { int idx; qreal x; };
    QList<RowGeom> rows;
    for (int r = 0; r <= maxExplicitRow; ++r) {
        QList<RowObj> items;
        const auto want = rowWant.value(r);
        for (const Placement &pl : want)
            items.append({ pl.idx, pl.x });
        std::sort(items.begin(), items.end(),
                  [](const RowObj &a, const RowObj &b) { return a.x < b.x; });
        qreal prevRight = -1e18;
        for (RowObj &it : items) {
            if (it.x < prevRight + ObjGap)
                it.x = prevRight + ObjGap;
            prevRight = it.x + objWidth(it.idx);
        }
        RowGeom row;
        row.top = TitleH + r * RowAdvance;
        row.right = 0;
        for (const RowObj &it : items) {
            row.objects.append(it.idx);
            row.wantX.append(it.x);
            row.right = qMax(row.right, it.x + objWidth(it.idx));
        }
        rows.append(row);
    }
    // Дорожки ВОЛС — динамические, задаются после рисования объектов
    // (см. ниже: по фактической высоте колонн блоков)

    // Геометрия каждого объекта — по финальным координатам ряда
    QVector<ObjectGeom> geoms;
    geoms.resize(cfg.objects.size());
    for (int r = 0; r < rows.size(); ++r) {
        const RowGeom &row = rows[r];
        for (int k = 0; k < row.objects.size(); ++k) {
            const int oi = row.objects[k];
            const SchemeObject &obj = cfg.objects[oi];
            ObjectGeom &g = geoms[oi];
            g.x = row.wantX.value(k);
            g.row = r;
            g.arm = obj.type == SchemeObject::Station && obj.arm;
            if (compact) {
                // Скрытое подключение: УТР подряд в одну линию, без блоков
                // Раунд 41: +30 — вылет квадрата порта ВОЛС за последний
                // УТР (boundingRect −30..W+30) — рамка содержит порты
                g.width = UtrItem::W * obj.utrs.size()
                        + CompactUtrGap * qMax(0, obj.utrs.size() - 1)
                        + 30.0;
                for (int u = 0; u < obj.utrs.size(); ++u)
                    g.utrX << g.x + u * (UtrItem::W + CompactUtrGap);
            } else if (obj.type == SchemeObject::Station) {
                g.width = StationBlocksW + 24 + UtrItem::W + 30.0;
                // у станции с АРМ блоки слева, у правой — справа
                g.blocksLeft = g.arm;
                g.utrX << (g.blocksLeft ? g.x + StationBlocksW + 24 : g.x);
            } else {
                g.width = UtrItem::W + InnerGap + PointBlocksW + InnerGap
                          + UtrItem::W + 30.0;
                g.utrX << g.x
                       << g.x + UtrItem::W + InnerGap + PointBlocksW + InnerGap;
            }
        }
    }
    const qreal maxRight = [&rows]() {
        qreal m = MarginL;
        for (const RowGeom &r : rows) m = qMax(m, r.right);
        return m;
    }();
    const qreal sceneRight = maxRight + MarginR;
    const qreal sceneW = sceneRight + 40;

    // Заголовок перегона
    auto *title = m_scene->addSimpleText(cfg.name, Theme::fontTitle());
    title->setBrush(Theme::Text);
    title->setPos(MarginL, 20);
    drawPeregonHeader(QPointF(title->sceneBoundingRect().right() + 60, 16));

    // --- Объекты ---------------------------------------------------------------
    // Раунд 39: высота колонн блоков теперь минимальная по содержимому —
    // дорожки ВОЛС ряда рассчитываются ПОСЛЕ рисования, по фактическому
    // низу блоков (ниже на 40..70 пкс)
    QVector<qreal> rowColH(rows.size(), 0);
    for (int r = 0; r < rows.size(); ++r)
        for (int oi : rows[r].objects)
            rowColH[r] = qMax(rowColH[r],
                drawStationOrPoint(cfg.objects[oi], geoms[oi], rows[r].top));

    // дорожки ВОЛС: ниже колонн блоков (BlocksTopOff + colH + зазоры);
    // без блоков (скрыто подключение) — прежние фиксированные offsets
    for (int r = 0; r < rows.size(); ++r) {
        const qreal blocksBot = rows[r].top + BlocksTopOff + rowColH[r];
        RowGeom &rg = rows[r];
        // Раунд 57 (П3): дорожки — НИЖЕ рамок (LaneOff 730 >
        // FrameH 584 + 40): линии идут свободным полем между
        // рядами, НЕ по блокам станций/С/У
        rg.laneY = qMax(rg.top + LaneOff, blocksBot + 40);
        rg.wrapY = rg.laneY + WrapOff - LaneOff;
        rg.bottomY = qMax(rg.top + BottomOff, blocksBot + 110);
    }

    // Пунктирные рамки: станции и сигнальные установки выделены для
    // наглядности (внутри рамки — УТР и кубики внутренних схем)
    for (int r = 0; r < rows.size(); ++r) {
        for (int oi : rows[r].objects) {
            const ObjectGeom &g = geoms[oi];
            const QRectF rc(g.x - FramePad, rows[r].top - 2,
                           g.width + 2 * FramePad, FrameH);
            QPainterPath fp;
            fp.addRoundedRect(rc, 12, 12);
            auto *frame = new QGraphicsPathItem(fp);
            frame->setPen(QPen(Theme::Line, 1.3, Qt::DashLine));
            frame->setBrush(Qt::NoBrush);
            frame->setZValue(0);
            m_scene->addItem(frame);
            m_decor << frame;
        }
    }

    // --- Цепочка ВОЛС ----------------------------------------------------------
    // Порядок узлов: по рядам, внутри ряда — по объектам и УТР.
    QList<Node> chain;
    for (int r = 0; r < rows.size(); ++r)
        for (int oi : rows[r].objects) {
            const ObjectGeom &g = geoms[oi];
            for (int k = 0; k < g.utrX.size(); ++k) {
                Node n;
                n.item = m_items.value(cfg.objects[oi].utrs[k].module,
                                       nullptr);
                n.x = g.utrX[k];
                n.y = rows[r].top + UtrOff;
                n.row = r;
                n.objIdx = oi;
                chain.append(n);
            }
        }

    const QPen fiberPen(Theme::Fiber, 3.0, Qt::SolidLine, Qt::RoundCap,
                        Qt::RoundJoin);
    const QPen directPen(Theme::Fiber, 3.0, Qt::DashLine, Qt::RoundCap,
                         Qt::RoundJoin);

    // Кросс на линии порта 2 станции с АРМ — точка подключения
    // пассивного оптического ответвителя: центр кросса (для отвода) и
    // верх колонны в свободной зоне (Раунд 40: колонна — под дорожкой
    // ряда, не на линии порта)
    QPointF armCross;
    qreal armColTop = 0;

    auto addFiber = [this](const QPainterPath &pp, const QPen &pen,
                           const QString &tip,
                           const QPair<int, int> &ends) {
        auto *it = new QGraphicsPathItem(pp);
        it->setPen(pen);
        it->setZValue(2);
        it->setToolTip(tip);
        m_scene->addItem(it);
        m_decor << it;
        // Раунд 44 (П2): концы; Раунд 45: норма цвета/подсказки —
        // диагностика возвращается к ней, когда порт оживает
        FiberLink link;
        link.item = it;
        link.moduleA = ends.first;
        link.moduleB = ends.second;
        link.baseColor = pen.color();
        link.baseTip = tip;
        m_fiberLinks.append(link);
    };
    auto nodeLabel = [&cfg](const Node &n) -> QString {
        for (const SchemeObject &o : cfg.objects)
            for (const UtrDesc &u : o.utrs)
                if (u.module == n.item->module())
                    return QStringLiteral("%1 — %2").arg(o.name, u.label);
        return QStringLiteral("УТР %1").arg(n.item->module());
    };

    for (int i = 0; i + 1 < chain.size(); ++i) {
        const Node &a = chain[i];
        const Node &b = chain[i + 1];
        const qreal pa = a.y + UtrItem::PortY;
        const qreal pb = b.y + UtrItem::PortY;
        const QString tip = QStringLiteral("ВОЛС: %1 (ВОЛС 2) → %2 (ВОЛС 1)")
                                .arg(nodeLabel(a), nodeLabel(b));

        if (a.objIdx == b.objIdx) {
            // Соседние УТР внутри одной сигнальной установки — прямая
            // оптика ОДНОЙ ЛИНИЕЙ (Раунд 54 (П3): «Подключение УТР на
            // С/У друг с другом сделай ВОЛС прямое соединение одной
            // линией, так же ничто не мешает соединить» — и в полной
            // мнемосхеме). Линия порт 2 → порт 1 проходит сквозь
            // колонку блоков схем — ровно 2 пересечения с блоком
            // (вход и выход), общее правило Раунда 54 (П4) соблюдено
            QPainterPath pp;
            pp.moveTo(a.x + UtrItem::W + 7, pa);
            pp.lineTo(b.x - 7, pa);
            addFiber(pp, fiberPen, tip,
                     qMakePair(a.item->module(), b.item->module()));
            auto *lbl = m_scene->addSimpleText(
                QStringLiteral("прямая оптика"), Theme::fontTiny());
            lbl->setBrush(Theme::Fiber.darker(140));
            lbl->setPos((a.x + UtrItem::W + b.x) / 2
                            - lbl->boundingRect().width() / 2,
                        pa - 16);
            m_decor << lbl;
        } else if (a.row == b.row && qAbs(pa - pb) < 1.0) {
            // Соседние объекты одного ряда, порты на одной высоте —
            // ПРЯМАЯ линия порт-порт (Раунд 39: вертикали к дорожке
            // ряда вставали в 4-пкс зазор между расширенными
            // прямоугольниками УТР соседей и пересекали модули).
            // Раунд 41 (П2): кроссы — ВНУТРИ контуров объектов:
            // у правого края a (порта 2) и у левого края b (порта 1),
            // над линией — не в зазоре, не друг на друге
            QPainterPath pp;
            pp.moveTo(a.x + UtrItem::W + 7, pa);
            pp.lineTo(b.x - 7, pb);
            addFiber(pp, fiberPen, tip,
                     qMakePair(a.item->module(), b.item->module()));
            // Раунд 44 (П4): кросс О/В — МУФТА НА ЛИНИИ (ВОЛС
            // заходит в кросс и выходит из него): центр кросса —
            // ТОЧНО на сегменте линии между портами. Кросс a — у
            // правой границы рамы a, кросс b — у левой границы рамы
            // b; если сегмент короткий и кроссы сливаются — ОДИН
            // кросс в зазоре между контурами
            const ObjectGeom &ga = geoms[a.objIdx];
            const ObjectGeom &gb = geoms[b.objIdx];
            {
                const qreal segL = a.x + UtrItem::W + 7;
                const qreal segR = b.x - 7;
                const qreal pad = CrossW / 2 + 2;
                qreal cA = ga.x + ga.width + FramePad - CrossW / 2 + 4;
                qreal cB = gb.x - FramePad + CrossW / 2 - 4;
                cA = qBound(segL + pad, cA, qMax(segL + pad, segR - pad));
                cB = qBound(segL + pad, cB, qMax(segL + pad, segR - pad));
                if (qAbs(cA - cB) < CrossW + 4) {
                    // стык рамок: один кросс посередине зазора
                    const qreal cM = (cA + cB) / 2;
                    m_decor << drawCrossBox(QStringLiteral("О/В"),
                                             QPointF(cM, pa));
                } else {
                    m_decor << drawCrossBox(QStringLiteral("О/В"),
                                             QPointF(cA, pa));
                    m_decor << drawCrossBox(QStringLiteral("О/В"),
                                             QPointF(cB, pb));
                }
            }
            // Станция с АРМ: пассивный ответвитель подключается к
            // О/В кроссу СВОЕЙ линии порта 2 (Раунд 41 (П2): кросс —
            // в контуре станции, соединение с оптикой видно). Колонна
            // АРМ — в свободной зоне под дорожкой ряда
            // Раунд 42 (П4): отвод ответвителя — ОТ ОПТИКИ: точка
            // НА ЛИНИИ порта 2 Ст. Новой → УТР1 С/У №10 (не от
            // кросса): вертикаль вниз в зазоре между объектами
            if (cfg.objects[a.objIdx].arm) {
                // Раунд 53 (П1): точка отвода — НА ЛИНИИ порта 2.
                // Раунд 56 (П2): «не скрывай подключения за УТР» —
                // точка в ЗАЗОРЕ за станцией (правее края УТР +30,
                // вне прямоугольника модуля): отвод виден от линии
                // до блока, не перекрыт УТР
                m_armUtrBottom = rows[a.row].top + UtrOff + UtrItem::H;
                const qreal utrEdge = a.x + UtrItem::W;
                const qreal tapX = qMax(utrEdge + 30.0,
                                        (a.x + UtrItem::W + b.x) / 2);
                armCross = QPointF(tapX, pa);
                armColTop = qMax(armColTop,
                                 rows[a.row].top + UtrOff
                                 + UtrItem::H + 10.0);
            }
        } else if (a.row == b.row) {
            // Соседние объекты одного ряда с портами на РАЗНОЙ высоте
            // (у станции с АРМ порты на другой высоте — редко): спуск
            // к дорожке по вертикали вне расширенного boundingRect
            const qreal laneY = rows[a.row].laneY;
            const qreal axOut = a.x + UtrItem::W + 40;
            // Раунд 56 (П3): вертикаль входа — ЛЕВЕЕ рамки b
            // (b.x − W − 24 − 8 − 6): путь входит в рамку у порта
            // ОДИН раз (b.x−40 стоял внутри рамки — 3 входа)
            const ObjectGeom &gb1 = geoms[b.objIdx];
            const qreal bxOut = gb1.x - FramePad - 6.0;
            QPainterPath pp;
            pp.moveTo(a.x + UtrItem::W + 7, pa);
            pp.lineTo(axOut, pa);
            pp.lineTo(axOut, laneY);
            pp.lineTo(bxOut, laneY);
            pp.lineTo(bxOut, pb);
            pp.lineTo(b.x - 7, pb);
            addFiber(pp, fiberPen, tip,
                     qMakePair(a.item->module(), b.item->module()));
            // Раунд 44 (П4): кроссы — НА СЕГМЕНТАХ линии:
            // a — на горизонтали pa (кламп в [a.x+W+7 .. axOut]);
            // b — НА ВЕРТИКАЛИ bxOut при y=pb (у порта b, вход)
            {
                const ObjectGeom &ga = geoms[a.objIdx];
                const qreal pad = CrossW / 2 + 2;
                const qreal segL = a.x + UtrItem::W + 7;
                qreal cA = ga.x + ga.width + FramePad - CrossW / 2 + 4;
                cA = qBound(segL + pad, cA, qMax(segL + pad, axOut - pad));
                m_decor << drawCrossBox(QStringLiteral("О/В"),
                                         QPointF(cA, pa));
            }
            m_decor << drawCrossBox(QStringLiteral("О/В"),
                                     QPointF(bxOut, pb));
            // Станция с АРМ: мини-блок — под УТР станции
            // (Раунд 53 (П1)); отвод — от линии порта 2.
            // Раунд 56 (П2): точка — ВНЕ УТР (за краем +30)
            if (cfg.objects[a.objIdx].arm) {
                m_armUtrBottom = rows[a.row].top + UtrOff + UtrItem::H;
                armCross = QPointF(a.x + UtrItem::W + 30.0, pa);
                armColTop = qMax(armColTop,
                                 rows[a.row].top + UtrOff
                                 + UtrItem::H + 10.0);
            }
        } else {
            // Переход на следующий ряд — «змейка» через межрядное поле
            const qreal laneY1 = rows[a.row].laneY;
            const qreal wrapY = rows[a.row].wrapY;
            const qreal laneY2 = rows[b.row].laneY;
            // Раунд 39: вертикали — на ±40 от края УТР (вне расширенного
            // boundingRect ±30): линия не пересекает модули УТР
            const qreal axOut = a.x + UtrItem::W + 40;
            // Раунд 56 (П3): вертикаль входа — ЛЕВЕЕ рамки b
            const ObjectGeom &gb2 = geoms[b.objIdx];
            const qreal bxOut = gb2.x - FramePad - 6.0;
            QPainterPath pp;
            pp.moveTo(a.x + UtrItem::W + 7, pa);
            pp.lineTo(axOut, pa);
            pp.lineTo(axOut, laneY1);
            pp.lineTo(sceneRight - 70, laneY1);
            pp.lineTo(sceneRight - 70, wrapY);
            pp.lineTo(bxOut, wrapY);
            pp.lineTo(bxOut, pb);
            pp.lineTo(b.x - 7, pb);
            addFiber(pp, fiberPen, tip,
                     qMakePair(a.item->module(), b.item->module()));
            // Раунд 44 (П4): кроссы — НА СЕГМЕНТАХ линии:
            // a — на горизонтали pa (кламп в [a.x+W+7 .. axOut]);
            // b — на горизонтали ПОДХОДА [bxOut .. b.x-7] у порта b
            // (кламп к рамке b — кросс «у границы контура», не в
            // пустом поле: прежний (bxOut, pb) стоял в левом поле
            // ВНЕ контура при bxOut = b.x−40)
            {
                const ObjectGeom &ga = geoms[a.objIdx];
                const qreal pad = CrossW / 2 + 2;
                const qreal segL = a.x + UtrItem::W + 7;
                qreal cA = ga.x + ga.width + FramePad - CrossW / 2 + 4;
                cA = qBound(segL + pad, cA, qMax(segL + pad, axOut - pad));
                m_decor << drawCrossBox(QStringLiteral("О/В"),
                                         QPointF(cA, pa));
            }
            {
                const ObjectGeom &gb = geoms[b.objIdx];
                const qreal pad = CrossW / 2 + 2;
                // у ПОРТА b, НА ГОРИЗОНТАЛИ подхода; x клампится
                // к [bxOut+pad .. b.x-7-pad] — центр всегда на линии
                const qreal segR = b.x - 7;
                const qreal hi = qMax(bxOut + pad, segR - pad);
                qreal cB = qMin(gb.x - FramePad + CrossW / 2 - 4,
                                qMin(segR - pad, hi));
                cB = qMax(bxOut + pad, cB);
                m_decor << drawCrossBox(QStringLiteral("О/В"),
                                        QPointF(cB, pb));
            }
            // Раунд 53 (П1): станция с АРМ последняя в ряду (переход
            // ряда, rows>=2): мини-блок — под УТР станции; отвод —
            // точка на вертикали спуска (axOut) на высоте порта pa
            if (cfg.objects[a.objIdx].arm) {
                m_armUtrBottom = rows[a.row].top + UtrOff + UtrItem::H;
                armCross = QPointF(axOut, pa);
                armColTop = qMax(armColTop,
                                 rows[a.row].top + UtrOff
                                 + UtrItem::H + 10.0);
            }
        }
    }

    // Замыкающая линия: последняя станция (ВОЛС 2) → первая (ВОЛС 1).
    // Отдельная линия ВОЛС между станциями, минуя сигнальные установки.
    if (chain.size() >= 2) {
        const Node &a = chain.last();
        const Node &b = chain.first();
        const qreal pa = a.y + UtrItem::PortY;
        const qreal pb = b.y + UtrItem::PortY;
        const RowGeom &lastRow = rows[a.row];
        const qreal bottomY = lastRow.bottomY;
        // Раунд 55 (П2): «Отдельная линия ВОЛС — пусть выходит прямым
        // ЛУЧОМ из Блока станции, а не за УТР» — прежний маршрут:
        // короткая горизнталь от порта (+40) и ВЕРТИКАЛЬ у УТР вниз
        // до уровня ниже блоков (выход «за УТР», внутри рамки).
        // Теперь: прямая горизонталь НА ВЫСОТЕ ПОРТА от порта 2 через
        // Блок станции (рамку) наружу — до правого поля сцены, спуск
        // уже ЗА схемой. Порты (в полной pa = top+416) НИЖЕ колонн
        // блоков (76..~356) — луч проходит под блоками, не задевая
        // их; пересекает только пунктирную рамку (как любая линия
        // из порта). Число пересечений ВОЛС×блоки не растёт
        const qreal exitX = sceneRight - 30;   // ось спуска — правое поле
        // Раунд 38: подход к первой станции НЕ пересекает колонну блоков
        // («Схема увязки…») — как у С/У обходит «Схему извещения»:
        // горизонтальный участок НИЖЕ блоков (dipY), вертикаль подъёма —
        // СЛЕВА от колонны блоков станции, затем горизонталь на высоте
        // порта над блоками и вход в ВОЛС 1 справа
        const qreal leftX = 8;   // Раунд 39: левое поле = ось подхода
        const qreal apprX = 8;

        QPainterPath pp;
        pp.moveTo(a.x + UtrItem::W + 7, pa);
        // ПРЯМОЙ ЛУЧ из Блока станции: горизонталь на высоте порта
        // через рамку станции до правого поля сцены (Раунд 55 (П2))
        pp.lineTo(exitX, pa);
        pp.lineTo(exitX, bottomY);
        pp.lineTo(leftX, bottomY);
        // Раунд 56 (П3): вход к порту ВОЛС 1 первой станции —
        // СИММЕТРИЧНО выходу: подъём по ЛЕВОМУ ПОЛЮ (x=8, вне всех
        // рамок) до высоты порта pb, затем ПРЯМАЯ горизонталь в
        // порт. Прежний подход (dipY-горизонталь внутри рамки +
        // вертикаль bGapX внутри рамки + горизонталь к порту)
        // давал 3 входа в рамку Ст. Новой. Теперь: 1 вход (луч)
        // + 1 выход из порта = ровно 2
        pp.lineTo(apprX, pb);
        pp.lineTo(b.x - 7, pb);
        addFiber(pp, directPen,
                 QStringLiteral("Отдельная линия ВОЛС: %1 (ВОЛС 2) → %2 "
                                "(ВОЛС 1)").arg(nodeLabel(a), nodeLabel(b)),
                 qMakePair(a.item->module(), b.item->module()));
        // АРМ на ПОСЛЕДНЕЙ станции: её линия порта 2 — замыкающая линия
        // станция — станция; ответвитель АРМ — на ней, у станции
        if (cfg.objects[a.objIdx].arm) {
            m_armUtrBottom = rows[a.row].top + UtrOff + UtrItem::H;
            armCross = QPointF(qMin(a.x + UtrItem::W + 30.0, exitX - 20.0), pa);
            armColTop = qMax(armColTop, rows[a.row].top + UtrOff
                                         + UtrItem::H + 10.0);
        }
        // Раунд 44 (П4): кроссы замыкающей — НА СЕГМЕНТАХ линии:
        // a — на горизонтали pa; b — на горизонтали ПОДХОДА у порта
        // ВОЛС 1 Новой (кламп к рамке, внутри рамки — на линии)
        {
            const ObjectGeom &ga2 = geoms[a.objIdx];
            const qreal pad = CrossW / 2 + 2;
            const qreal segL = a.x + UtrItem::W + 7;
            qreal cA = ga2.x + ga2.width + FramePad - CrossW / 2 + 4;
            cA = qBound(segL + pad, cA, qMax(segL + pad, exitX - pad));
            m_decor << drawCrossBox(QStringLiteral("О/В"),
                                     QPointF(cA, pa));
            const ObjectGeom &gb3 = geoms[b.objIdx];
            qreal cB = gb3.x - FramePad + CrossW / 2 - 4;
            cB = qBound(b.x - 7 - pad, qMin(cB, b.x - 7 - pad),
                        b.x - 7 - pad);
            cB = qMax(apprX + pad, cB);
            m_decor << drawCrossBox(QStringLiteral("О/В"),
                                     QPointF(cB, pb));
        }
        auto *lbl = m_scene->addSimpleText(
            QStringLiteral("Отдельная линия ВОЛС станция — станция"),
            Theme::fontSmall());
        lbl->setBrush(Theme::Fiber.darker(130));
        lbl->setPos((leftX + maxRight) / 2 - lbl->boundingRect().width() / 2,
                    bottomY + 8);
        m_decor << lbl;

        // Колонна АРМ: пассивный ответвитель подключён в линию порта 2
        // станции с АРМ, от оптического кросса этой линии.
        // Раунд 40: колонна — в свободной зоне под дорожкой ряда.
        // Раунд 53 (П1): мини-блок — под УТР станции с АРМ
        // (первый объект цепочки), blockCenterX = центр её УТР
        if (!armCross.isNull()) {
            const SchemeObject &armObj = [&cfg]() {
                for (const SchemeObject &o : cfg.objects)
                    if (o.arm && o.utrs.size())
                        return o;
                return cfg.objects.first();
            }();
            qreal blockX = -1.0;
            for (const RowGeom &rg : rows)
                for (int oi : rg.objects)
                    if (cfg.objects[oi].arm && oi < geoms.size())
                        blockX = geoms[oi].utrX.first() + UtrItem::W / 2.0;
            Q_UNUSED(armObj);
            drawArmColumn(armCross, armColTop, blockX);
        }
    }

    // Легенда — в свободной зоне ПОД замыкающей линией (Раунд 53
    // (П2): прежде «правее последнего ряда» на высоте ряда — при
    // коротком последнем ряду (rows>=4: там одни станции с низкой
    // колонкой) горизонталь и вертикаль замыкающей проходили СКВОЗЬ
    // легенду — «пунктирная ВОЛС проходит через блоки … на последнем
    // ряду», замечание оператора). Теперь — под нижней дорожкой
    // (bottomY + 40), как в упрощенной мнемосхеме: замыкающая
    // всегда выше легенды. На схеме — МИНИМАЛЬНАЯ легенда (главные
    // обозначения), полное описание — в отдельном окне (двойной
    // щелчок или меню «Вид»).
    {
        // легенда — в отдельном окне (меню «Вид → Легенда обозначений…»)
        m_legendRect = QRectF();
    }

    // Обновление данных
    refreshAll();
    updateRelayLamps();

    // Границы сцены: ниже нижней дорожки (bottomY последнего ряда)
    // с запасом под легенду/подписи (Раунд 40: динамически).
    // Раунд 53 (П2): легенда теперь ПОД замыкающей (bottomY+40,
    // высота 202) — запас 150 её не покрывал; нижняя граница —
    // из фактического низа легенды (m_legendRect) + 40
    qreal sceneH = rows.last().bottomY + 150;
    if (!m_legendRect.isNull())
        sceneH = qMax(sceneH, m_legendRect.bottom() + 40);
    m_unconfiguredY = sceneH + 30;
    m_scene->setSceneRect(-40, -10, sceneW, sceneH + 60);
    // Легенда обязана быть В границах сцены: полосы прокрутки не выходят
    // за sceneRect, и торчащая за него легенда при увеличении схемы
    // оказывалась недостижимой — даже прокруткой её было не посмотреть
    // (замечание оператора). Расширяем сцену до полного покрытия легенды.
    if (!m_legendRect.isNull()) {
        const QRectF sr = m_scene->sceneRect();
        const qreal needRight = m_legendRect.right() + 40;
        if (needRight > sr.right())
            m_scene->setSceneRect(sr.left(), sr.top(),
                                 needRight - sr.left(), sr.height());
    }
}

// Увеличить элементы m_decor, добавленные начиная с before (блоки схем
// с лампами реле — дочерние элементы), относительно точки org: блок,
// нарисованный шириной w/k, после масштаба k занимает ширину w
void SchemeView::scaleDecorFrom(int before, const QPointF &org, qreal k)
{
    for (int i = before; i < m_decor.size(); ++i) {
        QGraphicsItem *it = m_decor[i];
        it->setTransformOriginPoint(it->mapFromScene(org));
        it->setScale(k);
    }
}

// --- Мнемосхема полная В ОДНУ ЛИНИЮ (rows = 1) ------------------------------
// Раскладка для просмотра всего перегона на одном экране:
//   * УТР объекта стоят РЯДОМ (без блоков между ними) — сцена узкая,
//     масштаб «по окну» крупнее;
//   * блоки схем объекта («Схема смены направления» с реле Ж/Ч/Н,
//     извещения, увязки) — ПОД УТР объекта;
//   * кольцо ВОЛС — прямая линия на высоте портов; замыкающая линия
//     станция — станция — пунктиром снизу;
//   * блок АРМ — под станцией с АРМ, отвод от замыкающей линии.
void SchemeView::rebuildLinear(const SchemeConfig &cfg, bool mini)
{
    // Карточка УТР: полная (каналы) или мини (упрощённая мнемосхема)
    // мини-УТР в одну линию — крупнее (масштаб k): места по ширине хватает
    constexpr qreal MiniK = 1.5;
    const qreal CW = mini ? UtrMiniItem::W * MiniK : UtrItem::W;
    const qreal CH = mini ? UtrMiniItem::H * MiniK : UtrItem::H;
    const qreal CPortY = mini ? UtrMiniItem::PortY * MiniK : UtrItem::PortY;
    const bool compact = m_compact;          // «скрыть подключение»
    // зазоры: у мини-УТР квадраты портов крупнее (масштаб) — шире
    const qreal Gap = mini ? 60 : 34;        // УТР ↔ УТР внутри объекта
    const qreal OGap = mini ? 40 : 30;       // между рамками объектов
    const qreal Pad = mini ? 22 : 10;        // поле рамки объекта
    constexpr qreal BlockScale = 1.35;       // блоки под УТР — крупнее
    constexpr qreal Top = 64;                // верх рамок
    constexpr qreal NameH = 34;              // строка названия объекта
    constexpr qreal BlockGap = 10;           // зазор между блоками
    const qreal utrTop = Top + NameH;
    const qreal pa = utrTop + CPortY;      // высота портов ВОЛС
    const qreal blocksTop = utrTop + CH + 14;

    auto *title = m_scene->addSimpleText(cfg.name, Theme::fontTitle());
    title->setBrush(Theme::Text);
    title->setPos(MarginL, 14);
    drawPeregonHeader(QPointF(title->sceneBoundingRect().right() + 60, 10));

    struct Obj { int idx; qreal x; qreal w; QList<qreal> utrX; qreal bottom; };
    QList<Obj> objs;
    qreal x = MarginL + 40;                  // слева — место под замыкающую
    for (int i = 0; i < cfg.objects.size(); ++i) {
        const SchemeObject &o = cfg.objects[i];
        Obj ob;
        ob.idx = i;
        ob.x = x;
        const int n = qMax(1, int(o.utrs.size()));
        const qreal cardsW = n * CW + (n - 1) * Gap;
        // рамка не уже названия объекта; УТР — по центру рамки
        const qreal nameW = QFontMetricsF(Theme::fontBig())
                                .horizontalAdvance(o.name) + 8;
        ob.w = qMax(cardsW, nameW);
        const qreal cx0 = x + (ob.w - cardsW) / 2;
        for (int k = 0; k < o.utrs.size(); ++k)
            ob.utrX << cx0 + k * (CW + Gap);
        ob.bottom = utrTop + CH;
        objs << ob;
        x += ob.w + 2 * Pad + OGap;
    }
    const qreal contentRight = x - OGap;

    // Названия, УТР, блоки под УТР
    int armObj = -1;
    for (Obj &ob : objs) {
        const SchemeObject &o = cfg.objects[ob.idx];
        if (o.arm && o.type == SchemeObject::Station)
            armObj = ob.idx;
        auto *t = m_scene->addSimpleText(o.name, Theme::fontBig());
        t->setBrush(o.type == SchemeObject::Station ? Theme::Text : Theme::TextDim);
        t->setPos(ob.x + ob.w / 2 - t->boundingRect().width() / 2, Top + 4);
        t->setZValue(5);
        for (int k = 0; k < o.utrs.size(); ++k) {
            if (mini) {
                auto *item = new UtrMiniItem(o.utrs[k].module, o.utrs[k].label);
                item->setScale(MiniK);
                item->setPos(ob.utrX[k], utrTop);
                item->setZValue(10);
                m_scene->addItem(item);
                m_miniItems.insert(o.utrs[k].module, item);
            } else {
                auto *item = new UtrItem(o.utrs[k].module, o.utrs[k].label, true);
                item->setPos(ob.utrX[k], utrTop);
                item->setZValue(10);
                m_scene->addItem(item);
                m_items.insert(o.utrs[k].module, item);
            }
        }
        if (compact || o.innerBlocks.isEmpty())
            continue;
        // «Схема смены направления» — первой (слева/сверху), остальные — за ней
        QStringList blocks = o.innerBlocks;
        const QString dir = QStringLiteral("Схема смены направления");
        if (blocks.removeAll(dir) > 0)
            blocks.prepend(dir);
        if (o.utrs.size() >= 2 && blocks.size() >= 2) {
            // два УТР — блоки в ряд под ними
            const int nb = blocks.size();
            const qreal bw = (ob.w - (nb - 1) * BlockGap) / nb;
            qreal maxH = 0;
            for (int b = 0; b < nb; ++b) {
                const QPointF org(ob.x + b * (bw + BlockGap), blocksTop);
                const int before = m_decor.size();
                const qreal h = drawInnerBlocks(QStringList(blocks[b]),
                    QRectF(org, QSizeF(bw / BlockScale, 0)), o);
                scaleDecorFrom(before, org, BlockScale);
                maxH = qMax(maxH, h * BlockScale);
            }
            ob.bottom = blocksTop + maxH;
        } else {
            // один УТР (станция) — колонна блоков под ним
            const QPointF org(ob.x, blocksTop);
            const int before = m_decor.size();
            const qreal h = drawInnerBlocks(blocks,
                QRectF(org, QSizeF(ob.w / BlockScale, 0)), o);
            scaleDecorFrom(before, org, BlockScale);
            ob.bottom = blocksTop + h * BlockScale;
        }
    }

    // Блок АРМ — под станцией с АРМ
    QRectF armRect;
    for (const Obj &ob : objs)
        if (ob.idx == armObj) {
            armRect = QRectF(ob.x + ob.w / 2 - qMax(CW, qreal(160)) / 2, ob.bottom + 14,
                             qMax(CW, qreal(160)), ArmBoxHFull);
        }
    qreal rowBottom = utrTop + CH;
    for (const Obj &ob : objs)
        rowBottom = qMax(rowBottom, ob.bottom);
    if (!armRect.isNull())
        rowBottom = qMax(rowBottom, armRect.bottom());
    const qreal frameBottom = rowBottom + 12;

    // Пунктирные рамки объектов — одной высоты
    QRectF lastFrame, firstFrame;
    for (const Obj &ob : objs) {
        const QRectF rc(ob.x - Pad, Top - 2, ob.w + 2 * Pad, frameBottom - Top + 2);
        QPainterPath fp;
        fp.addRoundedRect(rc, 12, 12);
        auto *frame = new QGraphicsPathItem(fp);
        frame->setPen(QPen(Theme::Line, 1.3, Qt::DashLine));
        frame->setZValue(0);
        m_scene->addItem(frame);
        m_decor << frame;
        if (firstFrame.isNull()) firstFrame = rc;
        lastFrame = rc;
        if (ob.idx == armObj)
            m_armFrame = rc;
    }

    // --- Кольцо ВОЛС ------------------------------------------------------------
    struct N { int module; qreal x; QString label; };
    QList<N> chain;
    for (const Obj &ob : objs) {
        const SchemeObject &o = cfg.objects[ob.idx];
        for (int k = 0; k < o.utrs.size(); ++k)
            chain << N{ o.utrs[k].module, ob.utrX[k],
                        QStringLiteral("%1 — %2").arg(o.name, o.utrs[k].label) };
    }
    const QPen fiberPen(Theme::Fiber, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    const QPen directPen(Theme::Fiber, 3.0, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin);
    auto addFiber = [this](const QPainterPath &pp, const QPen &pen,
                           const QString &tip, int a, int b) {
        auto *it = new QGraphicsPathItem(pp);
        it->setPen(pen);
        it->setZValue(2);
        it->setToolTip(tip);
        m_scene->addItem(it);
        m_decor << it;
        FiberLink link;
        link.item = it;
        link.moduleA = a;
        link.moduleB = b;
        link.baseColor = pen.color();
        link.baseTip = tip;
        m_fiberLinks.append(link);
    };
    for (int i = 0; i + 1 < chain.size(); ++i) {
        QPainterPath pp;
        pp.moveTo(chain[i].x + CW + 7, pa);
        pp.lineTo(chain[i + 1].x - 7, pa);
        addFiber(pp, fiberPen,
                 QStringLiteral("ВОЛС: %1 (ВОЛС 2) → %2 (ВОЛС 1)")
                     .arg(chain[i].label, chain[i + 1].label),
                 chain[i].module, chain[i + 1].module);
    }
    // Замыкающая линия: последний УТР (ВОЛС 2) → вниз под схемой → первый (ВОЛС 1)
    const qreal laneY = frameBottom + 34;
    const qreal exitX = lastFrame.right() + 26;
    const qreal enterX = firstFrame.left() - 26;
    if (chain.size() >= 2) {
        const N &a = chain.last();
        const N &b = chain.first();
        QPainterPath pp;
        pp.moveTo(a.x + CW + 7, pa);
        pp.lineTo(exitX, pa);
        pp.lineTo(exitX, laneY);
        pp.lineTo(enterX, laneY);
        pp.lineTo(enterX, pa);
        pp.lineTo(b.x - 7, pa);
        addFiber(pp, directPen,
                 QStringLiteral("Линия ВОЛС станция — станция: %1 (ВОЛС 2) → %2 "
                                "(ВОЛС 1)").arg(a.label, b.label),
                 a.module, b.module);
        auto *lbl = m_scene->addSimpleText(
            QStringLiteral("Линия ВОЛС станция — станция"), Theme::fontNorm());
        lbl->setBrush(Theme::Fiber.darker(140));
        lbl->setPos((enterX + exitX) / 2 - lbl->boundingRect().width() / 2, laneY + 6);
        m_decor << lbl;
    }

    // --- Блок АРМ и отвод от замыкающей линии ----------------------------------
    if (!armRect.isNull() && !chain.isEmpty()) {
        // точка отвода — на замыкающей линии у станции с АРМ: у последнего
        // объекта — на выходе вправо, у первого — на входе слева
        const bool armLast = armObj == objs.last().idx;
        const qreal tapX = armLast ? (lastFrame.right() + exitX) / 2
                                   : (enterX + firstFrame.left()) / 2;
        QPainterPath p;
        p.moveTo(tapX, pa);
        p.lineTo(tapX, armRect.center().y());
        p.lineTo(armLast ? armRect.right() : armRect.left(), armRect.center().y());
        auto *w = new QGraphicsPathItem(p);
        w->setPen(QPen(Theme::ArmWire, 2.5));
        w->setZValue(1);
        w->setToolTip(QStringLiteral(
            "Ответвители АРМ на линии ВОЛС станция — станция"));
        m_scene->addItem(w);
        m_armItems << w;
        auto *tap = new QGraphicsRectItem(tapX - 5, pa - 5, 10, 10);
        tap->setBrush(Theme::ArmWire);
        tap->setPen(QPen(Theme::Bg, 1));
        tap->setZValue(3);
        m_scene->addItem(tap);
        m_armItems << tap;
        auto *box = new QGraphicsRectItem(armRect);
        box->setBrush(Theme::ArmBoxBg);
        box->setPen(QPen(Theme::Ok, 1.6));
        box->setZValue(3);
        box->setToolTip(QStringLiteral(
            "АРМ-ШН\nПодключён: линия ВОЛС станция — станция → оптические "
            "ответвители (по направлению) → медиаконвертеры → АРМ-ШН"));
        m_scene->addItem(box);
        auto *lbl = new QGraphicsSimpleTextItem(QStringLiteral("АРМ-ШН"), box);
        lbl->setFont(Theme::fontBig());
        lbl->setBrush(Theme::Text);
        lbl->setPos(armRect.center().x() - lbl->boundingRect().width() / 2,
                    armRect.top() + 8);
        auto *sub = new QGraphicsSimpleTextItem(QStringLiteral("к линии ВОЛС"), box);
        sub->setFont(Theme::fontSmall());
        sub->setBrush(Theme::TextDim);
        sub->setPos(armRect.center().x() - sub->boundingRect().width() / 2,
                    armRect.top() + 38);
        auto *led = new QGraphicsEllipseItem(armRect.right() - 16, armRect.top() + 6,
                                             11, 11, box);
        led->setBrush(Theme::Muted);
        led->setPen(Qt::NoPen);
        m_armLed = led;
        m_armBox = box;
        m_armItems << box;
    }

    refreshAll();
    updateRelayLamps();

    // Легенда — в отдельном окне (меню «Вид → Легенда обозначений…»):
    // на схеме не рисуется
    m_legendRect = QRectF();
    const qreal sceneW = qMax(exitX + 30, contentRight + 30);
    const qreal sceneH = laneY + 40;
    m_unconfiguredY = sceneH + 30;
    m_scene->setSceneRect(0, 0, sceneW, sceneH);
}

qreal SchemeView::drawStationOrPoint(const SchemeObject &obj,
                                     const SchemeView::ObjectGeom &g,
                                     qreal rowTop)
{
    // Название объекта
    auto *t = m_scene->addSimpleText(obj.name, Theme::fontBig());
    t->setBrush(obj.type == SchemeObject::Station ? Theme::Text
                                                  : Theme::TextDim);
    t->setPos(g.x + g.width / 2 - t->boundingRect().width() / 2,
              rowTop + NameOff);
    t->setZValue(5);

    // УТР
    for (int k = 0; k < obj.utrs.size(); ++k) {
        auto *item = new UtrItem(obj.utrs[k].module, obj.utrs[k].label, true);
        item->setPos(g.utrX[k], rowTop + UtrOff);
        item->setZValue(10);
        m_scene->addItem(item);
        m_items.insert(obj.utrs[k].module, item);
    }

    // Внутренние блоки станционных схем — только когда подключение
    // не скрыто (режим «скрыть подключение» оставляет только УТР).
    // Раунд 39: высота колонны — минимальная по содержимому;
    // возвращаем её для расчёта дорожек ВОЛС (динамические offsets)
    qreal colH = 0;
    if (!m_compact) {
        if (obj.type == SchemeObject::Station) {
            const QRectF rc(g.blocksLeft ? g.x : g.x + UtrItem::W + 24,
                            rowTop + BlocksTopOff, StationBlocksW, 0);
            colH = drawInnerBlocks(obj.innerBlocks, rc, obj);
        } else {
            const QRectF rc(g.utrX[0] + UtrItem::W + InnerGap,
                            rowTop + BlocksTopOff, PointBlocksW, 0);
            colH = drawInnerBlocks(obj.innerBlocks, rc, obj);
        }
    }
    return colH;
}

qreal SchemeView::drawInnerBlocks(const QStringList &blocks,
                                 const QRectF &rc, const SchemeObject &obj)
{
    // Колонна внутренних блоков станционных схем («Схема смены направления»
    // и пр.) между УТР сигнальной точки / сбоку от УТР станции.
    // Текст блока НЕ обрезается (замечание оператора «Схема …вления»):
    // подпись в две строки, слишком длинная сворачивается, но не исчезает.
    // Раунд 43 (П3): высота КАЖДОГО блока — по ЕГО тексту/содержимому
    // («Схемы извещения» — 8 + строки*16 + 8, «Схема смены направле-
    // ния» с реле — строки*16 + 124): блок извещения без пустого
    // пространства внизу (Раунд 40 выравнивал по максимуму колонны):
    //   блок без реле:      8 + строки*16 + 8
    //   блок с реле Н/Ж:    8 + строки*16 + 12 + 2*(лампа 30 + подпись 14
    //                        + зазор 8) — реле с подписями ПОЛНОСТЬЮ внутри
    const QFontMetrics fm(Theme::fontSmall());
    // Раунд 42 (П3): реле — ТОЛЬКО на С/У (на станциях НЕ добавлять:
    // убрано из Раунда 41 — по замечанию оператора). Цепей Н/ОН и
    // К/ОК «Схемы смены направления» у станции нет — блок станции
    // без реле, высота по содержимому (как было до Раунда 41)
    const bool anyRelay = obj.type == SchemeObject::SignalPoint
                          && !obj.utrs.isEmpty();
    auto blockHeight = [&fm, &rc, anyRelay](const QString &text, bool relay) -> double {
        // строки названия по ширине блока (те же правила переноса)
        const int maxW = int(rc.width()) - 10;
        int lines = 1;
        QString line;
        for (const QString &w : text.split(QLatin1Char(' '))) {
            // Раунд 41 (П4): probe — как в отрисовке (line + ' ' + слово):
            // прежний line+' ' без слова занижал число строк — блок был
            // ниже фактических подписей каналов (К/ОК за границей)
            const QString probe = line.isEmpty()
                ? w : line + QLatin1Char(' ') + w;
            if (fm.horizontalAdvance(probe) <= maxW || line.isEmpty())
                line = probe;
            else {
                ++lines;
                line = w;
            }
        }
        // Раунд 55 (П3): «Блоки Станции/С/У сделай компактнее по
        // высоте» — строка 14 (было 16), паддинги 6 (было 8):
        // блок без реле 6+строки*14+6
        if (!relay)
            return 6.0 + lines * 14.0 + 6.0;
        // релейный: 6 + строки*14 + 10 + реле1(лампа 26+подпись 11) +
        // 6 + реле2(26+11) + 6 = 14*строк + 100 (для 2 строк — 128;
        // прежде 16*строк+124 = 156)
        return lines * 14.0 + 100.0;
    };
    // Раунд 43 (П3): высота каждого блока — своя (по тексту),
    // колонна — сумма высот + зазоры
    double columnH = 0.0;
    for (int i = 0; i < blocks.size(); ++i) {
        const bool relayB = blocks[i]
                            == QStringLiteral("Схема смены направления")
                            && anyRelay;
        columnH += blockHeight(blocks[i], relayB);
        if (i) columnH += 8.0;   // зазор между блоками (Р55: 12→8)
    }
    qreal byTop = rc.top();   // верх текущего блока колонны
    for (int i = 0; i < blocks.size(); ++i) {
        const bool relayB = blocks[i] == QStringLiteral("Схема смены направления")
                            && anyRelay;
        const double h = blockHeight(blocks[i], relayB);
        const QRectF r(rc.left(), byTop, rc.width(), h);
        byTop += h + 8.0;   // следующий блок ниже (+ зазор, Р55: 12→8)
        auto *box = new QGraphicsRectItem(r);
        box->setBrush(Theme::BlockBg);
        box->setPen(QPen(Theme::Frame, 1));
        box->setZValue(2);
        box->setToolTip(blocks[i]);
        m_scene->addItem(box);
        m_decor << box;
        // Название блока: разбивка на слова по ширине блока — каждая
        // строка не шире прямоугольника, текст всегда читается целиком
        auto *lbl = new QGraphicsSimpleTextItem(box);
        lbl->setFont(Theme::fontSmall());
        lbl->setBrush(Theme::TextDim);
        {
            const int maxW = int(r.width()) - 10;
            QString line, text;
            const QStringList words = blocks[i].split(QLatin1Char(' '));
            for (const QString &w : words) {
                const QString probe = line.isEmpty() ? w : line + QLatin1Char(' ') + w;
                if (fm.horizontalAdvance(probe) <= maxW || line.isEmpty()) {
                    line = probe;
                } else {
                    if (!text.isEmpty())
                        text += QLatin1Char('\n');
                    text += line;
                    line = w;
                }
            }
            if (!text.isEmpty())
                text += QLatin1Char('\n');
            text += line;
            lbl->setText(text);
        }
        // У блока с реле Н/Ж («Схема смены направления» на С/У) подпись
        // прижимается к верху — ниже размещаются два реле с подписями
        // каналов (замечание оператора: реле наложились на название).
        const bool hasRelay = blocks[i] == QStringLiteral("Схема смены направления")
                              && anyRelay;
        {
            const QRectF br = lbl->boundingRect();
            lbl->setPos(r.center().x() - br.width() / 2,
                        hasRelay ? r.top() + 6
                                 : r.top() + qMax(6.0, (h - br.height()) / 2.0));
        }
        lbl->setZValue(3);
        // «Схема смены направления» (С/У): реле Н и Ж — состояние каналов
        // Н/ОН и К/ОК из диагностики этой установки. Реле — только
        // на сигнальных установках, В ОБОИХ видах мнемосхемы (Раунд 38:
        // в упрощенной — так же, как в полной); у станции цепей Н/ОН
        // и К/ОК этого блока нет — блок без реле.
        // Реле Н/Ж располагаются СРАЗУ ПОД названием блока (Раунды 37–38:
        // сначала наезжали на текст, потом улетали в низ блока).
        // Раунд 47 (П2): блоки поменяны местами — реле Ж (К/ОК) теперь
        // ВВЕРХУ, пара направлений Ч/Н (Н/ОН) — под ним.
        // Раунд 47 (П3): реле Ж читает УТР2 каждой С/У (чётный индекс
        // цепочки, второй УТР установки), направление — по-прежнему
        // УТР1 (первый). Состояние Ж: recv_pos_i_lo → под током.
        if (blocks[i] == QStringLiteral("Схема смены направления")
            && anyRelay) {
            const int utr1 = obj.utrs.first().module;
            const int utr2 = obj.utrs.size() > 1
                             ? obj.utrs.at(1).module
                             : obj.utrs.first().module;
            // Раунд 42 (П1): вместо реле Н — ДВА КРУГА направления
            // РЯДОМ: «Ч» (чётное, жёлтый) и «Н» (нечётное, зелёный);
            // активен ОДИН (Н/ОН/STATE: tran_* → Ч, recv_* → Н),
            // второй — серый. Раунд 42 (П2): реле Ж (К/ОК) — под
            // ними: зелёный при pos_i_lo (STATE 3/9 нечётного индекса
            // УТР), красный при любом другом, серый — нет данных.
            // Раскладка: 8 + строки*16 + 12 — пара Ч/Н (круги 30
            // рядом, +подпись 14), +44 — реле Ж (30+14) — единая
            // высота блока 16*строк+124 сохранена
            const int lines = lbl->text().count(QLatin1Char('\n')) + 1;
            // Раунд 55 (П3): компактнее — строка 14, зазор 10
            const qreal relayTop = r.top() + 6.0 + lines * 14.0 + 10.0;
            auto drawRelay = [&](const QString &letter, int channel,
                                 RelayKind kind, qreal x, qreal y,
                                 int module) {
                RelayLamp rl;
                rl.box = box;
                rl.utrModule = module;
                rl.channel = channel;
                rl.kind = kind;
                // Раунд 47 (П3): К/ОК читает ВТОРОЙ УТР установки
                // (чётный индекс цепочки — УТР2 каждой С/У), а не
                // УТР1, как раньше (Раунд 42 брал нечётный).
                rl.oddIndex = (kind == KindDir);
                // лампа реле: круг с буквой
                rl.lamp = new QGraphicsEllipseItem(x, y, 26, 26, box);
                rl.lamp->setPen(QPen(Theme::Frame, 1.2));
                rl.lamp->setBrush(Theme::Muted);
                rl.lamp->setZValue(4);
                rl.txt = new QGraphicsSimpleTextItem(letter, rl.lamp);
                rl.txt->setFont(Theme::fontSmall());
                rl.txt->setBrush(Theme::TextDark);
                rl.txt->setPos(rl.lamp->boundingRect().center().x()
                               - rl.txt->boundingRect().width() / 2,
                               rl.lamp->boundingRect().center().y()
                               - rl.txt->boundingRect().height() / 2);
                rl.txt->setZValue(5);
                m_relayLamps << rl;
            };
            // Раунд 47 (П2): Ж (К/ОК) — ВВЕРХУ, пара Ч/Н (Н/ОН) — НИЖЕ.
            // Реле Ж — полярность К/ОК, источник — УТР2 (П3)
            {
                drawRelay(QStringLiteral("Ж"), utr::ChKOk, KindPol,
                          r.center().x() - 13.0, relayTop, utr2);
                auto *sub = new QGraphicsSimpleTextItem(
                    QStringLiteral("К/ОК"), box);
                sub->setFont(Theme::fontTiny());
                sub->setBrush(Theme::TextDim);
                sub->setPos(r.center().x() - sub->boundingRect().width() / 2,
                            relayTop + 28);
                sub->setZValue(4);
            }
            // Два круга направления Ч/Н — РЯДОМ по горизонтали
            // (круги 30 + зазор 12 между ними, центрированы в блоке)
            {
                const qreal pairW = 26.0 * 2 + 10.0;
                const qreal chX = r.center().x() - pairW / 2;
                const qreal dirTop = relayTop + 38.0;
                drawRelay(QStringLiteral("Ч"), utr::ChNOn, KindDir,
                          chX, dirTop, utr1);
                drawRelay(QStringLiteral("Н"), utr::ChNOn, KindDir,
                          chX + 26.0 + 10.0, dirTop, utr1);
                // общая подпись «Н/ОН» под парой
                auto *sub = new QGraphicsSimpleTextItem(
                    QStringLiteral("Н/ОН"), box);
                sub->setFont(Theme::fontTiny());
                sub->setBrush(Theme::TextDim);
                sub->setPos(r.center().x() - sub->boundingRect().width() / 2,
                            dirTop + 28);
                sub->setZValue(4);
            }
        }
    }
    // Сразу применяем текущие данные
    updateRelayLamps();
    return columnH;
}

QGraphicsItem *SchemeView::drawCrossBox(const QString &label,
                                          const QPointF &center)
{
    // Раунд 50 (П1): кроссы О/В ВРЕМЕННО СКРЫТЫ (замечание
    // оператора: плохо видно соединение ВОЛС между станцией и С/У,
    // между двумя С/У — кроссы стояли на линиях). Все вызовы
    // идут через эту функцию: вернуть отрисовку — убрать возврат.
    Q_UNUSED(label); Q_UNUSED(center);
    return nullptr;
}

void SchemeView::drawArmColumn(const QPointF &crossCenter,
                                qreal colTop, qreal blockCenterX)
{
    // Пассивный оптический ответвитель → медиаконвертер → АРМ-ШН.
    // Раунд 42 (П4): ответвитель подключён В ОПТИКУ — точка отвода
    // НА ЛИНИИ ВОЛС порта 2 Ст. Новой → УТР1 С/У №10.
    // Раунд 52 (П1) (упрощенная) / Раунд 53 (П1) (полная — «АРМ
    // подключи к оптике в пределах станции. В Мнемосхема полная
    // отображение АРМ сделай такое же»): колонна из трёх блоков
    // (168×46..54) вне схемы заменена МИНИ-блоком АРМ ВНУТРИ
    // пунктирной рамки станции, ПОД её УТР; ответвитель и
    // медиаконвертер НЕ рисуются — каскад в подсказке блока.
    // Раунд 55 (П1): «сделай АРМ шириной с УТР и повыше, текст
    // внутри больше. Сейчас похоже, что он не подключен» — блок
    // стал крупным: упрощенная 100×150 (как мини-УТР × 1.5),
    // полная 200×66 (УТР прижат к рамке, дорожки ниже). Текст
    // «АРМ-ШН» — fontBig, отвод ВОЛС — линия 2.5 пкс от точки на
    // оптике к блоку (виден явно).
    // Геометрия: crossCenter — ТОЧКА ОТВОДА на линии ВОЛС; colTop —
    // ВЕРХ блока; blockCenterX — X центра блока (полная: под УТР
    // станции; −1 — по точке отвода, упрощенная)
    // Раунд 57 (П2): blockCenterX > 0 — полная схема (центр УТР);
    // −2 — упрощенная, ПОД мини-УТР (центр = m_armMiniUtrX);
    // −1 — упрощенная, по точке отвода
    const bool full = blockCenterX > 0;
    const bool miniUnderUtr = qAbs(blockCenterX + 2.0) < 0.5;
    const qreal armW = full ? ArmBoxWFull : ArmBoxWMini;
    const qreal armH = full ? ArmBoxHFull : ArmBoxHMini;
    const qreal cx = crossCenter.x();
    const qreal byTop = colTop;
    // X центра блока: полная схема — под УТР станции (blockCenterX),
    // упрощенная — по точке отвода (зазор у блока). Раунд 55 (П1):
    // блок стал 100×150 — клампим центр, чтобы блок ОСТАЛСЯ внутри
    // рамки станции (при узком зазоре между объектами точка отвода
    // у самого края станции и блок без клампа вылезал за рамку)
    qreal bxCenter = blockCenterX > 0 ? blockCenterX : cx;
    if (miniUnderUtr)
        bxCenter = m_armMiniUtrX > 0 ? m_armMiniUtrX : cx;
    if (blockCenterX < 0 && m_armFrame.isValid()) {
        bxCenter = qBound(m_armFrame.left() + armW / 2 + 4.0,
                          bxCenter,
                          m_armFrame.right() - armW / 2 - 4.0);
    }
    const QRectF r(bxCenter - armW / 2, byTop, armW, armH);

    // Раунд 56 (П2): «Подключение АРМ должно быть видно, ВОЛС от
    // него до места подключения, не скрывай подключения за УТР» —
    // отвод НЕ проходит сквозь модуль УТР. Точка отвода — НА ЛИНИИ
    // ВОЛС (видимый квадрат). Далее путь идёт по СВОБОДНОЙ ЗОНЕ:
    // вертикаль от точки вниз НЕ глубже НИЗА УТР (utrBottom),
    // горизонталь к блоку ВНИЗУ (y = top блока − 16, под УТР),
    // короткий подъём к верху блока. Полная схема: УТР прижат к
    // рамке (низ = colTop−10), зона под УТР узкая — путь от точки
    // сразу в зону под УТР и к блоку; упрощенная: мини-УТР
    // заканчивается на rowTop+140, блок на rowTop+156 — зона
    // между ними свободна.
    // utrBottom — низ модуля УТР станции (по m_armUtrBottom из
    // раскладки; по умолчанию — верх блока + 0: путь только снизу)
    const qreal tapY = crossCenter.y();
    QPainterPath p;
    p.moveTo(cx, tapY);
    {
        // зона прохода: под УТР. Горизонталь — на midY между
        // портом и блоком, но НЕ ВЫШЕ низа УТР + 8 (иначе режет УТР)
        const qreal utrBottom = m_armUtrBottom > 0 ? m_armUtrBottom
                                                   : byTop + 1.0;
        qreal midY = tapY + (byTop - tapY) / 2.0;
        // если midY выше порта — зажимаем в [utrBottom+8 .. byTop-8]
        const qreal laneLow = byTop - 8.0;      // над блоком
        const qreal laneHigh = qMax(utrBottom + 8.0, tapY + 8.0);
        // полная схема: tapY (порт 416) УЖЕ ниже низа УТР-модуля?
        // нет: порт 2 — на УТР. Проход — между портом и блоком,
        // но ниже низа УТР: если laneHigh > laneLow (УТР прижат к
        // блоку), идём напрямую от точки вниз (точка — на линии
        // ВОЛС, ВНЕ прямоугольника УТР в полной схеме: зазор)
        if (laneHigh < laneLow) {
            midY = qBound(laneHigh, midY, laneLow);
            p.lineTo(cx, midY);
            p.lineTo(r.center().x(), midY);
            p.lineTo(r.center().x(), byTop);
        } else {
            // узко: вертикаль от точки прямо к блоку (точка уже
            // вне УТР — на линии между объектами/на выходе)
            p.lineTo(cx, byTop + armH / 2.0);
            p.lineTo(r.center().x(), byTop + armH / 2.0);
        }
    }
    auto *w = new QGraphicsPathItem(p);
    w->setPen(QPen(Theme::ArmWire, 2.5));
    w->setZValue(1);
    w->setToolTip(QStringLiteral(
        "Пассивный оптический ответвитель (в оптике линии ВОЛС)"));
    m_scene->addItem(w);
    m_armItems << w;

    // точка отвода на линии — КРУПНЕЕ (Раунд 55 (П1): 8×8 и с обвод-
    // кой базового фона — видна на любой линии)
    auto *tap = new QGraphicsRectItem(cx - 4, crossCenter.y() - 4, 8, 8);
    tap->setBrush(Theme::ArmWire);
    tap->setPen(QPen(Theme::Bg, 1));
    tap->setZValue(3);
    m_scene->addItem(tap);
    m_armItems << tap;

    auto *box = new QGraphicsRectItem(r);
    box->setBrush(Theme::ArmBoxBg);
    box->setPen(QPen(Theme::Ok, 1.6));
    box->setZValue(3);
    // подсказка: ЧТО подключено к АРМ (ответвитель и конвертер
    // скрыты с рисунка — видны только здесь)
    box->setToolTip(QStringLiteral(
        "АРМ-ШН\nПодключён: линия ВОЛС → пассивный оптический "
        "ответвитель → медиаконвертер → АРМ-ШН"));
    m_scene->addItem(box);
    // Раунд 55 (П1): текст КРУПНЫЙ — fontBig «АРМ-ШН» по центру;
    // в полной схеме (блок 200×66) — доп. строка «к линии ВОЛС»
    // шрифтом fontSmall
    auto *lbl = new QGraphicsSimpleTextItem(
        QStringLiteral("АРМ-ШН"), box);
    lbl->setFont(Theme::fontBig());
    lbl->setBrush(Theme::Text);
    lbl->setPos(r.center().x() - lbl->boundingRect().width() / 2,
                r.top() + (full ? 8 : r.height() / 2
                                - lbl->boundingRect().height() / 2));
    if (full) {
        auto *sub = new QGraphicsSimpleTextItem(
            QStringLiteral("к линии ВОЛС"), box);
        sub->setFont(Theme::fontSmall());
        sub->setBrush(Theme::TextDim);
        sub->setPos(r.center().x() - sub->boundingRect().width() / 2,
                    r.top() + 36);
    }
    auto *led = new QGraphicsEllipseItem(r.right() - 15, r.top() + 5,
                                         11, 11, box);
    led->setBrush(Theme::Muted);
    led->setPen(Qt::NoPen);
    m_armLed = led;
    m_armBox = box;
    m_armItems << box;
}

void SchemeView::drawLegend(const QPointF &topLeft)
{
    // МИНИМАЛЬНАЯ легенда на схеме: только ключевые обозначения —
    // подробное описание всех элементов открывается отдельным окном
    // (двойной щелчок по легенде или меню «Вид → Легенда обозначений…»).
    const QRectF rc(topLeft.x(), topLeft.y(), 320, 202);
    m_legendRect = rc;
    auto *box = new QGraphicsRectItem(rc);
    box->setBrush(Theme::LegendBg);
    box->setPen(QPen(Theme::Frame, 1));
    box->setZValue(5);
    box->setToolTip(QStringLiteral(
        "Легенда обозначений. Двойной щелчок — подробная легенда "
        "в отдельном окне (читается при любом масштабе)"));
    m_scene->addItem(box);
    m_decor << box;

    auto *t = new QGraphicsSimpleTextItem(
        QStringLiteral("Обозначения"), box);
    t->setFont(Theme::fontSmall());
    t->setBrush(Theme::Text);
    t->setPos(rc.left() + 12, rc.top() + 6);

    // Миниатюры УТР и канала несут подробные подсказки (тултипы)
    qreal y = rc.top() + 26;
    drawMiniUtrScene(QPointF(rc.left() + 14, y - 2), box);
    addLegendText(box, rc.left() + 58, y + 6,
                  QStringLiteral("УТР — щелчок: диагностика"));
    y += 44;
    drawMiniChannelScene(QPointF(rc.left() + 14, y - 2), box);
    addLegendText(box, rc.left() + 72, y + 6,
                  QStringLiteral("канал — щелчок: график"));
    y += 36;

    // ВОЛС и кросс — одной строкой
    auto *wl = new QGraphicsLineItem(rc.left() + 14, y + 7,
                                     rc.left() + 46, y + 7, box);
    wl->setPen(QPen(Theme::Fiber, 3));
    addLegendText(box, rc.left() + 58, y + 2,
                  QStringLiteral("ВОЛС, О/В — оптич. кросс"));
    y += 24;

    // Ступени тока: три свотча + подпись
    const QColor cur[] = { Theme::Muted, Theme::Info, Theme::Brown };
    for (int i = 0; i < 3; ++i) {
        auto *s = new QGraphicsRectItem(
            QRectF(rc.left() + 14 + i * 19, y + 2, 15, 11), box);
        s->setBrush(cur[i]);
        s->setPen(Qt::NoPen);
    }
    addLegendText(box, rc.left() + 78, y + 2,
                  QStringLiteral("ток: нет / малый / большой"));
    y += 24;

    auto *m = new QGraphicsRectItem(
        QRectF(rc.left() + 14, y + 2, 15, 11), box);
    m->setBrush(Theme::Magenta);
    m->setPen(Qt::NoPen);
    addLegendText(box, rc.left() + 78, y + 2,
                  QStringLiteral("нет данных (TTL) — фиолетовый"));
    y += 22;

    auto *hint = new QGraphicsSimpleTextItem(
        QStringLiteral("двойной щелчок по легенде — подробнее"), box);
    hint->setFont(Theme::fontTiny());
    hint->setBrush(Theme::TextDim);
    hint->setPos(rc.left() + 12, y + 2);
}

// Подпись строки минимальной легенды
void SchemeView::addLegendText(QGraphicsItem *parent, qreal x, qreal y,
                               const QString &text)
{
    auto *lbl = new QGraphicsSimpleTextItem(text, parent);
    lbl->setFont(Theme::fontTiny());
    lbl->setBrush(Theme::TextDim);
    lbl->setPos(x, y);
}

// Мини-УТР для легенды: вертикальный корпус с четырьмя строками каналов
// и двумя оптическими портами (жёлтые квадраты 1/2)
QGraphicsItem *SchemeView::drawMiniUtrScene(const QPointF &topLeft,
                                            QGraphicsItem *parent)
{
    auto *grp = new QGraphicsItemGroup(parent);
    grp->setZValue(6);
    const double w = 30, h = 40;
    auto *body = new QGraphicsRectItem(
        QRectF(topLeft.x(), topLeft.y(), w, h), grp);
    body->setBrush(Theme::Panel);
    body->setPen(QPen(Theme::Frame, 1.1));
    body->setZValue(6);
    // строки каналов
    for (int i = 0; i < 4; ++i) {
        auto *row = new QGraphicsRectItem(
            QRectF(topLeft.x() + 3, topLeft.y() + 4 + i * 9, w - 6, 6), grp);
        row->setBrush(Theme::ChanBg);
        row->setPen(QPen(Theme::Grid, 0.8));
        row->setZValue(6);
    }
    // оптические порты — жёлтые квадраты «1» и «2»
    auto *p1 = new QGraphicsRectItem(
        QRectF(topLeft.x() - 5, topLeft.y() + h / 2 - 4, 8, 8), grp);
    p1->setBrush(Theme::Fiber);
    p1->setPen(QPen(Theme::PortEdge, 0.8));
    p1->setZValue(6);
    auto *p2 = new QGraphicsRectItem(
        QRectF(topLeft.x() + w - 3, topLeft.y() + h / 2 - 4, 8, 8), grp);
    p2->setBrush(Theme::Fiber);
    p2->setPen(QPen(Theme::PortEdge, 0.8));
    p2->setZValue(6);
    auto *n1 = new QGraphicsSimpleTextItem(
        QStringLiteral("1"), p1);
    n1->setFont(Theme::fontTiny());
    n1->setBrush(Theme::TextDark);
    n1->setPos(p1->boundingRect().center()
               - n1->boundingRect().center());
    auto *n2 = new QGraphicsSimpleTextItem(
        QStringLiteral("2"), p2);
    n2->setFont(Theme::fontTiny());
    n2->setBrush(Theme::TextDark);
    n2->setPos(p2->boundingRect().center()
               - n2->boundingRect().center());
    grp->setToolTip(QStringLiteral(
        "Мнемографический элемент «УТР»: четыре канала (К/ОК, Н/ОН, И/ОИ, "
        "ЗС/ОЗС) — направление, напряжение, ток, шунт, балласт (состав "
        "ячеек — как в самом УТР: у И/ОИ и ЗС/ОЗС только направление и "
        "напряжение); два порта ВОЛС; адрес и IP; контроль двух "
        "процессоров"));
    m_decor << grp;
    return grp;
}

// Мини-строка канала для легенды: индикация внутри каждого канала —
// знак напряжения, направление, ток (мА), шунт, балласт (состав ячеек
// зависит от канала — как в самом УТР)
QGraphicsItem *SchemeView::drawMiniChannelScene(const QPointF &topLeft,
                                                QGraphicsItem *parent)
{
    auto *grp = new QGraphicsItemGroup(parent);
    grp->setZValue(6);
    // фон строки канала
    auto *row = new QGraphicsRectItem(
        QRectF(topLeft.x(), topLeft.y(), 46, 30), grp);
    row->setBrush(Theme::ChanBg);
    row->setPen(QPen(Theme::Grid, 0.8));
    row->setZValue(6);
    // 1) направление — линия со стрелкой влево («считывает») — теперь
    //    первое в строке (поменяно местами с напряжением)
    {
        auto *d = new QGraphicsPathItem(grp);
        QPainterPath dp;
        const double dx1 = topLeft.x() + 8, dx2 = topLeft.x() + 15;
        const double dy = topLeft.y() + 15;
        dp.moveTo(dx2, dy);
        dp.lineTo(dx1, dy);
        dp.lineTo(dx1 + 3, dy - 2.5);
        dp.moveTo(dx1, dy);
        dp.lineTo(dx1 + 3, dy + 2.5);
        d->setPath(dp);
        d->setPen(QPen(Theme::Info, 1.6));
        d->setZValue(7);
    }
    // 2) напряжение/полярность — знак «+» (как на схеме, без батареи)
    {
        auto *u = new QGraphicsPathItem(grp);
        QPainterPath up;
        const double ux = topLeft.x() + 21, uy = topLeft.y() + 15, r = 4;
        up.moveTo(ux - r, uy);
        up.lineTo(ux + r, uy);
        up.moveTo(ux, uy - r);
        up.lineTo(ux, uy + r);
        u->setPath(up);
        u->setPen(QPen(Theme::Ok, 1.8));
        u->setZValue(7);
    }
    // 3) ток, мА — цветная плашка (малый — синий) со значением
    auto *i = new QGraphicsRectItem(
        QRectF(topLeft.x() + 26, topLeft.y() + 8, 12, 14), grp);
    i->setBrush(Theme::Info);
    i->setPen(Qt::NoPen);
    i->setZValue(7);
    // 4) шунт — вертикальный мини-зигзаг (жёлтый, повёрнут на 90°)
    {
        auto *s = new QGraphicsPathItem(grp);
        QPainterPath sp;
        const double sx = topLeft.x() + 40, sy2 = topLeft.y() + 15;
        sp.moveTo(sx, sy2 - 3);
        sp.lineTo(sx + 3, sy2 - 1.5);
        sp.lineTo(sx, sy2);
        sp.lineTo(sx + 3, sy2 + 1.5);
        sp.lineTo(sx, sy2 + 3);
        s->setPath(sp);
        s->setPen(QPen(Theme::Fiber, 1.4));
        s->setZValue(7);
    }
    // 5) балласт — горизонтальный мини-зигзаг (тот же знак)
    {
        auto *b = new QGraphicsPathItem(grp);
        QPainterPath bp;
        const double bx = topLeft.x() + 44, byy = topLeft.y() + 15;
        bp.moveTo(bx - 3, byy);
        bp.lineTo(bx - 1.5, byy - 3);
        bp.lineTo(bx, byy);
        bp.lineTo(bx + 1.5, byy - 3);
        bp.lineTo(bx + 3, byy);
        b->setPath(bp);
        b->setPen(QPen(Theme::Brown, 1.4));
        b->setZValue(7);
    }

    grp->setToolTip(QStringLiteral(
        "Строка канала УТР (слева направо):<br>"
        "1. Стрелка — направление работы (влево «считывает», вправо "
        "«формирует»), точка — покой<br>"
        "2. Знак напряжения: «+»/«−» — полярность, «×» — противоречие "
        "датчиков, серая точка — напряжения нет<br>"
        "3. Плашка «мА» — ток: тёмная нет, синяя малый, коричневая "
        "большой (только К/ОК и Н/ОН)<br>"
        "4. Жёлтый зигзаг — шунт (резистор, повёрнутый на 90°; "
        "только К/ОК и Н/ОН)<br>"
        "5. Балласт — горизонтальный резистор (только К/ОК)<br>"
        "Состав ячеек повторяет сам УТР: у И/ОИ и ЗС/ОЗС нет измерителя "
        "тока, шунта и балласта — только направление и напряжение; у Н/ОН "
        "нет балласта"));
    m_decor << grp;
    return grp;
}

void SchemeView::ensureUnconfiguredRow()
{
    if (m_unconfiguredHeader) return;
    auto *t = m_scene->addSimpleText(
        QStringLiteral("Неконфигурированные УТР (нет в схеме):"),
        Theme::fontNorm());
    t->setBrush(Theme::Err);
    t->setPos(MarginL, m_unconfiguredY - 40);
    m_unconfiguredHeader = t;
    m_scene->setSceneRect(-40, -10,
                          m_scene->sceneRect().width() + 80,
                          m_unconfiguredY + UtrItem::H + 60);
}

void SchemeView::onUtrChanged(int module)
{
    // Раунд 44 (П3): в упрощенной мнемосхеме обновляется мини-УТР
    // (никаких «Неконфигурированных УТР»: ряд — только в полной
    // мнемосхеме; прежний guard Раунда 43 был обращён и для УТР
    // ИЗ СХЕМЫ попадал в ветку создания — ряд появлялся внизу
    // упрощенной). УТР не из схемы — молча игнорируем
    if (m_viewKind == ViewKind::Connections) {
        UtrMiniItem *mini = m_miniItems.value(module, nullptr);
        if (mini && m_state) {
            const utr::UtrData d = m_state->utr(module);
            mini->setState(m_state->isAlive(d),
                          m_state->settings().utrIps.value(module));
        }
        updateRelayLamps();
        updateFiberHealth();
        return;
    }
    UtrItem *item = m_items.value(module, nullptr);
    if (!item) {
        ensureUnconfiguredRow();
        item = new UtrItem(module,
                           QStringLiteral("УТР (адр %1)").arg(module), false);
        item->setPos(MarginL + m_unconfiguredCount * 224, m_unconfiguredY);
        item->setZValue(10);
        m_scene->addItem(item);
        m_items.insert(module, item);
        ++m_unconfiguredCount;
    }
    if (!m_state) return;
    const utr::UtrData d = m_state->utr(module);
    item->setUtrData(d, m_state->isAlive(d), m_state->settings());
    // Раунд 45: в ПОЛНОЙ мнемосхеме живое обновление звало только
    // реле — порты карточки и цвет линий ВОЛС обновлялись лишь при
    // пересборке (переключение вида «лечило» картинку). Теперь и
    // здесь: порты карточки + диагностика линий
    updateRelayLamps();
    updateFiberHealth();
}

void SchemeView::retheme()
{
    setBackgroundBrush(Theme::Bg);
    if (m_state)
        rebuild(currentCfg(), m_state);
}

void SchemeView::refreshAll()
{
    if (!m_state) return;
    for (auto it = m_items.begin(); it != m_items.end(); ++it) {
        const utr::UtrData d = m_state->utr(it.key());
        it.value()->setUtrData(d, m_state->isAlive(d), m_state->settings());
        // Раунд 44 (П2): диагностика портов ВОЛС по HSR lane
    }
    // Вид «Схема с подключениями»: мини-УТР получают состояние сети
    for (auto it = m_miniItems.begin(); it != m_miniItems.end(); ++it) {
        const utr::UtrData d = m_state->utr(it.key());
        it.value()->setState(m_state->isAlive(d),
                             m_state->settings().utrIps.value(it.key()));
    }
    updateRelayLamps();
    updateFiberHealth();
}

// Линии ВОЛС и порты карточек УТР по диагностике обрыва кольца
// (FiberDiag.h): красная линия — участок, на котором оборвано кольцо
// (у соседних УТР разный набор доходящих до АРМ копий кадров HSR);
// замыкающая линия станция — станция — подключение АРМ. Порт карточки,
// смотрящий на оборванный участок, — цветом «нет данных». УТР без
// данных линии не красит (виден сам модуль), без сведений о lane
// (UDP, архив) — линии в норме.
void SchemeView::updateFiberHealth()
{
    if (!m_state) return;
    const fiber::Result fr = m_state->fiberHealth();

    // Порты карточек: оборван участок со стороны порта — порт «мёртв»
    for (auto it = m_items.begin(); it != m_items.end(); ++it)
        it.value()->setPortAlive(!fr.portBroken(it.key(), 0),
                                 !fr.portBroken(it.key(), 1));
    for (auto it = m_miniItems.begin(); it != m_miniItems.end(); ++it)
        it.value()->setPortAlive(!fr.portBroken(it.key(), 0),
                                 !fr.portBroken(it.key(), 1));

    for (const FiberLink &l : m_fiberLinks) {
        if (!l.item) continue;
        const fiber::Link *fl = fr.find(l.moduleA, l.moduleB);
        const bool alarm = fl && fl->state == fiber::LinkState::Broken;
        // норма — цвет/подсказка, записанные при построении сцены;
        // обрыв — ярко-красная утолщённая линия (не путать с magenta
        // «нет данных» на портах карточек)
        static const QColor kBroken(0xff, 0x17, 0x17);
        const QColor want = alarm ? kBroken : l.baseColor;
        const qreal width = alarm ? 6.0 : 3.0;
        if (l.item->pen().color() != want || l.item->pen().widthF() != width) {
            QPen pen = l.item->pen();   // стиль (solid/dash) сохраняется
            pen.setColor(want);
            pen.setWidthF(width);
            l.item->setPen(pen);
            l.item->setZValue(alarm ? 5 : 2);
        }
        const QString tip = alarm
            ? l.baseTip + QStringLiteral("<br><span style='color:#ef5350'>")
                  + fl->reason.toHtmlEscaped() + QStringLiteral("</span>")
            : l.baseTip;
        if (l.item->toolTip() != tip)
            l.item->setToolTip(tip);
    }
}

void SchemeView::updateRelayLamps()
{
    // Раунд 42 (П1/П2): новая логика реле «Схемы смены направления»:
    //  * пара направлений Ч/Н (канал Н/ОН, STATE): tran_* (7..12) —
    //    активен Ч (ЖЁЛТЫЙ), recv_* (1..6) — активен Н (ЗЕЛЁНЫЙ),
    //    idle/нет данных — оба СЕРЫЕ; активен только один круг;
    //  * реле Ж полярности (канал К/ОК, STATE нечётного индекса УТР):
    //    pos_i_lo (STATE 3 или 9) — ЗЕЛЁНЫЙ (под током), любое другое
    //    значение — КРАСНЫЙ (без тока), нет данных — СЕРЫЙ.
    updatePeregonHeader();
    if (!m_state || m_relayLamps.isEmpty())
        return;
    for (RelayLamp &rl : m_relayLamps) {
        const utr::UtrData d = m_state->utr(rl.utrModule);
        const bool alive = m_state->isAlive(d);
        const utr::ChannelData &c = d.ch[rl.channel];
        if (rl.kind == KindDir) {
            // направление: tran → Ч, recv → Н (оба серые в покое)
            const bool isTran = alive && c.state >= 7 && c.state <= 12;
            const bool isRecv = alive && c.state >= 1 && c.state <= 6;
            const bool active = (rl.txt->text() == QStringLiteral("Ч"))
                                ? isTran : isRecv;
            // Ч — жёлтый (Theme::Fiber), Н — зелёный (Theme::Ok)
            const QColor col = !active ? Theme::Muted
                              : (rl.txt->text() == QStringLiteral("Ч"))
                                    ? Theme::Fiber : Theme::Ok;
            if (rl.lamp) {
                rl.lamp->setBrush(col);
                rl.lamp->setPen(QPen(active ? col : Theme::Frame, 1.2));
            }
            if (rl.txt)
                rl.txt->setBrush(active ? Theme::TextDark
                                        : Theme::TextDim);
            if (rl.box) {
                const QString dir = isTran ? QStringLiteral("чётное (tran)")
                                  : isRecv ? QStringLiteral("нечётное (recv)")
                                  : QStringLiteral("покой");
                rl.box->setToolTip(QStringLiteral(
                    "Схема смены направления — направление %1 "
                    "(канал Н/ОН, УТР адр %2): %3")
                    .arg(rl.txt->text())
                    .arg(rl.utrModule)
                    .arg(!alive ? QStringLiteral("нет данных от УТР")
                         : dir));
            }
        } else {
            // полярность К/ОК: pos_i_lo (3/9) — зелёный, прочее —
            // красный, нет данных — серый
            const bool posILo = alive && (c.state == 3 || c.state == 9);
            const QColor col = !alive ? Theme::Muted
                              : posILo ? Theme::Ok : Theme::Err;
            if (rl.lamp) {
                rl.lamp->setBrush(col);
                rl.lamp->setPen(QPen(alive ? col : Theme::Frame, 1.2));
            }
            if (rl.txt)
                rl.txt->setBrush(alive ? Theme::TextDark : Theme::TextDim);
            if (rl.box) {
                // Раунд 47 (П3): реле Ж — УТР2 каждой С/У (чётный
                // индекс); состояние называется по udiag
                rl.box->setToolTip(QStringLiteral(
                    "Схема смены направления — реле Ж (канал К/ОК, "
                    "УТР2 адр %1): %2")
                    .arg(rl.utrModule)
                    .arg(!alive ? QStringLiteral("нет данных от УТР")
                         : posILo
                             ? QStringLiteral("под током (recv_pos_i_lo)")
                             : QStringLiteral("без тока")));
            }
        }
    }
}

// --- Шапка перегона: направление и контроль --------------------------------
// Направление перегона — как лампы Ч/Н «Схемы смены направления»: канал
// Н/ОН УТР 1 каждой С/У, tran_* — Ч (чётное, жёлтый), recv_* — Н
// (нечётное, зелёный). Все С/У согласны — буква; расходятся или нет
// данных — «не определено» (серый), в подсказке — по С/У.
// Контроль перегона — УТР выдаёт напряжение (передаёт, tran_*) по линии
// К/ОК: хотя бы один УТР перегона — «ЕСТЬ» (зелёный), иначе «НЕТ» (красный).
// Состояние — отображаемое (живой приём или архив при воспроизведении).
void SchemeView::drawPeregonHeader(const QPointF &topLeft)
{
    const QFont lf = Theme::fontBig();
    qreal x = topLeft.x();
    const qreal y = topLeft.y();
    auto addLabel = [&](const QString &text) {
        auto *t = m_scene->addSimpleText(text, lf);
        t->setBrush(Theme::TextDim);
        t->setPos(x, y + 4);
        t->setZValue(5);
        m_decor << t;
        x += t->boundingRect().width() + 10;
    };
    auto addBox = [&](qreal w, QGraphicsRectItem *&box,
                      QGraphicsSimpleTextItem *&txt) {
        box = new QGraphicsRectItem(x, y, w, 34);
        box->setPen(QPen(Theme::Frame, 1.4));
        box->setBrush(Theme::Muted);
        box->setZValue(5);
        m_scene->addItem(box);
        m_decor << box;
        txt = new QGraphicsSimpleTextItem(box);
        QFont bf = Theme::fontBig();
        bf.setBold(true);
        txt->setFont(bf);
        txt->setZValue(6);
        x += w + 40;
    };
    addLabel(QStringLiteral("Направление перегона:"));
    addBox(190, m_hdrDirBox, m_hdrDirText);
    addLabel(QStringLiteral("Контроль перегона:"));
    addBox(120, m_hdrCtlBox, m_hdrCtlText);
    updatePeregonHeader();
}

void SchemeView::updatePeregonHeader()
{
    if (!m_state || !m_hdrDirBox || !m_hdrCtlBox)
        return;
    const SchemeConfig &sc = m_state->scheme();
    auto setBox = [](QGraphicsRectItem *box, QGraphicsSimpleTextItem *txt,
                     const QString &text, const QColor &bg, const QColor &fg,
                     const QString &tip) {
        if (txt->text() != text)
            txt->setText(text);
        txt->setBrush(fg);
        const QRectF r = box->rect();
        const QRectF br = txt->boundingRect();
        txt->setPos(r.center().x() - br.width() / 2, r.center().y() - br.height() / 2);
        box->setBrush(bg);
        box->setPen(QPen(bg == Theme::Muted ? Theme::Frame : bg.darker(130), 1.4));
        box->setToolTip(tip);
    };

    // Направление: Н/ОН УТР 1 каждой сигнальной установки
    int nCh = 0, nN = 0, nSu = 0;
    QStringList perSu;
    for (const SchemeObject &o : sc.objects) {
        if (o.type != SchemeObject::SignalPoint || o.utrs.isEmpty())
            continue;
        ++nSu;
        const utr::UtrData d = m_state->utr(o.utrs.first().module);
        const bool alive = m_state->isAlive(d);
        const int st = d.ch[utr::ChNOn].state;
        QString v;
        if (!alive) v = QStringLiteral("нет данных");
        else if (st >= 7 && st <= 12) { ++nCh; v = QStringLiteral("Ч"); }
        else if (st >= 1 && st <= 6) { ++nN; v = QStringLiteral("Н"); }
        else v = QStringLiteral("покой");
        perSu << QStringLiteral("%1: %2").arg(o.name, v);
    }
    const QString dirTip = QStringLiteral(
        "Направление перегона — канал Н/ОН УТР 1 сигнальных установок "
        "(tran — Ч, recv — Н):\n") + perSu.join(QLatin1Char('\n'));
    if (nSu > 0 && nCh == nSu)
        setBox(m_hdrDirBox, m_hdrDirText, QStringLiteral("Ч — чётное"),
               Theme::Fiber, Theme::TextDark, dirTip);
    else if (nSu > 0 && nN == nSu)
        setBox(m_hdrDirBox, m_hdrDirText, QStringLiteral("Н — нечётное"),
               Theme::Ok, QColor(Qt::white), dirTip);
    else
        setBox(m_hdrDirBox, m_hdrDirText, QStringLiteral("не определено"),
               Theme::Muted, Theme::TextDark, dirTip);

    // Контроль: напряжение по К/ОК выдаёт хотя бы одна СТАНЦИЯ.
    // Промежуточные точки не учитываются: они ретранслируют К/ОК и
    // продолжают «формировать», даже когда цепь контроля разорвана.
    QStringList tx;
    bool anyAlive = false;
    for (const SchemeObject &o : sc.objects) {
        if (o.type != SchemeObject::Station)
            continue;
        for (const UtrDesc &u : o.utrs) {
            const utr::UtrData d = m_state->utr(u.module);
            if (!m_state->isAlive(d))
                continue;
            anyAlive = true;
            const int st = d.ch[utr::ChKOk].state;
            if (st >= 7 && st <= 12)
                tx << QStringLiteral("УТР %1 (%2)").arg(u.module).arg(o.name);
        }
    }
    if (!anyAlive)
        setBox(m_hdrCtlBox, m_hdrCtlText, QStringLiteral("—"),
               Theme::Muted, Theme::TextDark,
               QStringLiteral("Контроль перегона: нет данных от УТР станций"));
    else if (!tx.isEmpty())
        setBox(m_hdrCtlBox, m_hdrCtlText, QStringLiteral("ЕСТЬ"),
               Theme::Ok, QColor(Qt::white),
               QStringLiteral("Контроль перегона: напряжение по К/ОК выдаёт ")
                   + tx.join(QStringLiteral(", ")));
    else
        setBox(m_hdrCtlBox, m_hdrCtlText, QStringLiteral("НЕТ"),
               Theme::Err, QColor(Qt::white),
               QStringLiteral("Контроль перегона: ни одна станция не выдаёт "
                              "напряжение по К/ОК"));
}

void SchemeView::setArmOnline(bool online)
{
    if (m_armLed) m_armLed->setBrush(online ? Theme::Ok : Theme::Muted);
    if (m_armBox) m_armBox->setPen(QPen(online ? Theme::Ok : Theme::Frame, 1.4));
}

// Вид отображения схемы: мнемосхема (обычная) или «Схема с
// подключениями» (миниатюрные УТР). Переключение перестраивает сцену.
void SchemeView::setViewKind(ViewKind kind)
{
    if (kind == m_viewKind)
        return;
    m_viewKind = kind;
    if (m_state)
        rebuild(currentCfg(), m_state);
}

// --- Вид «Мнемосхема упрощенная» ------------------------------------------
// Компактный вид перегона: объекты (станции и сигнальные установки)
// с МИНИАТЮРНЫМИ УТР (название, «в сети / нет данных», порты ВОЛС,
// адрес) и КОЛОННОЙ БЛОКОВ внутренних схем — как в полной
// мнемосхеме (Раунд 37: блоки возвращены в упрощенный вид).
// Диагностика каналов не рисуется; кольцо ВОЛС — к портам мини-УТР
// (UtrMiniItem::PortY), кроссы О/В на дорожках. Легенда — СВОЙ ряд
// под перегоном (не поверх рисунка).
// v1.0.5 (П3): высота пунктирной рамки объекта упрощённой мнемосхемы —
// ЕДИНЫЙ расчёт для раскладки рядов, самих рамок, замыкающей линии и
// легенды (прежде одна и та же формула была продублирована в четырёх
// местах с расхождениями: резерв ряда считался БЕЗ АРМ-станции, а
// рамка — С ней; при нескольких рядах рамки рядов накладывались
// друг на друга — замечание оператора).
// Высота одинакова у ВСЕХ объектов вида: максимум по схеме (АРМ-
// станция есть в каждой схеме; в компакт блоков нет — только
// мини-УТР + АРМ)
qreal SchemeView::miniFrameH(bool compact, const SchemeConfig &cfg)
{
    bool anyArm = false;
    for (const SchemeObject &o : cfg.objects)
        if (o.arm) { anyArm = true; break; }
    return qMax(MiniUtrOff + UtrMiniItem::H + 12.0,
                qMax(compact ? 0.0 : MiniBlocksTopOff + 176.0 + 26,
                     anyArm ? MiniUtrOff + UtrMiniItem::H + 16.0
                              + ArmBoxHMini + 26.0
                           : 0.0));
}

void SchemeView::rebuildConnections()
{
    const SchemeConfig &cfg = m_cfg;

    // Ширина объекта — ГЕОМЕТРИЯ как в полной мнемосхеме (Раунд 38):
    // С/У = УТР1 + InnerGap + блоки + InnerGap + УТР2;
    // станция = блоки + 24 + УТР (у станции с АРМ блоки слева);
    // без блоков — только мини-УТР с малым зазором
    // Раунд 39: при «Скрыть подключение» блоки не рисуются — объект
    // занимает только ширину мини-УТР (в одну линию, компактно)
    const bool miniCompact = m_compact;
    // Раунд 41 (П1): вылет квадратов портов ВОЛС ±30 за корпус
    // мини-УТР (boundingRect = -30..W+30) — рамки объектов обязаны
    // содержать порты целиком: ширина объекта ≥ W + 30 справа
    // (+30 слева гасится рамкой FramePad у соседей)
    auto objWidth = [miniCompact](const SchemeObject &obj) -> qreal {
        // Раунд 54 (П2): поля объекта СИММЕТРИЧНЫ — одинаковые с обеих
        // сторон содержимого (замечание оператора: «расстояние между
        // краем УТР и краем Блока С/У разное»): 30 контент + 30 вылет
        // порта + 8 рамка. Вылеты портов ±30 за корпус мини-УТР
        // остаются внутри рамки (Раунд 41 (П1)).
        const qreal bw = obj.type == SchemeObject::Station
            ? StationBlocksW : PointBlocksW;
        const bool hasBlocks = !miniCompact && !obj.innerBlocks.isEmpty();
        // Раунд 55 (П3): «упрощенную сделай компактнее по ширине» —
        // поля объекта 30 (вылет порта ±30 у самой рамки; порт-квадрат
        // 12×12 в вылете остаётся внутри), зазоры УТР↔блоки 40
        // (было 64/68). Симметрия полей СОХРАНЕНА (замечание Р54:
        // расстояния слева/справа равны)
        const qreal pad = 30.0;
        if (obj.type == SchemeObject::Station) {
            if (!hasBlocks)
                return UtrMiniItem::W + 2 * pad;
            // блоки станции — сбоку от мини-УТР (зазор 40, единый
            // у arm/не-arm): ширина СИММЕТРИЧНА — поля по 30 с краёв
            return UtrMiniItem::W + 40.0 + bw + 2 * pad;
        }
        if (!hasBlocks)
            return UtrMiniItem::W * obj.utrs.size()
                   + 40.0 * qMax(0, obj.utrs.size() - 1) + 2 * pad;
        return UtrMiniItem::W * 2 + 40.0 * 2 + bw + 2 * pad;
    };

    // Раскладка: «rows» файла схемы / выбора оператора — равномерное
    // распределение по указанному числу рядов (как в полной мнемосхеме,
    // Раунд 38); иначе — «змейка» с жадным заполнением по ширине
    struct Placed { int idx; qreal x; };
    QList<QPair<int, QList<Placed>>> rowsPlan;
    if (cfg.rows > 0) {
        // заданное число рядов: объекты делятся на группы подряд
        // (первые ряды получают на один больше), порядок сохраняется
        const int nRows = qMin(cfg.rows, cfg.objects.size());
        const int per = cfg.objects.size() / nRows;
        const int extra = cfg.objects.size() % nRows;
        int i = 0;
        for (int r = 0; r < nRows; ++r) {
            const int cnt = per + (r < extra ? 1 : 0);
            QList<Placed> cur;
            qreal x = MarginL;
            for (int k = 0; k < cnt && i < cfg.objects.size(); ++k, ++i) {
                cur.append({ i, x });
                x += objWidth(cfg.objects[i]) + MiniObjGap;
            }
            rowsPlan.append({ r, cur });
        }
    } else {
        // «змейка» по умолчанию (rows == 0 — «автоматически»)
        int curRow = 0;
        qreal x = MarginL;
        QList<Placed> cur;
        for (int i = 0; i < cfg.objects.size(); ++i) {
            const qreal w = objWidth(cfg.objects[i]);
            if (!cur.isEmpty()
                && x - MarginL + w > qreal(MiniMaxRowWidth)) {
                rowsPlan.append({ curRow, cur });
                ++curRow;
                cur.clear();
                x = MarginL;
            }
            cur.append({ i, x });
            x += w + MiniObjGap;
        }
        if (!cur.isEmpty())
            rowsPlan.append({ curRow, cur });
    }

    // Геометрия рядов
    struct MiniRow {
        qreal top = 0;
        QList<Placed> items;
        qreal right = 0;
        int rowIdx = 0;
    };
    QList<MiniRow> rows;
    // Раунд 40: высоты колонн блоков — ФАКТИЧЕСКИЕ (возвращённые
    // drawInnerBlocks при рисовании объектов), а не предварительный
    // расчёт (рассинхрон с реальными строками названий приводил к
    // дорожкам ВОЛС сквозь блоки). Раскладка рядов — в ДВА прохода:
    // 1-й: рисуем объекты ряда и узнаём фактический низ колонн;
    // шаг ряда = низ ряда + дорожка + межрядное поле.
    // Раскладка X объектов ряда НЕ зависит от высот — план X готов.
    QVector<qreal> rowColH(rowsPlan.size(), 0);
    // Раунд 42 (П6): фактические высоты колонн ПО ОБЪЕКТАМ
    QHash<int, qreal> objColH;
    qreal nextTop = TitleH;
    for (const auto &rp : rowsPlan) {
        MiniRow r;
        r.top = nextTop;
        r.items = rp.second;
        r.rowIdx = rp.first;
        r.right = MarginL;
        for (const Placed &pl : rp.second)
            r.right = qMax(r.right, pl.x + objWidth(cfg.objects[pl.idx]));
        rows.append(r);
        // Раунд 42 (П6): резерв высоты ряда — по ХУДШЕМУ содержимому.
        // Раунд 55 (П3): блоки компактнее (релейный 14*строк+100;
        // два блока: 128+8+40=176): резерв = блоки 176 + дорожка
        // Раунд 55 (П1): блок АРМ 100×150 (низ 306) — как минимум
        const bool rowArm = [&rp, &cfg]() {
            for (const Placed &pl : rp.second)
                if (cfg.objects[pl.idx].arm)
                    return true;
            return false;
        }();
        // Раунд 57 (П3): рамки — по содержимому, дорожки ВОЛС —
        // НИЖЕ рамок в межрядном поле: резерв ряда = контент
        // (мини-УТР 140 / колонка блоков 340 / АРМ 222),
        // без +120 Раунда 56 (дорожки больше не внутри рамок)
        // v1.0.5 (П3): резерв ряда — НЕ МЕНЬШЕ ВЫСОТЫ РАМКИ (fH):
        // рамка единая по высоте для ВСЕХ объектов вида (её задаёт
        // АРМ-станция: 56+84+16+150+26 = 332), а резерв обычного ряда
        // был 140 — рамки соседних рядов НАКЛАДЫВАЛИСЬ друг на друга
        // (замечание оператора: «при нескольких рядах происходит
        // наложение блоков станции и С/У»). Теперь шаг ряда считается
        // от максимума (рамка, контент) + межрядное поле
        const qreal laneH = qMax(miniFrameH(m_compact, cfg),
                                  qMax(MiniUtrOff + UtrMiniItem::H,
                                       qMax(m_compact ? 0.0
                                                      : MiniBlocksTopOff
                                                        + 176.0 + 40.0,
                                            rowArm ? MiniUtrOff
                                                   + UtrMiniItem::H + 16.0
                                                   + ArmBoxHMini + 40.0
                                                 : 0.0)));
        nextTop = r.top + laneH + 90;   // межрядное поле (дорожки ВОЛС)
    }
    const qreal maxRight = [&rows]() {
        qreal m = MarginL;
        for (const MiniRow &r : rows) m = qMax(m, r.right);
        return m;
    }();
    const qreal sceneRight = maxRight + MarginR;
    const qreal sceneW = sceneRight + 40;

    // Заголовок перегона
    auto *title = m_scene->addSimpleText(cfg.name, Theme::fontTitle());
    title->setBrush(Theme::Text);
    title->setPos(MarginL, 20);
    drawPeregonHeader(QPointF(title->sceneBoundingRect().right() + 60, 16));

    // Объекты: название, мини-УТР, колонна блоков, пунктирная рамка
    // Раунд 41: objIdx — объект (для положения кросса под его
    // колонной блоков, как в полной мнемосхеме)
    struct MiniNode { UtrMiniItem *item = nullptr; qreal x = 0, y = 0;
                      int row = 0; int objIdx = -1; };
    QList<MiniNode> chain;
    // Раунд 54 (П1): x мини-УТР станции с АРМ — блок АРМ ставится
    // ПОД ним («в пределах станции», как в полной мнемосхеме)
    qreal armUtrX = -1.0;
    for (const MiniRow &row : rows) {
        for (const Placed &pl : row.items) {
            const SchemeObject &obj = cfg.objects[pl.idx];
            const qreal w = objWidth(obj);
            auto *t = m_scene->addSimpleText(obj.name, Theme::fontNorm());
            t->setBrush(obj.type == SchemeObject::Station ? Theme::Text
                                                          : Theme::TextDim);
            t->setPos(pl.x + w / 2 - t->boundingRect().width() / 2,
                      row.top + 6);
            t->setZValue(5);

            // Мини-УТР: у С/У — по КРАЯМ колонны блоков (УТР1 слева,
            // УТР2 справа — как в полной мнемосхеме); у станции — один
            // (у станции с АРМ блоки слева, УТР справа, и наоборот)
            const bool station = obj.type == SchemeObject::Station;
            const qreal bw = station ? StationBlocksW : PointBlocksW;
            const bool hasBlocks = !m_compact && !obj.innerBlocks.isEmpty();
            const qreal gapS = 56.0;   // УТР↔УТР без блоков (упрощенно)
            for (int k = 0; k < obj.utrs.size(); ++k) {
                auto *item = new UtrMiniItem(obj.utrs[k].module,
                                              obj.utrs[k].label);
                qreal ux;
                // Раунд 41 (П1): мини-УТР — с отступом padUtr от края
                // объекта: вылеты квадратов портов ±30 остаются внутри
                // рамки; в compact станции (и с АРМ) — УТР на pl.x+pad
                // Раунд 54 (П2): поля объекта СИММЕТРИЧНЫ — замечание
                // оператора: «Расположи в блоке С/У УТР1+Блоки схем+
                // УТР2 по середине, то сейчас расстояние между краем
                // УТР и краем Блока С/У разное». Контент центрирован
                // с обеих сторон. Раунд 55 (П3): поля и зазоры
                // уменьшены (ширина объекта меньше): поле 30 (вылет
                // порта ±30 у самой рамки), зазор УТР↔блоки 40
                const qreal padUtr = 30.0;
                if (station) {
                    // Раунд 55 (П3): зазор блоков станции — 40
                    ux = (obj.arm && !m_compact)
                        ? pl.x + padUtr + bw + 40
                        : pl.x + padUtr;
                } else if (hasBlocks && obj.utrs.size() > 1) {
                    // УТР1 слева от блоков, УТР2 — справа; контент
                    // [pl+30 .. pl+30+W+40+bw+40+W] по центру рамки
                    ux = (k == 0)
                        ? pl.x + padUtr
                        : pl.x + padUtr + UtrMiniItem::W + 40.0
                          + bw + 40.0;
                } else {
                    ux = pl.x + padUtr + k * (UtrMiniItem::W + gapS);
                }
                item->setPos(ux, row.top + MiniUtrOff);
                item->setZValue(10);
                m_scene->addItem(item);
                m_miniItems.insert(obj.utrs[k].module, item);
                if (obj.arm) {
                    armUtrX = ux + UtrMiniItem::W / 2.0;
                    // Раунд 57 (П2): центр мини-УТР — блок АРМ
                    // ставится ПОД ним (как в полной схеме)
                    m_armMiniUtrX = armUtrX;
                    // Раунд 56 (П2): низ мини-УТР arm-станции —
                    // отвод АРМ идёт под ним, не сквозь модуль
                    m_armUtrBottom = row.top + MiniUtrOff
                                     + UtrMiniItem::H;
                }
                MiniNode n;
                n.item = item;
                n.x = ux;
                n.y = row.top + MiniUtrOff;
                n.row = row.rowIdx;
                n.objIdx = pl.idx;
                chain.append(n);
            }

            // Колонна блоков внутренних схем — ГЕОМЕТРИЯ как в полной
            // мнемосхеме (Раунд 38): у С/У блоки МЕЖДУ мини-УТР (УТР1 —
            // блоки — УТР2, InnerGap), у станции — сбоку от мини-УТР;
            // реле Н/Ж («Схема смены направления») — как в полной.
            // Раунд 39: высота колонны — МИНИМАЛЬНАЯ по содержимому
            // (результат — в rowColH для дорожек ВОЛС).
            // Раунд 39: «Скрыть подключение» убирает блоки и ЗДЕСЬ —
            // мини-УТР остаются одни (как в полной схеме)
            if (!m_compact) {
                const bool station = obj.type == SchemeObject::Station;
                const qreal bw = station ? StationBlocksW : PointBlocksW;
                qreal bx;
                if (station) {
                    // Раунд 55 (П3): блоки станции — от pl.x+30,
                    // зазор до мини-УТР 40; не-arm — блоки СПРАВА
                    // от мини-УТР (вылет порта ±30 — над блоками,
                    // порт 2 на y=100 выше блоков 164)
                    bx = obj.arm ? pl.x + 30.0
                                 : pl.x + 30.0 + UtrMiniItem::W + 40.0;
                } else {
                    // Раунд 55 (П3): блоки — в симметричном поле
                    // контента 30 (зазор УТР↔блоки 40)
                    bx = pl.x + 30.0 + UtrMiniItem::W + 40.0;
                }
                // Раунд 54 (П2): блоки — НИЖЕ прямой оптики
                // УТР1—УТР2 (порты на MiniUtrOff+PortY=100): верх
                // блоков MiniBlocksTopOff=164 — ниже низа мини-УТР
                // (140) с зазором; прямая линия не пересекает блоки
                const QRectF rc(bx, row.top + MiniBlocksTopOff, bw, 0);
                const qreal colH = drawInnerBlocks(obj.innerBlocks, rc, obj);
                rowColH[row.rowIdx] = qMax(rowColH[row.rowIdx], colH);
                // Раунд 42 (П6): высота колонны ОБЪЕКТА (кроссы — под
                // СВОЕЙ колонной; у станций колонна ниже — кросс от
                // максимума ряда вылезал за рамку)
                objColH.insert(pl.idx, colH);
            }

            // рамка объекта — по фактическому содержимому ряда:
            // мини-УТР или колонна блоков (+ запас; Раунд 41: Y-вылет
            // boundingRect мини-УТР −4..H+8 — +12 снизу/сверху).
            // Раунд 52 (П1): высота рамки СТАНЦИИ — КАК У С/У
            // (замечание оператора: у Ст. Новой блок меньше —
            // колонка станции ниже; единая высота рядов). Максимум
            // берётся по колонке 324 (два релейных блока), а не по
            // фактической колонке объекта
            // Раунд 55 (П1): у станции с АРМ под мини-УТР — блок
            // АРМ 100×150 (низ 156+150=306): рамка вмещает его.
            // Раунд 55 (П3): блоки компактнее — колонка 176+26
            // Раунд 57 (П3): высота рамки — по содержимому, единая у
            // всех объектов вида. v1.0.5 (П3): расчёт — miniFrameH()
            // (одна формула для раскладки и всех потребителей)
            const qreal fH = miniFrameH(m_compact, cfg);
            const QRectF frc(pl.x - FramePad, row.top - 2,
                             w + 2 * FramePad, fH);
            // Раунд 55 (П1): рамка станции с АРМ — для клампа блока
            if (obj.arm)
                m_armFrame = frc;
            QPainterPath fp;
            fp.addRoundedRect(frc, 10, 10);
            auto *frame = new QGraphicsPathItem(fp);
            frame->setPen(QPen(Theme::Line, 1.3, Qt::DashLine));
            frame->setBrush(Qt::NoBrush);
            frame->setZValue(0);
            m_scene->addItem(frame);
            m_decor << frame;
        }
    }

    // Кольцо ВОЛС: порты мини-УТР, дорожки рядов, кроссы О/В
    // Раунд 42 (П4): колонна АРМ — отвод от оптики между УТР1
    // Ст. Новой и УТР1 С/У №10 (точка на линии порта 2 станции)
    // Раунд 54 (П1): armUtrX — x мини-УТР станции с АРМ (блок АРМ
    // ставится ПОД ним, «в пределах станции»)
    QPointF armCross;
    qreal armColTop = 0;
    const QPen fiberPen(Theme::Fiber, 3.0, Qt::SolidLine, Qt::RoundCap,
                        Qt::RoundJoin);
    const QPen directPen(Theme::Fiber, 3.0, Qt::DashLine, Qt::RoundCap,
                         Qt::RoundJoin);
    auto nodeLabel = [&cfg](const MiniNode &n) -> QString {
        for (const SchemeObject &o : cfg.objects)
            for (const UtrDesc &u : o.utrs)
                if (u.module == n.item->module())
                    return QStringLiteral("%1 — %2").arg(o.name, u.label);
        return QStringLiteral("УТР %1").arg(n.item->module());
    };
    auto addFiber = [this](const QPainterPath &pp, const QPen &pen,
                           const QString &tip,
                           const QPair<int, int> &ends) {
        auto *it = new QGraphicsPathItem(pp);
        it->setPen(pen);
        it->setZValue(2);
        it->setToolTip(tip);
        m_scene->addItem(it);
        m_decor << it;
        // Раунд 44 (П2): концы; Раунд 45: норма цвета/подсказки —
        // диагностика возвращается к ней, когда порт оживает
        FiberLink link;
        link.item = it;
        link.moduleA = ends.first;
        link.moduleB = ends.second;
        link.baseColor = pen.color();
        link.baseTip = tip;
        m_fiberLinks.append(link);
    };

    for (int i = 0; i + 1 < chain.size(); ++i) {
        const MiniNode &a = chain[i];
        const MiniNode &b = chain[i + 1];
        const qreal pa = a.y + UtrMiniItem::PortY;
        const qreal pb = b.y + UtrMiniItem::PortY;
        const QString tip = QStringLiteral("ВОЛС: %1 (ВОЛС 2) → %2 (ВОЛС 1)")
                                .arg(nodeLabel(a), nodeLabel(b));

        // Раунд 40: все линии мини-вида — С DIP НИЖЕ фактических
        // колонн блоков (порты мини-УТР по высоте ВНУТРИ диапазона
        // колонн соседних объектов — прямая порта-порта проходила
        // сквозь блоки). Вертикали у портов — в зазорах, кроссы —
        // на горизонтали ниже колонн, ЦЕНТРОМ в зазоре между объектами
        const qreal dipY = rows[a.row].top + MiniBlocksTopOff
                           + rowColH[a.row] + 30;
        const qreal axOut = a.x + UtrMiniItem::W + 24;
        // Раунд 56 (П3): вертикаль входа к порту b — ЛЕВЕЕ рамки b
        // (пл.x − 6): путь входит в рамку ОДИН раз у порта (прежде
        // b.x−24 стоял ВНУТРИ рамки — 3 входа, наложение линии
        // на Блок С/У). bxIn — кламп: не правее порта минус 20
        const qreal bxOut = qMin(b.x - 30.0,
                                 b.x - 30.0);   // пл.x = b.x−30 (не-arm
        // у arm-станции УТР на пл+190 → пл.x = b.x−190; у С/У УТР1
        // на пл+30 → пл.x = b.x−30. Единый безопасный x: минимум
        // (левее обеих рамок), но не дальше 200 от порта
        const SchemeObject &objB0 = cfg.objects[b.objIdx];
        const qreal bPl = (objB0.type == SchemeObject::Station
                           && objB0.arm)
            ? b.x - 190.0
            : (objB0.type == SchemeObject::Station ? b.x - 30.0
                                                    : b.x - 30.0);
        // Раунд 56 (П3): рамка b — от bPl−FramePad(−8); вертикаль
        // входа — ЛЕВЕЕ рамки с запасом 6 пкс (bPl−14).
        // v1.0.5 (П3): и ПРАВЕЕ правой рамки соседа слева в ряду b —
        // прежде вертикаль могла пройти по колонке блоков предыдущего
        // объекта («внешние линии ВОЛС накладываются на блоки станции
        // и С/У»). Если зазор между объектами меньше 28 — вертикаль
        // по левому полю сцены (x=8), горизонталь к порту — одна
        // линия, вход в рамку b — ровно один раз у порта
        qreal bVertX = bPl - 14.0;
        {
            // правая рамка ближайшего соседа СЛЕВА от b в ряду b
            qreal leftNeighborRight = 0.0;
            for (const Placed &pl : rows[b.row].items) {
                if (pl.idx == b.objIdx)
                    continue;
                const SchemeObject &o = cfg.objects[pl.idx];
                const qreal plx = pl.x;
                if (plx < bPl && plx + objWidth(o) > leftNeighborRight)
                    leftNeighborRight = plx + objWidth(o);
            }
            if (leftNeighborRight > 0.0) {
                const qreal gapL = bPl - FramePad - leftNeighborRight - FramePad;
                if (gapL < 28.0)
                    bVertX = 8.0;   // зазора нет — левое поле сцены
                else
                    bVertX = qBound(leftNeighborRight + FramePad + 6.0,
                                    bVertX, bPl - 14.0);
            }
        }
        // Раунд 42 (П2): УТР одной С/У — ПРЯМАЯ оптика БЕЗ кросса
        // (как в полной мнемосхеме; в мини раньше шли в сосед-ветку
        // и ставили 2 лишних кросса)
        if (a.objIdx == b.objIdx) {
            // Раунд 54 (П2): «Подключение УТР на С/У друг с другом
            // сделай ВОЛС прямое соединение ОДНОЙ ЛИНИЕЙ». Блоки схем
            // теперь НИЖЕ оптики (MiniBlocksTopOff) — прямая порт 2 →
            // порт 1 не пересекает их; прежнее огибание под колонкой
            // (Раунд 52) не нужно. Подпись «прямая оптика» — НАД
            // линией (не ниже дорожки)
            QPainterPath pp;
            pp.moveTo(a.x + UtrMiniItem::W + 7, pa);
            pp.lineTo(b.x - 7, pb);
            addFiber(pp, fiberPen, tip,
                     qMakePair(a.item->module(), b.item->module()));
            auto *lbl = m_scene->addSimpleText(
                QStringLiteral("прямая оптика"), Theme::fontTiny());
            lbl->setBrush(Theme::Fiber.darker(140));
            lbl->setPos((a.x + UtrMiniItem::W + b.x) / 2
                            - lbl->boundingRect().width() / 2,
                        pa - 16);
            m_decor << lbl;
        } else if (a.row == b.row) {
            // Раунд 54 (П2): «подключение УТР между станцией и С/У
            // и между С/У — ВОЛС прямое соединение одной линией»:
            // порты обоих объектов на одной высоте (мини-УТР везде
            // на MiniUtrOff) — прямая порт 2 → порт 1. Кросс «О/В» —
            // на середине прямой (в зазоре между объектами)
            QPainterPath pp;
            pp.moveTo(a.x + UtrMiniItem::W + 7, pa);
            pp.lineTo(b.x - 7, pb);
            addFiber(pp, fiberPen, tip,
                     qMakePair(a.item->module(), b.item->module()));
            const SchemeObject &objA = cfg.objects[a.objIdx];
            // Раунд 44 (П4) / Раунд 54 (П2): кроссы «О/В» — на ПРЯМОЙ
            // линии (порты на одной высоте): a — у границы рамы a
            // (кламп в сегмент), b — у порта ВОЛС 1 объекта b
            {
                const qreal pad = CrossW / 2 + 2;
                const qreal segL = a.x + UtrMiniItem::W + 7;
                // pl.x объекта a: у arm-станции УТР на pl.x+190,
                // у прочих станций pl.x+30; у С/У a — УТР2, её x =
                // pl.x + W + InnerGap*2 + bw (Раунд 48 (П1))
                // Раунд 55 (П3): ширины уменьшены — pl.x по типу:
                // arm-станция УТР на pl+190 (30+120+40), станция
                // pl+30, С/У УТР2 на pl+320 (30+100+40+110+40)
                const qreal plA = (objA.type == SchemeObject::Station
                                   && objA.arm)
                    ? a.x - 190.0
                    : (objA.type == SchemeObject::Station
                       ? a.x - 30.0
                       : a.x - 320.0);
                const qreal bw2 = objA.type == SchemeObject::Station
                                  ? StationBlocksW : PointBlocksW;
                // Раунд 55 (П3): ширины — как objWidth (поля 30,
                // зазоры 40)
                const qreal ow2 = objA.type == SchemeObject::Station
                    ? (m_compact
                       ? UtrMiniItem::W + 2 * 30.0
                       : UtrMiniItem::W + 40.0 + bw2 + 2 * 30.0)
                    : (m_compact
                       ? UtrMiniItem::W * objA.utrs.size()
                         + 40.0 * (objA.utrs.size() - 1) + 2 * 30.0
                       : UtrMiniItem::W * 2 + 40.0 * 2
                         + PointBlocksW + 2 * 30.0);
                const qreal segR = b.x - 7;
                qreal cA = plA + ow2 + FramePad - CrossW / 2 + 4;
                cA = qBound(segL + pad, cA, qMax(segL + pad, segR - pad));
                m_decor << drawCrossBox(QStringLiteral("О/В"),
                                         QPointF(cA, pa));
                m_decor << drawCrossBox(QStringLiteral("О/В"),
                                         QPointF(segR - pad, pb));
            }
            // Раунд 42 (П4): отвод ответвителя — ОТ ПРЯМОЙ линии
            // (точка между Новой и С/У10): вертикаль вниз к мини-АРМ
            if (objA.arm) {
                // Раунд 54 (П1/П2): точка отвода — на прямой линии
                // между станцией и соседом; блок АРМ — ПОД мини-УТР
                // станции (внутри её рамки).
                // Раунд 56 (П2): точка — ВНЕ прямоугольника мини-УТР
                // (правее края +8): отвод виден, не скрыт за УТР
                qreal tapX = qMax(a.x + UtrMiniItem::W + 8.0,
                                  (a.x + b.x) / 2);
                tapX = qBound(a.x + UtrMiniItem::W + 8.0,
                              tapX, b.x - 14.0);
                armCross = QPointF(tapX, pa);
                armColTop = qMax(armColTop,
                                 rows[a.row].top + MiniUtrOff
                                 + UtrMiniItem::H + 16.0);
            }
        } else {
            // переход ряда. Раунд 51: дорожка перехода — В МЕЖРЯДНОМ
            // ПОЛЕ (как в полной мнемосхеме, rows[a.row].wrapY там =
            // верх следующего ряда − 100), а НЕ понизу следующего
            // ряда (замечание оператора: «проходит снизу следующего
            // ряда, а должен между рядами»). Горизонталь — посередине
            // между дорожкой ряда a (dipY, ниже её колонн) и верхом
            // ряда b, с клампом в [dipY+20 .. top_b−20]: при плотной
            // раскладке (мал colH) поле узкое — дорожка прижимается к
            // ряду b, но НЕ заходит на его объекты (top_b — их верх).
            // Правое поле — между дорожками.
            // Раунд 57 (П3): дорожка перехода — НИЖЕ РАМКИ ряда a
            // (рамка кончается на top_a + laneH, dipY = низ колонок
            // +30 ещё внутри) и ВЫШЕ ряда b; прежний кламп
            // top_b−20 прижимал горизонталь к рамке ряда b —
            // «оптика проходит по блокам». laneH ряда a = резерв
            // содержимого: рамка до top_a+laneH, дорожка — на
            // середине [top_a+laneH .. top_b]
            Q_UNUSED(dipY);
            // v1.0.5 (П3): низ рамки ряда a — ЕДИНАЯ формула miniFrameH
            // (прежде без АРМ-блока: дорожка прижималась к рамке,
            // при нескольких рядах резала блоки/пунктир)
            const qreal frameBotA = rows[a.row].top - 2
                                    + miniFrameH(m_compact, cfg);
            const qreal wrapY = qBound(frameBotA + 20.0,
                                       (frameBotA + rows[b.row].top) / 2.0,
                                       rows[b.row].top - 20.0);
            // Раунд 54 (П2): выход — ПРЯМАЯ горизонталь от порта 2
            // (порты на одной высоте) до правого поля, спуск и
            // дорожка перехода в межрядном поле (Раунд 51), вход к
            // порту 1 объекта b — прямой горизонталью
            QPainterPath pp;
            pp.moveTo(a.x + UtrMiniItem::W + 7, pa);
            pp.lineTo(sceneRight - 40, pa);
            pp.lineTo(sceneRight - 40, wrapY);
            // Раунд 56 (П3): вход через bVertX ЛЕВЕЕ рамки b —
            // горизонталь к порту ВНУТРИ рамки = 1 вход
            pp.lineTo(bVertX, wrapY);
            pp.lineTo(bVertX, pb);
            pp.lineTo(b.x - 7, pb);
            addFiber(pp, fiberPen, tip,
                     qMakePair(a.item->module(), b.item->module()));
            // Раунд 44 (П4): кросс a — НА ЛИНИИ у ГРАНИЦЫ рамы a:
            // длинная горизонталь [a.x+W+7 .. axOut] — кросс на ней;
            // короткая — НА ВЕРТИКАЛИ axOut при y=pa (на линии)
            {
                const SchemeObject &objA = cfg.objects[a.objIdx];
                const qreal pad = CrossW / 2 + 2;
                const qreal segL = a.x + UtrMiniItem::W + 7;
                // pl.x объекта a: у arm-станции УТР на pl.x+190,
                // у прочих станций pl.x+30; у С/У a — УТР2, её x =
                // pl.x + W + InnerGap + bw + InnerGap (Раунд 48 (П1):
                // ширина W уменьшена — число вычисляется, а не 428)
                // Раунд 55 (П3): ширины уменьшены — pl.x по типу:
                // arm-станция УТР на pl+190 (30+120+40), станция
                // pl+30, С/У УТР2 на pl+320 (30+100+40+110+40)
                const qreal plA = (objA.type == SchemeObject::Station
                                   && objA.arm)
                    ? a.x - 190.0
                    : (objA.type == SchemeObject::Station
                       ? a.x - 30.0
                       : a.x - 320.0);
                const qreal bw2 = objA.type == SchemeObject::Station
                                  ? StationBlocksW : PointBlocksW;
                // Раунд 55 (П3): ширины — как objWidth (поля 30,
                // зазоры 40)
                const qreal ow2 = objA.type == SchemeObject::Station
                    ? (m_compact
                       ? UtrMiniItem::W + 2 * 30.0
                       : UtrMiniItem::W + 40.0 + bw2 + 2 * 30.0)
                    : (m_compact
                       ? UtrMiniItem::W * objA.utrs.size()
                         + 40.0 * (objA.utrs.size() - 1) + 2 * 30.0
                       : UtrMiniItem::W * 2 + 40.0 * 2
                         + PointBlocksW + 2 * 30.0);
                qreal cA = plA + ow2 + FramePad - CrossW / 2 + 4;
                cA = qBound(segL + pad, cA, qMax(segL + pad, cA));
                m_decor << drawCrossBox(QStringLiteral("О/В"),
                                         QPointF(cA, pa));
            }
            m_decor << drawCrossBox(QStringLiteral("О/В"),
                                     QPointF(bxOut, pb));
            // Раунд 52 (П1): arm-станция ПОСЛЕДНЯЯ в ряду (переход
            // ряда, rows>=2): отвод мини-АРМ — та же точка в зазоре
            // её колонки блоков, НО на дорожке laneY1 перехода
            // (прежняя arm-ветка — только для соседей в ряду; при
            // rows=7 НОВАЯ и С/У №10 в разных рядах — мини-АРМ
            // пропадал)
            if (cfg.objects[a.objIdx].arm) {
                // Раунд 54 (П1/П2): точка — на прямом выходе pa;
                // блок — под мини-УТР станции.
                // Раунд 56 (П2): точка — ВНЕ мини-УТР (край +8)
                qreal tapX = qBound(a.x + UtrMiniItem::W + 8.0,
                                    a.x + UtrMiniItem::W + 24.0,
                                    a.x + UtrMiniItem::W + 40.0);
                armCross = QPointF(tapX, pa);
                armColTop = qMax(armColTop,
                                 rows[a.row].top + MiniUtrOff
                                 + UtrMiniItem::H + 16.0);
            }
        }
    }

    // Замыкающая линия: последняя станция (ВОЛС 2) → первая (ВОЛС 1)
    if (chain.size() >= 2) {
        const MiniNode &a = chain.last();
        const MiniNode &b = chain.first();
        const qreal pa = a.y + UtrMiniItem::PortY;
        const qreal pb = b.y + UtrMiniItem::PortY;
        // Раунд 40: замыкающая — ниже ФАКТИЧЕСКОГО низа последнего
        // ряда; вертикали — по левому полю сцены (x=8) и правом
        // (sceneRight-30), не через объекты; кроссы — на горизонталях
        // Раунд 48 (П2): +100 (было +60) — нижняя горизонталь замыка-
        // ющей уверенно ниже дорожки перехода ряда (та идёт на +30):
        // близкие параллельные линии внизу читались как наложение
        // («кажется сплошной», замечание оператора).
        // Раунд 52 (П2): +100 держит bottomY ниже блоков последнего
        // ряда (колонка до top+424, bottomY = top+506) — с учётом
        // выравнивания рамок по 324 вертикаль/горизонталь замыкающей
        // не режут колонки блоков; прежний сегмент y=pa × блок
        // устранён выходом через aDipY выше
        // Раунд 57 (П3): нижняя горизонталь — НИЖЕ РАМКИ последнего
        // ряда (в межрядном поле). v1.0.5 (П3): рамка — miniFrameH()
        // (единый расчёт; прежде «контент ряда» мог быть НИЖЕ рамки —
        // замыкающая резала пунктир и легенду)
        const qreal bottomY = rows.last().top - 2
                              + miniFrameH(m_compact, cfg) + 40;
        // Раунд 42 (П6): вертикаль выхода — ЗА контуром станции a
        // (раньше a.x+W+24 резал её рамку: вертикаль шла сквозь
        // объект — «ряды накладываются»); отвод: короткая горизонта
        // от порта 2 вправо ЗА РАМКУ, затем вниз
        const SchemeObject &objA2 = cfg.objects[a.objIdx];
        // Раунд 55 (П2): «Отдельная линия ВОЛС — пусть выходит
        // прямым ЛУЧОМ из Блока станции, а не за УТР» — выход:
        // ПРЯМАЯ горизонталь НА ВЫСОТЕ ПОРТА от порта 2 через
        // Блок станции (рамку) до ПРАВОГО ПОЛЯ сцены, спуск за
        // схемой. Прежний маршрут (короткая горизонталь + вертикаль
        // у рамки) убран. Луч проходит по высоте порта pa=100 —
        // НАД блоками схем (MiniBlocksTopOff=164): колонку не режет;
        // пересекает только пунктирную рамку (выход «из Блока
        // станции»). frameRight — контроль: правое поле (sceneRight−30)
        // всегда ЗА рамкой последнего объекта
        // Раунд 55 (П3): ширины — как objWidth (поля 30, зазоры 40);
        // pl.x объекта a по его типу (arm-станция 190, станция 30,
        // С/У 320 — УТР2 крайний правый)
        const qreal plA2 = (objA2.type == SchemeObject::Station
                            && objA2.arm)
            ? a.x - 190.0
            : (objA2.type == SchemeObject::Station
               ? a.x - 30.0 : a.x - 320.0);
        const qreal frameRight = plA2
            + (objA2.type == SchemeObject::Station
               ? (m_compact
                  ? UtrMiniItem::W + 30.0
                  : (objA2.arm
                     ? StationBlocksW + 40.0 + UtrMiniItem::W + 30.0
                     : UtrMiniItem::W + 40.0 + StationBlocksW + 30.0))
               : (m_compact
                  ? UtrMiniItem::W * objA2.utrs.size()
                    + 40.0 * (objA2.utrs.size() - 1) + 30.0
                  : UtrMiniItem::W * 2 + 40.0 * 2
                    + PointBlocksW + 30.0))
            + 8.0;   // FramePad рамки
        Q_UNUSED(frameRight);
        const qreal exitX = sceneRight - 40;
        // Раунд 56 (П3): прежние bHasLeftBlocks/bGapX (вертикаль
        // входа ВНУТРИ рамки Новой) удалены — вход прямой
        // горизонталью с левого поля
        const qreal apprX = 8;

        // Раунд 41 (П5): замыкающая — ОГИБАНИЕ СНИЗУ (вернули
        // прежний маршрут): выход справа вниз от порта последней
        // станции, нижняя горизонталь ПОД всеми рядами влево,
        // подъём по ЛЕВОМУ полю (x=8), горизонталь на уровне порта
        // ПОД рядом первой станции (ниже её колонн), вертикаль в
        // зазоре между колонной станции и мини-УТР, вход в порт 1
        // Раунд 48 (П2): «аппендикс» в правом нижнем углу убран:
        // прежний маршрут вёл [exitX → rightX(=sceneRight-30)] и
        // затем ОБРАТНО [rightX → apprX] по той же горизонтали —
        // сегмент до rightX рисовался дважды, наложение пунктира
        // выглядело сплошной толстой линией. Теперь путь идёт
        // напрямую exitX → apprX по bottomY (rightX не нужен).
        QPainterPath pp;
        pp.moveTo(a.x + UtrMiniItem::W + 7, pa);
        // ПРЯМОЙ ЛУЧ из Блока станции (Раунд 55 (П2)): горизонталь
        // на высоте порта до правого поля сцены
        pp.lineTo(exitX, pa);
        pp.lineTo(exitX, bottomY);
        pp.lineTo(apprX, bottomY);
        // Раунд 56 (П3): вход к порту ВОЛС 1 первой станции —
        // СИММЕТРИЧНО выходу: подъём по ЛЕВОМУ ПОЛЮ (x=8, вне всех
        // рамок) до высоты порта pb, затем ПРЯМАЯ горизонталь в
        // порт. Прежний подход (apprY-горизонталь + вертикаль
        // bGapX ВНУТРИ рамки + горизонталь) давал 3 входа в рамку
        // Ст. Новой; теперь ровно 2 (луч + вход)
        pp.lineTo(apprX, pb);
        pp.lineTo(b.x - 7, pb);
        addFiber(pp, directPen,
                 QStringLiteral("Отдельная линия ВОЛС: %1 (ВОЛС 2) → %2 "
                                 "(ВОЛС 1)").arg(nodeLabel(a), nodeLabel(b)),
                 qMakePair(a.item->module(), b.item->module()));
        // АРМ на ПОСЛЕДНЕЙ станции: ответвитель — на замыкающей линии
        if (cfg.objects[a.objIdx].arm) {
            armCross = QPointF(qMin(a.x + UtrMiniItem::W + 24.0, exitX - 20.0),
                               pa);
            armColTop = qMax(armColTop, rows[a.row].top + MiniUtrOff
                                         + UtrMiniItem::H + 16.0);
        }
        // Раунд 44 (П4): кроссы замыкающей — НА СЕГМЕНТАХ линии:
        // a — на горизонтали pa (кламп в [a.x+W+7 .. exitX]);
        // b — НА ВЕРТИКАЛИ bGapX при y=pb (у порта ВОЛС 1 Новой)
        {
            const SchemeObject &objA = cfg.objects[a.objIdx];
            const qreal pad = CrossW / 2 + 2;
            const qreal segL = a.x + UtrMiniItem::W + 7;
            const qreal plA = (objA.type == SchemeObject::Station
                               && objA.arm)
                             ? a.x - 190.0
                             : (objA.type == SchemeObject::Station
                                ? a.x - 30.0 : a.x - 320.0);
            const qreal bwA = objA.type == SchemeObject::Station
                              ? StationBlocksW : PointBlocksW;
            // Раунд 55 (П3): ширины — как objWidth (поля 30, зазоры 40)
            const qreal owA = objA.type == SchemeObject::Station
                ? (objA.arm ? bwA + 40 + UtrMiniItem::W + 30.0
                 : UtrMiniItem::W + 40 + bwA + 30.0)
                : (m_compact
                   ? UtrMiniItem::W * objA.utrs.size()
                     + 40.0 * (objA.utrs.size() - 1) + 30.0
                   : UtrMiniItem::W * 2 + 40.0 * 2
                     + PointBlocksW + 30.0);
            qreal cA = plA + owA + FramePad - CrossW / 2 + 4;
            cA = qBound(segL + pad, cA, qMax(segL + pad, exitX - pad));
            m_decor << drawCrossBox(QStringLiteral("О/В"),
                                     QPointF(cA, pa));
            // Раунд 56 (П3): кросс b — на горизонтали ПОДХОДА
            // (apprX → b.x-7) у рамки первой станции
            const SchemeObject &objB4 = cfg.objects[b.objIdx];
            const qreal plB4 = (objB4.type == SchemeObject::Station
                                && objB4.arm)
                ? b.x - 190.0
                : (objB4.type == SchemeObject::Station
                   ? b.x - 30.0 : b.x - 30.0);
            qreal cB4 = plB4 + FramePad + CrossW / 2 - 4.0;
            cB4 = qBound(apprX + pad, qMin(cB4, b.x - 7 - pad),
                         b.x - 7 - pad);
            m_decor << drawCrossBox(QStringLiteral("О/В"),
                                     QPointF(cB4, pb));
        }
        auto *lbl = m_scene->addSimpleText(
            QStringLiteral("Отдельная линия ВОЛС станция — станция"),
            Theme::fontSmall());
        lbl->setBrush(Theme::Fiber.darker(140));
        lbl->setPos((apprX + maxRight) / 2 - lbl->boundingRect().width() / 2,
                    bottomY + 8);
        m_decor << lbl;
    }

    // Раунд 42 (П4): колонна АРМ — под дорожкой ряда (отвод от
    // оптики между УТР1 Ст. Новой и УТР1 С/У №10).
    // Раунд 54 (П1): «АРМ должен быть подключен на всех Мнемосхемах.
    // Его подключение тоже должно быть видно, ВОЛС от него до места
    // подключения» — блок АРМ рисуется и в компакт-режиме
    // («скрыть подключение»): подключение АРМ — часть ТОПОЛОГИИ
    // оптики, а не деталь внутренних схем; в компакт блок АРМ
    // ставится ПОД мини-УТР станции (та же рамка, содержимое ниже).
    // Раунд 55 (П1): блок 100×150 (как мини-УТР × 1.5) — armUtrX
    // передаётся как −1: в упрощенной блок центрируется по точке
    // отвода (у порта), не по мини-УТР
    // Раунд 57 (П2): «Мнемосхема упрощенная. АРМ размести под
    // УТР» — блок центрируется ПОД мини-УТР станции (armUtrX),
    // как в полной мнемосхеме; −2 — маркер «мини-вид, под УТР»
    if (!armCross.isNull())
        drawArmColumn(armCross, armColTop, armUtrX > 0 ? -2.0 : -1.0);

    // Легенда — ОТДЕЛЬНЫЙ ряд под перегоном (Раунд 37: раньше ложилась
    // поверх рисунка перегона). Свои ряды + 70 вниз, по левому краю.
    {
        // легенда — ниже НИЖНЕЙ ГОРИЗОНТАЛИ замыкающей (bottomY).
        // Раунд 57 (П3): bottomY = низ рамки последнего ряда + 40
        // (рамки по содержимому) — легенда считается от ТОЙ ЖЕ
        // формулы (ранее top+MiniBlocksTopOff+colH+150 при низкой
        // колонке последнего ряда стояла ВЫШЕ замыкающей —
        // горизонталь резала легенду)
        // v1.0.5 (П3): legY — от bottomY (низ рамки последнего ряда
        // + 40), ЕДИНЫЙ расчёт miniFrameH; легенда гарантированно
        // ниже замыкающей линии
        const qreal legY = rows.last().top - 2
                           + miniFrameH(m_compact, cfg) + 40 + 50;
        Q_UNUSED(legY);   // легенда — в отдельном окне
        m_legendRect = QRectF();
    }

    // v1.0.5 (П3): низ сцены — от низа рамки последнего ряда
    // (miniFrameH; прежде при низкой колонке последнего ряда сцена
    // обрезала рамку/легенду)
    const qreal laneLast = rows.last().top - 2
                           + miniFrameH(m_compact, cfg);
    const qreal sceneH = laneLast + 320;
    m_unconfiguredY = sceneH + 30;
    m_scene->setSceneRect(-40, -10, sceneW, sceneH + 60);
    if (!m_legendRect.isNull()) {
        const QRectF sr = m_scene->sceneRect();
        const qreal needRight = m_legendRect.right() + 40;
        if (needRight > sr.right())
            m_scene->setSceneRect(sr.left(), sr.top(),
                                  needRight - sr.left(), sr.height());
        const qreal needBottom = m_legendRect.bottom() + 40;
        if (needBottom > sr.bottom())
            m_scene->setSceneRect(sr.left(), sr.top(), sr.width(),
                                  needBottom - sr.top());
    }
}

// «Скрыть подключение»: блоки схем увязки/извещения/смены направления
// не отображаются, УТР располагаются компактно в одну линию
void SchemeView::setCompact(bool on)
{
    if (on == m_compact)
        return;
    m_compact = on;
    if (m_state)
        rebuild(currentCfg(), m_state);
}

// Изменение числа рядов компоновки (Ctrl+ / Ctrl-): 0 — автоматически,
// 1..N — равномерное распределение объектов по рядам с сохранением порядка
void SchemeView::setRows(int rows)
{
    if (rows < 0 || m_cfg.rows == rows)
        return;
    m_cfg.rows = rows;
    if (m_state)
        rebuild(currentCfg(), m_state);
}

void SchemeView::onSelectionChanged()
{
    const auto sel = m_scene->selectedItems();
    for (QGraphicsItem *it : sel) {
        if (auto *u = dynamic_cast<UtrItem *>(it)) {
            emit utrSelected(u->module());
            return;
        }
    }
}

void SchemeView::wheelEvent(QWheelEvent *ev)
{
    if (ev->modifiers() & Qt::ControlModifier) {
        const int delta = ev->angleDelta().y();
        if (delta == 0) { ev->ignore(); return; }
        const double f = (delta > 0) ? 1.15 : (1.0 / 1.15);
        m_autoFit = false;
        scale(f, f);
        saveViewState();   // вид схемы сохраняется и восстанавливается
        ev->accept();
        return;
    }
    QGraphicsView::wheelEvent(ev);
}

void SchemeView::mouseDoubleClickEvent(QMouseEvent *ev)
{
    // Двойной щелчок по легенде — окно легенды (читается при любом зуме;
    // на самой сцене при приближенном просмотре легенда не помещается)
    const QPointF sp = mapToScene(ev->pos());
    if (!m_legendRect.isNull() && m_legendRect.contains(sp)) {
        emit legendActivated();
        ev->accept();
        return;
    }
    const QGraphicsItem *it = itemAt(ev->pos());
    if (auto *u = const_cast<UtrItem *>(
            dynamic_cast<const UtrItem *>(it))) {
        emit utrActivated(u->module());
        ev->accept();
        return;
    }
    QGraphicsView::mouseDoubleClickEvent(ev);
}

void SchemeView::mousePressEvent(QMouseEvent *ev)
{
    // Щелчок по УТР:
    //   * по строке канала — открыть график канала (сигнал);
    //   * по корпусу — открыть диагностику этого УТР (сигнал) — работает
    //     и для уже выделенного УТР (повторное открытие панели).
    if (ev->button() == Qt::LeftButton) {
        QGraphicsItem *it = itemAt(ev->pos());
        if (auto *u = dynamic_cast<UtrItem *>(it)) {
            const QPointF lp = u->mapFromScene(mapToScene(ev->pos()));
            const int ch = UtrItem::channelAt(lp);
            if (ch >= 0) {
                emit channelActivated(u->module(), ch);
                ev->accept();
                return;
            }
            // Корпус УТР (не строка канала) — диагностика УТР
            emit utrSelected(u->module());
        }
    }
    QGraphicsView::mousePressEvent(ev);
}

void SchemeView::zoomIn()  { m_autoFit = false; scale(1.2, 1.2); saveViewState(); }
void SchemeView::zoomOut() { m_autoFit = false; scale(1.0 / 1.2, 1.0 / 1.2); saveViewState(); }

void SchemeView::zoomFit()
{
    m_autoFit = true;
    fitScene();
    saveViewState();
}

void SchemeView::fitScene()
{
    const QRectF r = m_scene->sceneRect().adjusted(-10, -10, 10, 10);
    if (r.isEmpty() || viewport()->width() < 50)
        return;
    fitInView(r, Qt::KeepAspectRatio);
}

void SchemeView::resizeEvent(QResizeEvent *ev)
{
    QGraphicsView::resizeEvent(ev);
    if (m_autoFit)
        fitScene();
}

SchemeConfig SchemeView::currentCfg() const
{
    if (!m_state || !m_state->scheme().valid)
        return m_cfg;
    SchemeConfig c = m_state->scheme();
    c.rows = m_cfg.rows;
    return c;
}

// Сохранение вида схемы (масштаб + центр) в настройках приложения.
// Вызывается при каждом изменении масштаба и при закрытии окна.
void SchemeView::saveViewState() const
{
    QSettings s;
    s.setValue(QStringLiteral("scheme/autofit"), m_autoFit);
    s.setValue(QStringLiteral("scheme/zoom"), double(transform().m11()));
    const QPointF c = mapToScene(viewport()->rect().center());
    s.setValue(QStringLiteral("scheme/center_x"), c.x());
    s.setValue(QStringLiteral("scheme/center_y"), c.y());
}

// Восстановление сохранённого вида (масштаб + центр просмотра).
void SchemeView::restoreViewState()
{
    QSettings s;
    m_autoFit = s.value(QStringLiteral("scheme/autofit"), true).toBool();
    if (m_autoFit) {
        fitScene();
        return;
    }
    if (!s.contains(QStringLiteral("scheme/zoom")))
        return;
    const double z = s.value(QStringLiteral("scheme/zoom")).toDouble();
    if (z < 0.02 || z > 40.0)
        return;   // защита от повреждённых настроек
    setTransform(QTransform::fromScale(z, z));
    if (s.contains(QStringLiteral("scheme/center_x"))) {
        centerOn(s.value(QStringLiteral("scheme/center_x")).toDouble(),
                 s.value(QStringLiteral("scheme/center_y")).toDouble());
    }
}
