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
    // Карточка — цветом состояния: на связи — светло-зелёная, нет данных —
    // фиолетовая (видно издалека)
    QColor fill = m_alive ? Theme::Ok : Theme::Magenta;
    fill.setAlpha(m_alive ? (Theme::isLight() ? 45 : 70)
                          : (Theme::isLight() ? 70 : 110));
    p->setBrush(Theme::Panel);
    p->setPen(Qt::NoPen);
    p->drawRoundedRect(box, 6, 6);
    p->setBrush(fill);
    p->setPen(QPen(m_alive ? Theme::Ok : Theme::Magenta, m_alive ? 1.6 : 2.6));
    p->drawRoundedRect(box, 6, 6);

    // Название УТР (Раунд 48: ширина 100 — шрифт названия меньше,
    // чтобы «УТР 1» влезало без обрезки)
    QFont f = Theme::fontNorm();
    f.setBold(true);
    p->setFont(f);
    p->setPen(Theme::Text);
    const QFontMetrics fm(f);
    QString label = m_label;
    if (fm.horizontalAdvance(label) > W - 10)
        label = fm.elidedText(label, Qt::ElideMiddle, int(W) - 10);
    p->drawText(QRectF(6, 3, W - 12, 22), Qt::AlignVCenter | Qt::AlignLeft,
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
    p->drawEllipse(QPointF(11, 31), 4.5, 4.5);
    QFont sf = Theme::fontSmall();
    sf.setBold(true);
    p->setFont(sf);
    p->setPen(stateColor);
    p->drawText(QRectF(19, 22, W - 22, 18), Qt::AlignVCenter | Qt::AlignLeft,
                stateText);

    // Адрес — серым, внизу (под линией портов)
    QFont af = Theme::fontSmall();
    p->setFont(af);
    p->setPen(Theme::TextDim);
    p->drawText(QRectF(6, 58, W - 12, 18), Qt::AlignVCenter | Qt::AlignLeft,
                utrIp());

    // Порты ВОЛС: квадраты с номером, врезанные в рамку (слева «1»,
    // справа «2»; laneid инвертирован — Раунд 46). Отрисовка — общий
    // helper UtrItem::drawFiberPort (v1.0.4)
    for (int port = 0; port < 2; ++port)
        UtrItem::drawFiberPort(p, port, W, PortY, m_alive && m_portAlive[port]);
}
