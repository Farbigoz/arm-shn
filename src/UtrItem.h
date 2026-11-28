#pragma once

// Мнемографический элемент «УТР»: вертикальный корпус с диагностикой
// четырёх каналов (К/ОК, Н/ОН, И/ОИ, ЗС/ОЗС) и двумя оптическими портами
// ВОЛС — жёлтые квадраты с номером: «1» слева, «2» справа.
//
// Внутри каждого канала (слева направо):
//   [→] направление работы — стрелка влево «считывает» / вправо
//       «формирует», точка — покой;
//   [±] напряжение в линии — знак «+»/«−»/«×»/«•» без корпуса батареи;
//       при отсутствии напряжения точка СЕРАЯ (как покой у направления);
//   [I] ток, мА, три ступени цветом: нет — тёмная, малый — синий,
//       большой — коричневый (только цепи К/ОК и Н/ОН);
//   [Ш] шунт — резистор, повёрнутый на 90° (вертикальный зигзаг);
//       только цепи К/ОК и Н/ОН;
//   [Б] балласт — горизонтальный резистор (зигзаг); только цепь К/ОК.
// У цепей И/ОИ и ЗС/ОЗС в самом УТР нет измерителя тока, шунта и
// балласта — в их строках только напряжение и направление.
// При отсутствии данных дольше TTL весь блок окрашивается в magenta.

#include "SchemeConfig.h"
#include "TelemetryTypes.h"

#include <QColor>
#include <QGraphicsItem>
#include <QRectF>

class QPainter;

class UtrItem : public QGraphicsItem {
public:
    explicit UtrItem(int module, const QString &label, bool configurable,
                     QGraphicsItem *parent = nullptr);

    QRectF boundingRect() const override;
    void paint(QPainter *p, const QStyleOptionGraphicsItem *opt,
               QWidget *widget) override;

    int module() const { return m_module; }
    void setUtrData(const utr::UtrData &d, bool alive, const SchemeSettings &s);
    // Состояние портов ВОЛС (lane 0 — порт 1, 1 — порт 2):
    // true — данные по lane приходят; порт без данных рисуется
    // MAGENTA — как модуль «НЕТ ДАННЫХ» (v1.0.4; был красный)
    void setPortAlive(bool port1, bool port2);

    // IP-адрес УТР (из конфигурации, иначе 10.250.0.<адрес>)
    QString utrIp() const;

    // Примитивы мнемографики — общие для схемы и легенды
    // Знак напряжения: polarity +1 → «+», −1 → «−», 2 → «×» (противоречие
    // датчиков, красным), 0 → «•» (напряжения нет).
    static void drawVoltageSign(QPainter *p, const QRectF &rc,
                                const QColor &fill, int polarity);
    // Батарея (корпус с клеммой — как в ранних версиях, «зелёная
    // батарейка») — только у строки «ПИТ ±24 В»; в каналах
    // напряжение — один знак без корпуса.
    static void drawBattery(QPainter *p, const QRectF &rc,
                            const QColor &fill, int polarity);
    static void drawDirection(QPainter *p, const QRectF &rc,
                              utr::Direction d, const QColor &c);
    // Резистор (зигзаг): балласт — горизонтальный, шунт — вертикальный
    // (vertical=true — тот же знак, повёрнутый на 90°).
    static void drawResistor(QPainter *p, const QRectF &rc, bool active,
                             const QColor &on, const QColor &off,
                             bool vertical = false);
    // Квадрат оптического порта ВОЛС с номером и свечением (v1.0.4:
    // общая отрисовка для UtrItem и UtrMiniItem — прежде блок
    // дублировался). port=0 — порт «1» (слева), 1 — порт «2» (справа);
    // alive — данные по порту приходят (жёлтый со свечением), иначе
    // magenta «нет данных»; itemW — ширина карточки (квадрат врезается
    // в рамку: центр на 1 пкс за краем).
    static void drawFiberPort(QPainter *p, int port, double itemW,
                              double centerY, bool alive);

    // Вертикальная координата портов оптики внутри элемента (для ВОЛС)
    static constexpr int PortY = 360;
    static constexpr int W = 200;
    static constexpr int H = 436;

    // Номер канала в точке локальных координат (−1 — вне строк каналов).
    // Используется для открытия графика канала щелчком по мнемосхеме.
    static int channelAt(const QPointF &p)
    {
        const double rowTop = 66.0, rowH = 70.0;
        if (p.x() < 4 || p.x() > W - 4)
            return -1;
        if (p.y() < rowTop || p.y() >= rowTop + utr::ChCount * rowH)
            return -1;
        return int((p.y() - rowTop) / rowH);
    }

private:
    struct ChannelPaint {
        bool present     = false; // данные приходят
        int  polarity    = 0;     // +1/−1/0/2
        utr::Direction dir = utr::DirNone;
        bool hasCurrent  = false;
        double ma        = 0.0;
        utr::CurrentLevel lvl = utr::CurUnknown;
        bool shnt = false, blst = false;
        bool mismatch = false;
    };

    void paintHeader(QPainter *p);
    void paintPower(QPainter *p);
    void paintChannel(QPainter *p, int idx, const QRectF &rc);
    void paintFooter(QPainter *p);
    void rebuildTooltip();
    QString initialTooltip() const;

    int m_module;
    QString m_label;
    bool m_configurable;
    QString m_ip;                       // IP УТР (из настроек)
    utr::UtrData m_data;
    bool m_alive = false;
    bool m_portAlive[2] = {true, true};   // Раунд 44 (П2): порты ВОЛС
    SchemeSettings m_settings;
    ChannelPaint m_ch[utr::ChCount];
};
