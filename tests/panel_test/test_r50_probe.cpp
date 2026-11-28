// Раунд 50 — четыре замечания оператора:
//  П1: О/В кроссы временно СКРЫТЫ (мешали видеть линии ВОЛС между
//      станцией и С/У, между двумя С/У);
//  П2: маппинг hsr.laneid → порт ВОЛС (0=ВОЛС 2, 1=ВОЛС 1) —
//      НАСТРАИВАЕМЫЙ в конфигурации (display.laneid_inverted);
//  П3: упрощенная мнемосхема — легенда всё ещё накладывается на
//      блок подключения АРМ-ШН (многорядная раскладка);
//  П4: упрощенная мнемосхема, несколько рядов — ВОЛС между рядами
//      соединяет КРАЙНИЕ УТР рядов (как в полной).
#include <QApplication>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
#include <QPen>
#include <QTemporaryDir>
#include <cstdio>

#include "AppState.h"
#include "SchemeConfig.h"
#include "SchemeView.h"
#include "TelemetryTypes.h"
#include "Theme.h"
#include "UdpTelemetry.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-62s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-r50"));
    Theme::setLight(false);
    SchemeConfig cfg = SchemeConfig::defaultScheme();

    // ===== П1: кроссы О/В скрыты в обоих видах =====
    for (int kind = 0; kind < 2; ++kind) {
        AppState state;
        state.setScheme(cfg);
        SchemeView view;
        view.setViewKind(kind == 0 ? SchemeView::ViewKind::Mnemo
                                   : SchemeView::ViewKind::Connections);
        view.rebuild(cfg, &state);
        int crosses = 0;
        for (QGraphicsItem *it : view.scene()->items())
            if (it->toolTip() == QStringLiteral("Оптический кросс О/В"))
                ++crosses;
        check(kind == 0 ? "П1: полная схема — кроссы О/В скрыты"
                        : "П1: упрощенная схема — кроссы О/В скрыты",
              crosses == 0);
    }

    // ===== П2: маппинг laneid — настраиваемый =====
    {
        // прямой маппинг: laneid 0 → порт ВОЛС 1 (индекс 0),
        // laneid 1 → порт ВОЛС 2 (индекс 1).
        // инвертированный (по умолчанию, прошивка v1.0.3): наоборот.
        AppState state;
        state.setScheme(cfg);
        {
            TelemetryBatch b;
            TelemetryBatch::UdiagLine l;
            l.module = 4;
            l.chIdx = -1;
            l.msgSeq = 1;
            l.hsrLane = 1;               // laneid 1
            b.lines.append(l);
            state.applyLiveBatch(b);
        }
        // по умолчанию (инверсия): laneid 1 → порт ВОЛС 1 (индекс 0)
        check("П2: умолчание — laneid 1 завёл порт ВОЛС 1 (инд. 0)",
              state.utr(4).laneAliveMs[0] != 0
              && state.utr(4).laneAliveMs[1] == 0);
        // настраиваемый прямой маппинг: laneid 1 → порт ВОЛС 2
        AppState state2;
        {
            SchemeConfig c2 = cfg;
            c2.settings.laneidInverted = false;   // прямой
            state2.setScheme(c2);
        }
        {
            TelemetryBatch b;
            TelemetryBatch::UdiagLine l;
            l.module = 4;
            l.chIdx = -1;
            l.msgSeq = 1;
            l.hsrLane = 1;               // laneid 1
            b.lines.append(l);
            state2.applyLiveBatch(b);
        }
        check("П2: laneid_inverted=false — laneid 1 завёл порт "
              "ВОЛС 2 (инд. 1)",
              state2.utr(4).laneAliveMs[1] != 0
              && state2.utr(4).laneAliveMs[0] == 0);
        // и laneid 0 → порт ВОЛС 1 при прямом маппинге
        {
            TelemetryBatch b;
            TelemetryBatch::UdiagLine l;
            l.module = 5;
            l.chIdx = -1;
            l.msgSeq = 2;
            l.hsrLane = 0;
            b.lines.append(l);
            state2.applyLiveBatch(b);
        }
        check("П2: прямой маппинг — laneid 0 завёл порт ВОЛС 1 "
              "(инд. 0)",
              state2.utr(5).laneAliveMs[0] != 0
              && state2.utr(5).laneAliveMs[1] == 0);
    }

    // ===== П3: легенда vs колонна АРМ (многорядная упрощенная) =====
    // Раунд 50: проверяем ВСЕ режимы — обычный, компактный
    // («скрыть подключение») и разное число рядов: наложение могло
    // остаться в любом из них (у оператора — воспроизводилось)
    for (int variant = 0; variant < 8; ++variant) {
        const int rows = variant < 4 ? variant
                        : variant - 4;          // 0..3 в двух проходах
        const bool compact = variant >= 4;
        AppState state;
        SchemeConfig c = cfg;
        c.rows = rows;
        state.setScheme(c);
        SchemeView view;
        view.setCompact(compact);
        view.setViewKind(SchemeView::ViewKind::Connections);
        view.rebuild(c, &state);
        QGraphicsRectItem *legend = nullptr, *arm = nullptr;
        for (QGraphicsItem *it : view.scene()->items())
            if (auto *ri = dynamic_cast<QGraphicsRectItem *>(it)) {
                if (ri->toolTip().contains(QStringLiteral(
                        "Легенда обозначений")))
                    legend = ri;
                // Раунд 52: tooltip мини-АРМ — многострочный
                // («АРМ-ШН\nПодключён: …»), колонна из трёх блоков
                // заменена мини-блоком внутри рамки станции
                if (ri->toolTip().startsWith(QStringLiteral("АРМ-ШН")))
                    arm = ri;
            }
        char nm[96];
        const char *tag = compact ? "компакт" : "обычный";
        // Раунд 52 (П1): колонна АРМ заменена МИНИ-блоком внутри
        // рамки станции (только с блоками; в компакт — скрыт
        // вместе с блоками, как всё подключение)
        // Раунд 54 (П1): АРМ подключён на ВСЕХ мнемосхемах —
        // и в компакт-режиме (подключение АРМ — топология оптики)
        snprintf(nm, sizeof(nm),
                 "П3: %s rows=%d — блок АРМ нарисован (Р52→Р54)",
                 tag, rows);
        check(nm, arm != nullptr);
        if (legend && arm) {
            const QRectF lr = legend->mapRectToScene(
                legend->boundingRect());
            const QRectF ar = arm->mapRectToScene(arm->boundingRect());
            if (lr.intersects(ar)) {
                printf("      [диаг] legend y %g..%g | АРМ y %g..%g\n",
                       lr.top(), lr.bottom(), ar.top(), ar.bottom());
                // все три блока колонны + отвод
                for (QGraphicsItem *it2 : view.scene()->items())
                    if (auto *r2 = dynamic_cast<QGraphicsRectItem *>(it2)) {
                        const QString t2 = r2->toolTip();
                        if (t2.contains("ответвитель")
                            || t2.contains("Медиаконвертер")
                            || t2 == QStringLiteral("АРМ-ШН")) {
                            const QRectF b2 = r2->mapRectToScene(
                                r2->boundingRect());
                            printf("      [диаг] %-16s y %g..%g x %g..%g\n",
                                   qPrintable(t2.left(14)), b2.top(),
                                   b2.bottom(), b2.left(), b2.right());
                        }
                    }
            }
            snprintf(nm, sizeof(nm),
                     "П3: %s rows=%d — легенда НЕ пересекает колонну "
                     "АРМ", tag, rows);
            check(nm, !lr.intersects(ar));
            snprintf(nm, sizeof(nm), "П3: %s rows=%d — легенда ниже "
                     "колонны АРМ", tag, rows);
            check(nm, lr.top() >= ar.bottom() - 1.0);
        }
    }

    // ===== П4: ВОЛС между рядами — от крайнего УТР ряда =====
    {
        AppState state;
        SchemeConfig c = cfg;
        c.rows = 2;    // два ряда: 4 объекта + 3 объекта
        state.setScheme(c);
        SchemeView view;
        view.setViewKind(SchemeView::ViewKind::Connections);
        view.rebuild(c, &state);
        // Межрядная линия: путь с горизонталями на разных высотах
        // (дорожка ряда a ниже колонн + дорожка ряда b) — её
        // вертикаль ПО ПРАВОМУ ПОЛЮ (sceneRight-40). Требование:
        // начало — КРАЙНИЙ (последний) УТР ряда a, конец — КРАЙНИЙ
        // (первый) УТР ряда b. Соберём все элементы path с широким
        // pen (линии ВОЛС) и найдём ту, чей boundingRect уходит
        // за правый край сцены (правое поле) — это межрядная.
        QGraphicsPathItem *wrap = nullptr;
        const qreal sceneRight =
            view.scene()->sceneRect().right();
        for (QGraphicsItem *it : view.scene()->items())
            if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it)) {
                if (pi->pen().widthF() >= 2.5
                    && pi->toolTip().startsWith(QStringLiteral("ВОЛС:"))
                    && pi->mapRectToScene(pi->boundingRect()).right()
                           > sceneRight - 60.0)
                    wrap = pi;
            }
        check("П4: межрядная линия ВОЛС найдена (правое поле)",
              wrap != nullptr);
        if (wrap) {
            // rows=2: ряд0 — Новая, СУ10, СУ8, СУ6; ряд1 — СУ4,
            // СУ2, Маккавеево. Межрядная соединяет КРАЙНИЕ УТР:
            // УТР2 С/У № 6 (модуль 7, порт 2) → УТР1 С/У № 4
            // (модуль 8, порт 1)
            const QString tip = wrap->toolTip();
            check("П4: подсказка межрядной называет крайние УТР "
                  "(С/У № 6 → С/У № 4)",
                  tip.contains(QStringLiteral("С/У № 6"))
                  && tip.contains(QStringLiteral("С/У № 4"))
                  && !tip.contains(QStringLiteral("С/У № 8")));
            // маршрут: старт от порта ВОЛС 2 крайнего УТР ряда a —
            // путь содержит точку на высоте порта в правой части
            // (выход вправо), а НЕ через центр сцены
            const QRectF br = wrap->mapRectToScene(
                wrap->boundingRect());
            check("П4: межрядная линия уходит в правое поле "
                  "(огибает, не сквозь)",
                  br.right() > sceneRight - 80.0);
        }
    }

    if (fails == 0) {
        printf("R50-PROBE: OK\n");
        return 0;
    }
    printf("R50-PROBE: FAILED (%d)\n", fails);
    return 1;
}
