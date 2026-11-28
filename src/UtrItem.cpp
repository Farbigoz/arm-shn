#include "UtrItem.h"
#include "Theme.h"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QtGlobal>

UtrItem::UtrItem(int module, const QString &label, bool configurable,
                 QGraphicsItem *parent)
    : QGraphicsItem(parent)
    , m_module(module)
    , m_label(label)
    , m_configurable(configurable)
{
    setFlags(flags() | ItemIsSelectable);
    setToolTip(initialTooltip());
}

QRectF UtrItem::boundingRect() const
{
    // Запас слева/справа — под квадраты портов ВОЛС «1»/«2»
    return QRectF(-30, -4, W + 60, H + 8);
}

QString UtrItem::utrIp() const
{
    if (!m_ip.isEmpty())
        return m_ip;
    // Сеть УТР — 10.250.0.0/24, адрес = последний октет
    return QStringLiteral("10.250.0.%1").arg(m_module);
}

QString UtrItem::initialTooltip() const
{
    return QStringLiteral(
        "<b>%1</b> (адрес %2, %3)<br>Ожидание телеметрии..."
        "<br><i>Щелчок по строке канала — график канала,<br>"
        "двойной щелчок — график канала К/ОК</i>")
        .arg(m_label).arg(m_module).arg(utrIp());
}

void UtrItem::setPortAlive(bool port1, bool port2)
{
    m_portAlive[0] = port1;
    m_portAlive[1] = port2;
    update();
}

void UtrItem::setUtrData(const utr::UtrData &d, bool alive, const SchemeSettings &s)
{
    m_data = d;
    m_alive = alive;
    m_settings = s;
    m_ip = s.utrIps.value(m_module);
    for (int i = 0; i < utr::ChCount; ++i) {
        const utr::ChannelData &c = d.ch[i];
        ChannelPaint &cp = m_ch[i];
        // Неактивная цепь (конфигурация) всегда показывается
        // приглушённой — как без данных
        const bool chOn = alive && s.channelActive(i);
        cp.present = chOn;
        cp.polarity = chOn ? c.polarity() : 0;
        cp.dir = chOn ? c.direction() : utr::DirNone;
        const bool hasAdcField = (i == utr::ChKOk || i == utr::ChNOn) && c.hasAdc;
        cp.hasCurrent = chOn && hasAdcField;
        cp.ma = cp.hasCurrent ? (c.adcA * s.adcToMa) : 0.0;
        // Раунд 47 (П4): ступень фона — из STATE (диагностики
        // автомата канала), а не из SETUP: подстатус STATE кодирует
        // ступень тока — *_i_hi (5/6 recv, 11/12 tran) — большой
        // ток, *_i_lo (3/4, 9/10) — малый, любое прочее значение
        // (idle, *_u, нет данных) — тока нет. ADC остаётся числом
        // (мА) в ячейке.
        if (!chOn)                 cp.lvl = utr::CurUnknown;
        else switch (c.state) {
            case 5: case 6:        // recv_{pos,neg}_i_hi
            case 11: case 12:      // tran_{pos,neg}_i_hi
                                    cp.lvl = utr::CurHi;    break;
            case 3: case 4:        // recv_{pos,neg}_i_lo
            case 9: case 10:       // tran_{pos,neg}_i_lo
                                    cp.lvl = utr::CurLo;    break;
            default:               cp.lvl = utr::CurNone;  break;
        }
        cp.shnt = chOn && (c.shnt || c.setup == utr::SuShnt);
        cp.blst = chOn && (c.blst || c.setup == utr::SuPosBlst
                                  || c.setup == utr::SuNegBlst);
        cp.mismatch = chOn && c.mismatch2cpu();
    }
    rebuildTooltip();
    update();
}

