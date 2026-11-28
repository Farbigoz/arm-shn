#include <QApplication>
#include <cstdio>
#include "AppState.h"
#include "SchemeConfig.h"
#include "SchemeView.h"
#include "UtrItem.h"
#include "UtrMiniItem.h"
#include "Theme.h"

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(false);
    SchemeConfig cfg = SchemeConfig::defaultScheme();
    AppState state;
    SchemeView view;

    // 1) Полная схема, приходят данные УТР2 (С/У №10, В СХЕМЕ)
    view.rebuild(cfg, &state);
    utr::UtrData d;
    d.module = 2;
    d.lastUpdateMs = state.nowMs();
    state.applyArchived(d, state.nowMs());
    view.onUtrChanged(2);
    int unconf = 0;
    for (QGraphicsItem *it : view.scene()->items())
        if (auto *t = dynamic_cast<QGraphicsSimpleTextItem *>(it))
            if (t->text().contains("Неконфигурированные")) ++unconf;
    printf("ПОЛНАЯ + данные УТР2 (в схеме): заголовков «Неконф. УТР» = %d\n", unconf);
    printf("  m_items(2)=%s\n", view.items().contains(2) ? "yes" : "no");

    // 2) Переключаемся в упрощенную — БЕЗ новых данных
    view.setViewKind(SchemeView::ViewKind::Connections);
    unconf = 0;
    for (QGraphicsItem *it : view.scene()->items())
        if (auto *t = dynamic_cast<QGraphicsSimpleTextItem *>(it))
            if (t->text().contains("Неконфигурированные")) ++unconf;
    printf("УПРОЩЕННАЯ (переключение): заголовков = %d\n", unconf);
    printf("  m_miniItems(2)=%s\n", view.miniItems().contains(2) ? "yes" : "no");

    // 3) В упрощенной приходят данные УТР4 (В СХЕМЕ, С/У №8)
    printf("  ПЕРЕД шагом 3: kind=%s mini(4)=%s\n",
           view.viewKind() == SchemeView::ViewKind::Connections
               ? "Connections" : "Mnemo",
           view.miniItems().contains(4) ? "yes" : "no");
    utr::UtrData d4;
    d4.module = 4;
    d4.lastUpdateMs = state.nowMs();
    state.applyArchived(d4, state.nowMs());
    printf("  ПЕРЕД onUtrChanged(4): kind=%s mini(4)=%s items(4)=%s\n",
           view.viewKind() == SchemeView::ViewKind::Connections
               ? "Connections" : "Mnemo",
           view.miniItems().contains(4) ? "yes" : "no",
           view.items().contains(4) ? "yes" : "no");
    view.onUtrChanged(4);
    printf("  ПОСЛЕ onUtrChanged(4): items(4)=%s (создан UtrItem — guard не сработал)\n",
           view.items().contains(4) ? "yes" : "no");
    unconf = 0;
    for (QGraphicsItem *it : view.scene()->items())
        if (auto *t = dynamic_cast<QGraphicsSimpleTextItem *>(it)) {
            printf("  text-item: «%s» pos=(%.0f, %.0f)\n",
                   qPrintable(t->text()), t->x(), t->y());
            if (t->text().contains("Неконфигурированные")) ++unconf;
        }
    printf("УПРОЩЕННАЯ + данные УТР4 (в схеме): заголовков = %d\n", unconf);
    printf("  m_miniItems(4)=%s\n", view.miniItems().contains(4) ? "yes" : "no");

    // 4) В упрощенной приходят данные УТР99 (НЕ в схеме)
    utr::UtrData d99;
    d99.module = 99;
    d99.lastUpdateMs = state.nowMs();
    state.applyArchived(d99, state.nowMs());
    view.onUtrChanged(99);
    unconf = 0;
    for (QGraphicsItem *it : view.scene()->items())
        if (auto *t = dynamic_cast<QGraphicsSimpleTextItem *>(it))
            if (t->text().contains("Неконфигурированные")) ++unconf;
    printf("УПРОЩЕННАЯ + данные УТР99 (НЕ в схеме): заголовков = %d\n", unconf);
    return 0;
}
