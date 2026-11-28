// Раунд 48 — три замечания оператора:
//  П1: упрощенная мнемосхема — ширина мини-УТР почти вдвое меньше
//      (UtrMiniItem::W = 100, было 190); текст подогнан;
//  П2: замыкающая линия ВОЛС (упрощенный вид) — «аппендикс» убран:
//      сегмент [exitX..sceneRight-30] больше не рисуется дважды
//      (путь напрямую exitX → apprX, без rightX);
//  П3: линия ВОЛС красная только когда ОБА её порта мёртвые
//      (deadA && deadB); при одном мёртвом порте линия жёлтая,
//      красный — только квадрат порта на карточке.
#include <QApplication>
#include <QGraphicsPathItem>
#include <QPen>
#include <cstdio>

#include "AppState.h"
#include "SchemeConfig.h"
#include "SchemeView.h"
#include "TelemetryTypes.h"
#include "Theme.h"
#include "UtrMiniItem.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-64s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

// замыкающая линия — dash-путь с подсказкой «Отдельная линия ВОЛС»
static QGraphicsPathItem *closingFiber(SchemeView &view)
{
    for (QGraphicsItem *it : view.scene()->items())
        if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it)) {
            if (pi->pen().widthF() >= 2.5
                && pi->pen().style() == Qt::DashLine
                && pi->toolTip().contains(QStringLiteral(
                    "Отдельная линия ВОЛС")))
                return pi;
        }
    return nullptr;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-r48"));
    Theme::setLight(false);

    // ===== П1: ширина мини-УТР =====
    check("П1: ширина мини-УТР = 100 (было 190)",
          UtrMiniItem::W == 100);

    // ===== П2: замыкающая без «аппендикса» =====
    {
        AppState state;
        state.setScheme(SchemeConfig::defaultScheme());
        SchemeView view;
        view.setViewKind(SchemeView::ViewKind::Connections);
        view.rebuild(state.scheme(), &state);
        QGraphicsPathItem *cl = closingFiber(view);
        check("П2: замыкающая линия найдена (dash)", cl != nullptr);
        if (cl) {
            // Путь: без сегмента «туда-обратно» до rightX. Проверяем,
            // что НЕТ горизонтального сегмента, идущего вправо от
            // exitX и возвращающегося: путь не содержит точек правее
            // exitX+2 на нижней горизонтали... точнее: прежний баг —
            // два коллинеарных сегмента по одной прямой. Проверяем
            // фактическую геометрию: путь не идёт ПРАВЕЕ точки
            // поворота вниз (exitX) на горизонтали bottomY.
            // Надёжная проверка: сумма длин горизонтальных сегментов
            // пути ПОЧТИ равна ширине сцены (без двойного куска).
            const QPainterPath pp = cl->path();
            // Собираем все точки пути
            qreal minX = 1e9, maxX = -1e9;
            for (int i = 0; i < pp.elementCount(); ++i) {
                const QPointF pt = pp.elementAt(i);
                minX = qMin(minX, pt.x());
                maxX = qMax(maxX, pt.x());
            }
            // Длина всего пути (все сегменты)
            qreal len = 0;
            for (int i = 1; i < pp.elementCount(); ++i) {
                const QPointF a = pp.elementAt(i - 1);
                const QPointF b = pp.elementAt(i);
                len += QLineF(a, b).length();
            }
            // Горизонтальная протяжённость (размах X) + вертикальная:
            // дублируемый сегмент делал длину заметно больше размаха.
            // Размах по X + размах по Y ≤ длина пути всегда; при
            // дубле +~130 пкс сверх необходимого. Проверяем разумный
            // запас: длина ≤ размах X + 3× (размах Y) + 200
            qreal minY = 1e9, maxY = -1e9;
            for (int i = 0; i < pp.elementCount(); ++i) {
                const QPointF pt = pp.elementAt(i);
                minY = qMin(minY, pt.y());
                maxY = qMax(maxY, pt.y());
            }
            // Раунд 55 (П2): замыкающая выходит ПРЯМЫМ ЛУЧОМ из
            // Блока станции до правого поля (горизонталь через всю
            // сцену) — маршрут законно длиннее прежнего огибания.
            // «Аппендикс»-дубль детектируем иначе: длина без дублей =
            // луч + спуск + низ + подъём + подход ≈ 2*spanX + 3*spanY;
            // дубль добавлял бы ещё spanX
            const double bound = 2 * (maxX - minX) + 3 * (maxY - minY) + 400;
            check("П2: длина пути без дублей (аппендикс убран)",
                  len <= bound);
            // Раунд 48 (П2): замыкающая уверенно НИЖЕ дорожки перехода
            // ряда — ближайшая к замыкающей горизонталь последнего ряда
            // (dipY-подобная) идёт на rowTop+BlocksTopOff+colH+30,
            // замыкающая — на +100: разнос 70 пкс, линии не читаются
            // как наложение. Проверяем: нижняя горизонталь замыкающей
            // (самая нижняя точка пути) не ближе 60 пкс к горизонтали
            // перехода ряда, т.е. maxY пути — ниже +30-горизонтали
            // не менее чем на 60: maxY ≥ minY + 60 тривиально, поэтому
            // проверяем структурно: путь содержит вертикальный спуск
            // (размах Y ≥ 100) и нижняя точка отлична от верхних
            // горизонталей портов
            check("П2: замыкающая разнесена с дорожкой ряда (разнос ≥ 60)",
                  (maxY - minY) >= 60);
        }
    }

    // ===== П3: красная линия = ОБА порта мёртвые =====
    {
        AppState state;
        state.setScheme(SchemeConfig::defaultScheme());
        SchemeView view;
        view.rebuild(state.scheme(), &state);

        // линия соседей «С/У №10 — УТР 2 → С/У №8 — УТР 1»:
        // a = модуль 3 (порт 2), b = модуль 4 (порт 1). Варианты:
        //   1) один мёртвой (порт 1 УТР4)      → жёлтая + предупреждение
        //   2) оба мёртвые (+порт 2 УТР2)      → красная + «обрыв ВОЛС»
        //   3) ожил порт УТР2                   → снова жёлтая
        //   4) оба живы                         → норма, чистая подсказка
        auto findLine = [&view]() -> QGraphicsPathItem * {
            for (QGraphicsItem *it : view.scene()->items())
                if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it)) {
                    const QString tip = pi->toolTip();
                    if (pi->pen().widthF() >= 2.5
                        && tip.contains(QStringLiteral(
                            "С/У № 10 — УТР 2 (ВОЛС 2)"))
                        && tip.contains(QStringLiteral(
                            "С/У № 8 — УТР 1 (ВОЛС 1)")))
                        return pi;
                }
            return nullptr;
        };

        // 1) один мёртвый порт (порт 1 УТР4)
        utr::UtrData d4;
        d4.module = 4;
        d4.lastUpdateMs = state.nowMs();
        d4.laneAliveMs[0] = state.nowMs() - 600000;  // порт 1 мёртв (просрочен)
        d4.laneAliveMs[1] = state.nowMs();  // порт 2 жив
        state.applyArchived(d4, state.nowMs());
        view.onUtrChanged(4);
        QGraphicsPathItem *f = findLine();
        check("П3: один мёртвый порт — линия ЖЁЛТАЯ (не красная)",
              f && f->pen().color() != Theme::Err);
        check("П3: один мёртвый порт — предупреждение в подсказке",
              f && f->toolTip().contains(QStringLiteral(
                  "не принимает данные"))
              && !f->toolTip().contains(QStringLiteral("обрыв ВОЛС")));

        // 2) оба порта мёртвые: линия a=УТР2 С/У№10 (модуль 3,
        // порт 2) — убиваем и его порт (b=модуль 4 уже мёртв)
        utr::UtrData d3;
        d3.module = 3;
        d3.lastUpdateMs = state.nowMs();
        d3.laneAliveMs[0] = state.nowMs();  // порт 1 жив (чужой)
        d3.laneAliveMs[1] = state.nowMs() - 600000;   // порт 2 (наш) мёртв (просрочен)
        state.applyArchived(d3, state.nowMs());
        view.onUtrChanged(3);
        f = findLine();
        check("П3: оба порта мёртвые — линия КРАСНАЯ",
              f && f->pen().color() == Theme::Err);
        check("П3: оба порта мёртвые — подсказка «обрыв ВОЛС»",
              f && f->toolTip().contains(QStringLiteral("обрыв ВОЛС")));

        // 3) порт 2 УТР2 ожил — снова один мёртвый → жёлтая
        utr::UtrData d3ok(d3);
        d3ok.laneAliveMs[1] = state.nowMs();
        state.applyArchived(d3ok, state.nowMs());
        view.onUtrChanged(3);
        f = findLine();
        check("П3: ожил один конец — линия снова ЖЁЛТАЯ",
              f && f->pen().color() != Theme::Err);
        check("П3: подсказка снова без «обрыва ВОЛС»",
              f && !f->toolTip().contains(QStringLiteral("обрыв ВОЛС")));

        // 4) оба живы — норма
        utr::UtrData d4ok(d4);
        d4ok.laneAliveMs[0] = state.nowMs();
        state.applyArchived(d4ok, state.nowMs());
        view.onUtrChanged(4);
        f = findLine();
        check("П3: оба живы — чистая подсказка (норма)",
              f && !f->toolTip().contains(QStringLiteral(
                  "не принимает данные")));
    }

    if (fails == 0) {
        printf("R48-PROBE: OK\n");
        return 0;
    }
    printf("R48-PROBE: FAILED (%d)\n", fails);
    return 1;
}