// ---------------------------------------------------------------------------
// Примитивы мнемографики
// ---------------------------------------------------------------------------
// Знак напряжения в линии: «+» — положительная полярность, «−» —
// отрицательная, «×» — противоречие датчиков PVS/NVS (красным), «•» —
// напряжения нет. Корпус «батарея с клеммой» убран по замечанию
// оператора — полярность читается по одному знаку.
void UtrItem::drawVoltageSign(QPainter *p, const QRectF &rc,
                              const QColor &fill, int polarity)
{
    const QPointF c = rc.center();
    const double r = qMin(rc.width(), rc.height()) * 0.28;
    if (polarity == 1) {          // «+»
        p->setPen(QPen(fill, 2.0));
        p->setBrush(Qt::NoBrush);
        p->drawLine(QPointF(c.x() - r, c.y()), QPointF(c.x() + r, c.y()));
        p->drawLine(QPointF(c.x(), c.y() - r), QPointF(c.x(), c.y() + r));
        return;
    }
    if (polarity == -1) {         // «−»
        p->setPen(QPen(fill, 2.4));
        p->setBrush(Qt::NoBrush);
        p->drawLine(QPointF(c.x() - r, c.y()), QPointF(c.x() + r, c.y()));
        return;
    }
    if (polarity == 2) {         // «×» — противоречивые датчики
        p->setPen(QPen(Theme::Err, 2.0));
        p->setBrush(Qt::NoBrush);
        p->drawLine(QPointF(c.x() - r * 0.9, c.y() - r * 0.9),
                    QPointF(c.x() + r * 0.9, c.y() + r * 0.9));
        p->drawLine(QPointF(c.x() + r * 0.9, c.y() - r * 0.9),
                    QPointF(c.x() - r * 0.9, c.y() + r * 0.9));
        return;
    }
    // «•» — напряжения нет
    p->setBrush(fill);
    p->setPen(Qt::NoPen);
    p->drawEllipse(c, r * 0.30, r * 0.30);
}

// Батарея — мнемографика строки «ПИТ ±24 В» (вид, как в ранних
// версиях АРМ — «зелёная батарейка» по замечанию оператора):
// горизонтальный корпус-скруглённый прямоугольник, справа залитая
// клемма-вывод, внутри — знак полярности («+»/«−»/«×»/точка).
// В строках каналов батарея не рисуется — там напряжение
// обозначается только знаком.
void UtrItem::drawBattery(QPainter *p, const QRectF &rc,
                           const QColor &fill, int polarity)
{
    // Корпус «источника питания»: батарея с клеммой
    const double bh = rc.height() * 0.62;
    const double by = rc.center().y() - bh / 2;
    QRectF body(rc.left(), by, rc.width() * 0.62, bh);
    QRectF term(body.right(), by + bh * 0.2, rc.width() * 0.12, bh * 0.6);
    p->setPen(QPen(fill, 1.6));
    p->setBrush(Qt::NoBrush);
    p->drawRoundedRect(body, 1.5, 1.5);
    p->setBrush(fill);
    p->drawRect(term);

    if (polarity == 2) { // противоречивые датчики
        p->setPen(QPen(Theme::Err, 2.0));
        const QPointF c = rc.center();
        p->drawLine(c.x() - 4, c.y() - 4, c.x() + 4, c.y() + 4);
        p->drawLine(c.x() + 4, c.y() - 4, c.x() - 4, c.y() + 4);
        return;
    }
    p->setPen(QPen(fill, 1.8));
    // «+» и «−» рисуются ГОРИЗОНТАЛЬНОЙ чертой; «+» добавляет
    // вертикальную. (Раньше черты были переставлены местами и знак
    // «−» отображался вертикальной палочкой.)
    if (polarity != 0) // «+» или «−» — горизонтальная черта
        p->drawLine(rc.center().x() - 4, rc.center().y(),
                    rc.center().x() + 4, rc.center().y());
    if (polarity == 1) // «+» — плюс вертикальной чертой
        p->drawLine(rc.center().x(), rc.center().y() - 4,
                    rc.center().x(), rc.center().y() + 4);
    if (polarity == 0) {
        p->setBrush(fill);
        p->setPen(Qt::NoPen);
        p->drawEllipse(rc.center(), 1.2, 1.2);
    }
}

