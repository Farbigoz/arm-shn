#include "UtrMiniItem.h"
#include "Theme.h"
#include "UtrItem.h"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QtGlobal>

UtrMiniItem::UtrMiniItem(int module, const QString &label,
                           QGraphicsItem *parent)
    : QGraphicsItem(parent)
    , m_module(module)
    , m_label(label)
{
    setFlags(flags() | ItemIsSelectable);
    setToolTip(QStringLiteral(
                   "<b>%1</b> (адрес %2)<br>Вид «Схема с подключениями»: "
                   "порты ВОЛС и состояние УТР.<br>Полная диагностика "
                   "каналов — вид «Мнемосхема».")
                   .arg(m_label, utrIp()));
}

QRectF UtrMiniItem::boundingRect() const
{
    // Запас слева/справа — под квадраты портов ВОЛС «1»/«2»
    return QRectF(-30, -4, W + 60, H + 8);
}

void UtrMiniItem::setState(bool alive, const QString &ip)
{
    m_alive = alive;
    m_ip = ip;
    prepareGeometryChange();
    update();
}

void UtrMiniItem::setPortAlive(bool port1, bool port2)
{
    m_portAlive[0] = port1;
    m_portAlive[1] = port2;
    update();
}

QString UtrMiniItem::utrIp() const
{
    if (!m_ip.isEmpty())
        return m_ip;
    // Сеть УТР — 10.250.0.0/24, адрес = последний октет
    return QStringLiteral("10.250.0.%1").arg(m_module);
}

void UtrMiniItem::paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *)
{
    p->setRenderHint(QPainter::Antialiasing, true);

    const QRectF box(0, 0, W, H);
    const QColor frame = !m_alive ? Theme::Magenta : Theme::Frame;
    p->setBrush(Theme::Panel);
    p->setPen(QPen(frame, m_alive ? 1.4 : 2.4));
    p->drawRoundedRect(box, 6, 6);

    // Название УТР (Раунд 48: ширина 100 — шрифт названия меньше,
    // чтобы «УТР 1» влезало без обрезки)
    QFont f = Theme::fontSmall();
    f.setBold(true);
    p->setFont(f);
    p->setPen(Theme::Text);
    const QFontMetrics fm(f);
    QString label = m_label;
    if (fm.horizontalAdvance(label) > W - 10)
        label = fm.elidedText(label, Qt::ElideMiddle, int(W) - 10);
    p->drawText(QRectF(5, 3, W - 10, 18), Qt::AlignVCenter | Qt::AlignLeft,
                label);

    // Состояние: «в сети» (зелёный) / «нет данных» (magenta)
    QString stateText;
    QColor stateColor;
    if (m_alive) {
        stateText = QStringLiteral("в сети");
        stateColor = Theme::Ok;
    } else {
        stateText = QStringLiteral("нет данных");
        stateColor = Theme::Magenta;
    }
    p->setBrush(stateColor);
    p->setPen(Qt::NoPen);
    p->drawEllipse(QPointF(10, 48), 4, 4);
    QFont sf = Theme::fontTiny();
    p->setFont(sf);
    p->setPen(stateColor);
    p->drawText(QRectF(17, 40, W - 20, 16), Qt::AlignVCenter | Qt::AlignLeft,
                stateText);

    // Адрес — серым, под состоянием
    QFont af = Theme::fontTiny();
    p->setFont(af);
    p->setPen(Theme::TextDim);
    p->drawText(QRectF(5, 56, W - 10, 16), Qt::AlignVCenter | Qt::AlignLeft,
                utrIp());

    // Порты ВОЛС: квадраты с номером, врезанные в рамку (слева «1»,
    // справа «2»; laneid инвертирован — Раунд 46). Отрисовка — общий
    // helper UtrItem::drawFiberPort (v1.0.4)
    for (int port = 0; port < 2; ++port)
        UtrItem::drawFiberPort(p, port, W, PortY, m_alive && m_portAlive[port]);
}
