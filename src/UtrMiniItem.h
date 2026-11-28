#pragma once

// Миниатюрный элемент УТР для вида «Схема с подключениями» (Раунд 36):
// компактная карточка — название УТР, состояние «в сети / нет данных»,
// порты ВОЛС 1/2 (жёлтые квадраты с номером) и адрес. Диагностика
// каналов не рисуется: этот вид — обзор подключения перегона; полное
// состояние каналов — у обычного УТР (вид «Мнемосхема»).
//
// Карточка:
//   ┌────────────┐
//   │  УТР 1     │  название (label)
//   │ ● в сети   │  состояние: зелёный «в сети» / magenta «нет данных»
//   │[1]      [2]│  порты ВОЛС на высоте PortY
//   │ 10.250.0.2 │  адрес (серым)
//   └────────────┘
// Раунд 48 (П1): ширина почти вдвое меньше (190 → 100) — упрощенный
// вид компактнее; текст карточки подогнан под узкую ширину.
// Порты выходят за края карточки (квадраты врезаются в рамку) — ВОЛС
// рисуется SchemeView как у обычного вида, к тем же координатам портов.

#include "SchemeConfig.h"
#include "TelemetryTypes.h"

#include <QColor>
#include <QGraphicsItem>
#include <QRectF>

class QPainter;

class UtrMiniItem : public QGraphicsItem {
public:
    explicit UtrMiniItem(int module, const QString &label,
                          QGraphicsItem *parent = nullptr);

    QRectF boundingRect() const override;
    void paint(QPainter *p, const QStyleOptionGraphicsItem *opt,
               QWidget *widget) override;

    int module() const { return m_module; }
    QString label() const { return m_label; }

    // Обновление состояния: alive — данные приходят (TTL), ip — адрес
    // из конфигурации (пустой → 10.250.0.<адрес>).
    void setState(bool alive, const QString &ip);
    // Состояние портов ВОЛС (1 = порт 1, 2 = порт 2): порт без
    // данных (HSR lane) рисуется MAGENTA — как модуль «НЕТ ДАННЫХ»
    // (v1.0.4; был красный)
    void setPortAlive(bool port1, bool port2);

    QString utrIp() const;

    // В сети (данные приходят) — для автотеста
    bool isAlive() const { return m_alive; }

    // Порт ВОЛС в локальных координатах (для линий ВОЛС).
    // Тот же Y, что у обычного UtrItem, — в этом виде линии ВОЛС
    // рисуются так же, как в обычном.
    static constexpr int PortY = 44;
    static constexpr int W = 100;   // Раунд 48 (П1): вдвое уже
    static constexpr int H = 84;

private:
    int m_module = 0;
    QString m_label;
    QString m_ip;
    bool m_alive = false;
    bool m_portAlive[2] = {true, true};   // Раунд 44 (П2): порты ВОЛС
};