void UtrItem::drawDirection(QPainter *p, const QRectF &rc, utr::Direction d,
                            const QColor &c)
{
    const double cy = rc.center().y();
    p->setPen(QPen(c, 2.0));
    p->setBrush(c);
    if (d == utr::DirRecv || d == utr::DirTran) {
        // Стрелка: влево — «считывает», вправо — «формирует».
        // (Вертикальные штрихи «входа» у синей стрелки убраны по
        // замечанию оператора — направление читается по стрелке.)
        const double dir = (d == utr::DirRecv) ? -1.0 : 1.0;
        const double x0 = rc.center().x() - dir * rc.width() * 0.30;
        const double x1 = rc.center().x() + dir * rc.width() * 0.18;
        p->drawLine(QPointF(x0, cy), QPointF(x1, cy));
        QPolygonF tri;
        tri << QPointF(x1 + dir * 5, cy)
            << QPointF(x1, cy - 4.5)
            << QPointF(x1, cy + 4.5);
        p->drawPolygon(tri);
    } else {
        p->drawEllipse(rc.center(), 2.0, 2.0);
    }
}

// Резистор (зигзаг): балласт — горизонтальный, шунт — вертикальный
// (повёрнут на 90°; обозначения поменяны местами по замечанию оператора).
void UtrItem::drawResistor(QPainter *p, const QRectF &rc, bool active,
                           const QColor &on, const QColor &off, bool vertical)
{
    const QColor &c = active ? on : off;
    p->setPen(QPen(c, active ? 2.2 : 1.4));
    p->setBrush(Qt::NoBrush);
    QPainterPath path;
    if (!vertical) {
        const double w = rc.width() * 0.9, h = rc.height() * 0.52;
        const double x = rc.center().x() - w / 2, y = rc.center().y() - h / 2;
        const double step = w / 6.0;
        path.moveTo(x, y + h);
        path.lineTo(x + step, y);
        path.lineTo(x + step * 2, y + h);
        path.lineTo(x + step * 3, y);
        path.lineTo(x + step * 4, y + h);
        path.lineTo(x + step * 5, y);
        path.lineTo(x + step * 6, y + h);
    } else {
        // Тот же зигзаг, повёрнутый на 90°: колонна сверху вниз
        const double w = rc.width() * 0.52, h = rc.height() * 0.9;
        const double x = rc.center().x() - w / 2, y = rc.center().y() - h / 2;
        const double step = h / 6.0;
        path.moveTo(x, y);
        path.lineTo(x + w, y + step);
        path.lineTo(x, y + step * 2);
        path.lineTo(x + w, y + step * 3);
        path.lineTo(x, y + step * 4);
        path.lineTo(x + w, y + step * 5);
        path.lineTo(x, y + step * 6);
    }
    p->drawPath(path);
}

// ---------------------------------------------------------------------------
void UtrItem::paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *)
{
    p->setRenderHint(QPainter::Antialiasing, true);

    const QRectF box(0, 0, W, H);
    const QColor frame = !m_alive ? Theme::Magenta
                     : (m_configurable ? Theme::Frame : Theme::UnconfigFrame);
    p->setBrush(Theme::Panel);
    p->setPen(QPen(frame, m_alive ? 1.4 : 2.4));
    p->drawRoundedRect(box, 5, 5);

    paintHeader(p);       // шапка — цветом состояния, без приглушения
    if (!m_alive)
        p->setOpacity(0.55); // данные устарели — содержимое приглушается
    paintPower(p);

    const double rowTop = 66.0, rowH = 70.0;
    for (int i = 0; i < utr::ChCount; ++i)
        paintChannel(p, i, QRectF(4, rowTop + i * rowH, W - 8, rowH));

    paintFooter(p);
    p->setOpacity(1.0);

    // Оптические порты ВОЛС: квадраты с номером — слева «1», справа
    // «2» (laneid из HSR-тега инвертирован в индекс порта — Раунд 46).
    // Отрисовка — общий helper (v1.0.4)
    for (int port = 0; port < 2; ++port)
        drawFiberPort(p, port, W, PortY, m_alive && m_portAlive[port]);

    // Бейдж «нет данных»
    if (!m_alive) {
        QFont f = Theme::fontSmall();
        f.setBold(true);
        p->setFont(f);
        p->setPen(Theme::Magenta);
        p->drawText(QRectF(0, H / 2 - 44, W, 16), Qt::AlignHCenter,
                    QStringLiteral("НЕТ ДАННЫХ"));
    }
}

// v1.0.4: общий квадрат порта ВОЛС (UtrItem и UtrMiniItem)
void UtrItem::drawFiberPort(QPainter *p, int port, double itemW,
                            double centerY, bool alive)
{
    const double ps = 20.0;
    const QPointF c(port == 0 ? -1.0 : itemW + 1.0, centerY);
    if (alive) {
        p->setPen(Qt::NoPen);
        p->setBrush(Theme::PortGlow);
        p->drawEllipse(c, 10, 10);
    }
    // Порт без данных дольше TTL — MAGENTA, как модуль «НЕТ ДАННЫХ»
    // (v1.0.4; был красный); живой — жёлтый
    const QColor fill = alive ? Theme::Fiber : Theme::Magenta;
    const QColor edge = alive ? Theme::PortEdge : Theme::Magenta;
    p->setBrush(fill);
    p->setPen(QPen(edge, alive ? 1.2 : 1.6));
    const QRectF rc(c.x() - ps / 2, centerY - ps / 2, ps, ps);
    p->drawRect(rc);
    QFont pf = Theme::fontSmall();
    pf.setBold(true);
    p->setFont(pf);
    p->setPen(alive ? Theme::TextDark : QColor(Qt::white));
    p->drawText(rc, Qt::AlignCenter,
                port == 0 ? QStringLiteral("1") : QStringLiteral("2"));
}

void UtrItem::paintHeader(QPainter *p)
{
    // Шапка — цветом состояния: на связи — светло-зелёная, нет данных —
    // фиолетовая (видно издалека, без чтения мелких подписей)
    if (m_alive) {
        QColor ok = Theme::Ok;
        ok.setAlpha(Theme::isLight() ? 70 : 90);
        p->setBrush(Theme::PanelHi);
        p->setPen(Qt::NoPen);
        p->drawRoundedRect(QRectF(2, 2, W - 4, 38), 4, 4);
        p->setBrush(ok);
    } else {
        p->setBrush(Theme::Magenta);
    }
    p->setPen(Qt::NoPen);
    QPainterPath ph;
    ph.addRoundedRect(QRectF(2, 2, W - 4, 38), 4, 4);
    p->drawPath(ph);

    p->setFont(Theme::fontBig());
    p->setPen(m_alive ? Theme::Text : QColor(Qt::white));
    p->drawText(QRectF(10, 2, W - 118, 38), Qt::AlignVCenter | Qt::AlignLeft,
                m_label);

    // IP УТР — справа в шапке, крупнее (адрес = последний октет IP —
    // отдельной строкой «адр N» не дублируется, он есть в подсказке)
    {
        QFont ipf = Theme::fontSmall();
        ipf.setPixelSize(13);
        p->setFont(ipf);
        p->setPen(m_alive ? Theme::Info.darker(115) : QColor(Qt::white));
        p->drawText(QRectF(W - 112, 2, 90, 38),
                    Qt::AlignVCenter | Qt::AlignRight, utrIp());
    }

    p->setPen(Qt::NoPen);
    p->setBrush(m_alive ? Theme::Ok : Theme::Magenta);
    p->drawEllipse(QPointF(W - 14, 21), 5, 5);

    if (m_alive && m_data.mismatch2cpu()) {
        p->setPen(QPen(Theme::Err, 1.6));
        p->setBrush(Qt::NoBrush);
        p->drawRoundedRect(QRectF(2, 2, W - 4, 38), 4, 4);
    }
}

void UtrItem::paintPower(QPainter *p)
{
    const QRectF cell(8, 42, 30, 22);
    drawBattery(p, cell, m_alive ? Theme::Ok : Theme::Muted,
                m_alive ? 1 : 0);
    QFont pf = Theme::fontSmall();
    pf.setPixelSize(14);
    p->setFont(pf);
    p->setPen(m_alive ? Theme::Text : Theme::Muted);
    p->drawText(QRectF(42, 40, 90, 24), Qt::AlignVCenter | Qt::AlignLeft,
                QStringLiteral("ПИТ ±24 В"));
    p->setPen(Theme::TextDim);
    p->drawText(QRectF(W - 96, 40, 90, 24),
                Qt::AlignVCenter | Qt::AlignRight,
                m_alive ? utr::uptimeString(m_data.maxDevTime())
                        : QStringLiteral("—:—"));
}

void UtrItem::paintChannel(QPainter *p, int idx, const QRectF &rc)
{
    const ChannelPaint &cp = m_ch[idx];
    const bool inactive = !m_settings.channelActive(idx);
    const bool dim = !cp.present;

    p->setBrush(Theme::ChanBg);
    p->setPen(QPen(Theme::Grid, 1));
    p->drawRoundedRect(rc, 3, 3);

    QFont nf = Theme::fontSmall();
    nf.setPixelSize(15);
    nf.setBold(true);
    p->setFont(nf);
    p->setPen(dim ? Theme::Muted : Theme::Text);
    p->drawText(QPointF(rc.left() + 8, rc.top() + 17),
                m_settings.channelName(idx));
    // Единица тока — в строке названия (в плашке тока — только число)
    if ((idx == utr::ChKOk || idx == utr::ChNOn) && m_settings.channelActive(idx)) {
        QFont uf = Theme::fontSmall();
        p->setFont(uf);
        p->setPen(Theme::TextDim);
        p->drawText(QRectF(rc.left() + 8, rc.top() + 3, rc.width() - 22, 16),
                    Qt::AlignVCenter | Qt::AlignRight, QStringLiteral("ток, мА"));
        p->setFont(nf);
    }

    // Неактивная цепь — пометка в строке канала
    if (inactive) {
        p->setPen(Theme::Muted);
        p->drawText(QRectF(rc.left() + 8, rc.top() + 2, rc.width() - 16, 14),
                    Qt::AlignVCenter | Qt::AlignRight,
                    QStringLiteral("линия не активна"));
    }

    if (cp.mismatch) {
        p->setBrush(Theme::Err);
        p->setPen(Qt::NoPen);
        p->drawEllipse(QPointF(rc.right() - 8, rc.top() + 9), 3, 3);
    }

    // Состав ячеек строки канала — как в самом УТР (см. TelemetryTypes.h,
    // состав телеметрии каждого канала прошивки): у цепей К/ОК и Н/ОН есть
    // измеритель тока и шунт, балласт — только у К/ОК; у цепей И/ОИ и ЗС/ОЗС
    // нет ни измерителя тока, ни шунта, ни балласта (замечание оператора).
    // Позиции оставшихся ячеек не меняются.
    const bool metered = (idx == utr::ChKOk || idx == utr::ChNOn);
    const bool ballast = (idx == utr::ChKOk);

    const double y = rc.top() + 22, h = 44;
    const double gap = 5;
    double x = rc.left() + 8;
    const double wU = 34, wD = 32, wI = 50, wS = 24, wB = 24;

    // 1) Направление (поменено местами с напряжением по замечанию
    //    оператора — теперь первое в строке канала)
    QRectF cD(x, y, wD, h);
    p->setPen(QPen(Theme::Grid, 1));
    p->setBrush(Theme::CellBg);
    p->drawRoundedRect(cD, 3, 3);
    const QColor dirColor = dim ? Theme::Muted
                          : (cp.dir == utr::DirRecv ? Theme::Info
                          :  cp.dir == utr::DirTran ? Theme::Fiber : Theme::Muted);
    drawDirection(p, cD, cp.dir, dirColor);

    x += wD + gap;
    // 2) Напряжение. При отсутствии напряжения точка рисуется
    //    СЕРОЙ (Muted) — как точка-покой у направления
    QRectF cU(x, y, wU, h);
    p->setPen(QPen(Theme::Grid, 1));
    p->setBrush(Theme::CellBg);
    p->drawRoundedRect(cU, 3, 3);
    const QColor voltColor = dim ? Theme::Muted
                            : (cp.polarity == 2 ? Theme::Err
                            :  cp.polarity == 0 ? Theme::Muted
                            :  Theme::Ok);
    drawVoltageSign(p, cU.adjusted(2, 4, -3, -4), voltColor, cp.polarity);

    x += wU + gap;
    // 3) Ток, мА — только цепи К/ОК и Н/ОН (у И/ОИ и ЗС/ОЗС измерителя нет)
    if (metered) {
        QRectF cI(x, y, wI, h);
        QColor curBg;
        switch (cp.lvl) {
            case utr::CurNone: curBg = Theme::Muted; break; // «чёрная» ступень
            case utr::CurLo:   curBg = Theme::Info;  break; // малый — синий
            case utr::CurHi:   curBg = Theme::Brown; break; // большой — коричневый
            default:           curBg = QColor(0x2c, 0x34, 0x3e); break;
        }
        p->setPen(QPen(curBg, 1.2));
        p->setBrush(curBg);
        p->drawRoundedRect(cI, 3, 3);
        if (cp.hasCurrent) {
            QFont cf = Theme::fontSmall();
            cf.setPixelSize(17);
            cf.setBold(true);
            const QString v = QString::number(cp.ma, 'f', 1);
            // длинное значение («-142.0») — уменьшить, чтобы влезло в плашку
            while (cf.pixelSize() > 11
                   && QFontMetrics(cf).horizontalAdvance(v) > cI.width() - 4)
                cf.setPixelSize(cf.pixelSize() - 1);
            p->setFont(cf);
            p->setPen(Theme::TextDark);
            p->drawText(cI, Qt::AlignCenter, v);
        } else {
            QFont cf = Theme::fontSmall();
            p->setFont(cf);
            p->setPen(Theme::TextDim);
            p->drawText(cI, Qt::AlignCenter, QStringLiteral("—"));
        }
        x += wI + gap;
    }

    // 4) Шунт — резистор, повёрнутый на 90° (вертикальный зигзаг);
    //    только цепи К/ОК и Н/ОН
    if (metered) {
        QRectF cS(x, y, wS, h);
        p->setPen(QPen(Theme::Grid, 1));
        p->setBrush(Theme::CellBg);
        p->drawRoundedRect(cS, 3, 3);
        drawResistor(p, cS.adjusted(4, 2, -4, -2), cp.shnt && !dim,
                     Theme::Fiber, Theme::IconOff, true);
        x += wS + gap;
    }

    // 5) Балласт — горизонтальный резистор; только цепь К/ОК
    if (ballast) {
        QRectF cB(x, y, wB, h);
        p->setPen(QPen(Theme::Grid, 1));
        p->setBrush(Theme::CellBg);
        p->drawRoundedRect(cB, 3, 3);
        drawResistor(p, cB.adjusted(1, 7, -1, -7), cp.blst && !dim,
                     Theme::Fiber, Theme::IconOff);
    }
}

void UtrItem::paintFooter(QPainter *)
{
    // Раунд 44 (П1): строки «2 CPU», «FSM», «пакетов» с карточки УТР
    // убраны по замечанию оператора (дублировали панель «Сводка»;
    // расхождение 2 CPU по-прежнему видно красной рамкой заголовка,
    // полная трассировка — в подсказке карточки)
}

void UtrItem::rebuildTooltip()
{
    QString html = QStringLiteral(
        "<p style='white-space:pre'><b>%1</b> — адрес %2, %3 %4</p>"
        "<p>наработка: %5<br>пакетов: %6, потеряно сообщений: %7<br>2 CPU: %8</p>")
        .arg(m_label)
        .arg(m_module)
        .arg(utrIp())
        .arg(m_alive ? QString()
                     : QStringLiteral("<span style='color:#e040fb'>данные "
                                      "не приходят (TTL)</span>"))
        .arg(utr::uptimeString(m_data.maxDevTime()))
        .arg(m_data.packets)
        .arg(m_data.seqLost)
        .arg(m_alive ? (m_data.mismatch2cpu()
                        ? QStringLiteral("<span style='color:#ef5350'>"
                                         "расхождение</span>")
                        : (m_data.has2cpuData()
                           ? QStringLiteral("согласованы")
                           : QStringLiteral("н/д (прошивка не шлёт ETH)")))
                     : QStringLiteral("—"));
    for (int i = 0; i < utr::ChCount; ++i) {
        const utr::ChannelData &c = m_data.ch[i];
        // Состав подсказки повторяет состав ячеек строки канала (как в
        // самом УТР): у К/ОК — все параметры; у Н/ОН нет балласта; у
        // И/ОИ и ЗС/ОЗС — только напряжение и направление. Направление
        // указывается перед напряжением (как в строке канала).
        const bool metered = (i == utr::ChKOk || i == utr::ChNOn);
        const bool ballast = (i == utr::ChKOk);
        const utr::Direction dir = c.direction();
        const QString dirTxt = dir == utr::DirRecv
                             ? QStringLiteral("считывает")
                             : (dir == utr::DirTran
                                    ? QStringLiteral("формирует")
                                    : QStringLiteral("покой"));
        const QString sensors = QStringLiteral("PVS %1%2  NVS %3%4")
            .arg(QChar(c.pvsA ? u'+' : u'\u00B7'))
            .arg(QChar(c.pvsB ? u'+' : u'\u00B7'))
            .arg(QChar(c.nvsA ? u'\u2212' : u'\u00B7'))
            .arg(QChar(c.nvsB ? u'\u2212' : u'\u00B7'));
        const QString outs = QStringLiteral("UP %1 UG %2 LP %3 LG %4")
            .arg(c.up ? 1 : 0).arg(c.ug ? 1 : 0).arg(c.lp ? 1 : 0)
            .arg(c.lg ? 1 : 0);
        QString body = QStringLiteral(
            "<hr><b>%1</b>%2 — HAL: %3 / ETH: %4 (сост. %5, режим %6)<br>"
            "направление: LD %7 (%8) · датчики: %9")
            .arg(m_settings.channelName(i))
            .arg(m_settings.channelActive(i)
                 ? QString()
                 : QStringLiteral(" <span style='color:#90a0b0'>(линия "
                                  "не активна)</span>"))
            .arg(utr::statusName(c.halStatus), utr::statusName(c.ethStatus))
            .arg(utr::stateName(c.state), utr::setupName(c.setup))
            .arg(c.ld ? 1 : 0)
            .arg(dirTxt)
            .arg(sensors);
        if (metered)
            body += QStringLiteral("<br>АЦП: A %1, B %2")
                        .arg(c.hasAdc ? QString::number(c.adcA)
                                      : QStringLiteral("—"))
                        .arg(c.hasAdc ? QString::number(c.adcB)
                                      : QStringLiteral("—"));
        body += QStringLiteral("<br>%1").arg(outs);
        if (metered)
            body += QStringLiteral(" | шунт %1").arg(c.shnt ? 1 : 0);
        if (ballast)
            body += QStringLiteral(", балласт %1").arg(c.blst ? 1 : 0);
        html += body;
    }
    setToolTip(html);
}
