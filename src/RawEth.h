#pragma once

// Разбор «сырого» Ethernet-кадра (приём через AF_PACKET, Linux) до
// заголовка IPv4 и UDP.
//
// НАХОДКА ПО ЗАПИСИ ТРАФИКА РЕАЛЬНЫХ УТР (record_utr_2pcs.pcapng, 550
// кадров, 2 устройства): телеметрия УТР отправляется НЕ обычными IPv4-
// кадрами, а в СОБСТВЕННОМ ТУННЕЛЕ ПРОИЗВОДИТЕЛЯ (OUI 00:80:E1):
//
//   MAC получателя: ff:ff:ff:ff:ff:ff (широковещательный)
//   MAC отправителя: 00:80:e1:XX:XX:XX (адрес модуля УТР)
//   EtherType: 0x892F
//   Заголовок туннеля (6 байт):
//     [0..1] длина: 0x1000 | длина внутреннего IP-пакета (проверено на
//            всех 550 кадрах записи: младшие 12 бит = total length IPv4)
//     [2..3] счётчик пакетов туннеля (растёт на 1 у каждого отправителя)
//     [4..5] 0x0800 — «внутри IP»
//   Далее — обычный IPv4-пакет (контрольная сумма заголовка = 0),
//   внутри UDP (контрольная сумма = 0), адрес получателя 255.255.255.255,
//   порт назначения — порт телеметрии (12345). Порт источника — порт
//   обмена FSFB/2 устройства (20001/20002) — сокет прошивки общий.
//
// IP-стек операционной системы кадры с EtherType 0x892F НЕ РАЗБИРАЕТ
// (IPv4 доставляется только из кадров 0x0800) — обычный UDP-сокет
// приложения такие пакеты НЕ ПОЛУЧАЕТ. Поэтому единственный способ приёма
// — «сырой» сокет AF_PACKET (Linux, требуется CAP_NET_RAW: запуск через
// sudo или «setcap cap_net_raw+ep arm_shn») с разбором туннеля в этой программе.
//
// Обычные кадры IPv4 (EtherType 0x0800) также разбираются — они нужны
// пассивному монитору FSFB/2 (зеркалирование трафика коммутатором).

#include <QtGlobal>

#ifdef Q_OS_UNIX
#include <fcntl.h>
#endif

namespace raweth {

// Значимые EtherType
constexpr quint16 EthTypeIp  = 0x0800;  // обычный IPv4
constexpr quint16 EthTypeUtr = 0x892F;  // туннель УТР (OUI 00:80:E1)
// Заголовок туннеля УТР: длина|0x1000, счётчик, «0x0800»
constexpr int UtrHdrSize = 6;

static inline quint16 be16(const quint8 *p)
{
    return quint16((quint16(p[0]) << 8) | quint16(p[1]));
}

static inline quint32 be32(const quint8 *p)
{
    return (quint32(p[0]) << 24) | (quint32(p[1]) << 16)
         | (quint32(p[2]) << 8)  | quint32(p[3]);
}

// Результат разбора Ethernet-кадра: где внутри IPv4-пакет.
struct Ipv4View {
    const quint8 *ip = nullptr;  // начало заголовка IPv4 (nullptr — не IPv4)
    int   size = 0;              // байт от заголовка IPv4 до конца кадра
    bool  utrTunnel = false;     // кадр в туннеле 0x892F
    quint32 utrSeq = 0;          // счётчик пакета туннеля УТР
    // Раунд 44 (П2): lane из HSR-тега (hsr.laneid — бит 0x1000
    // поля multifield). Раунд 46 (инверсия laneid): 0 = LANE_B —
    // кадр пришёл в порт ВОЛС 2, 1 = LANE_A — в порт ВОЛС 1.
    // −1 — тега нет (обычный IPv4) или lane неизвестен. Индекс
    // порта = 1 - hsrLane (переводится в applyLiveBatch)
    int   hsrLane = -1;
};

// Разбор Ethernet II (учёт 802.1Q/QinQ). Возвращает ip=nullptr, если
// кадр не является ни обычным IPv4, ни туннелем УТР с корректной
// структурой (кросс-проверка длины туннеля по total length IPv4).
inline Ipv4View parse(const quint8 *frame, int size)
{
    Ipv4View v;
    if (size < 14)
        return v;                       // короче Ethernet-заголовка
    quint16 etype = be16(frame + 12);
    int off = 14;
    // Стек 802.1Q / QinQ: за каждым тегом следует новый EtherType
    while ((etype == 0x8100 || etype == 0x88a8) && off + 4 <= size) {
        etype = be16(frame + off + 2);
        off += 4;
    }
    const quint8 *ip = nullptr;
    if (etype == EthTypeIp) {
        ip = frame + off;               // обычный IPv4-кадр
    } else if (etype == EthTypeUtr) {
        // Туннель УТР: [длина|lane|netid][счётчик][0x0800] + IPv4.
        // multifield: net_id (биты 15..13) | lane (бит 12) | size (11..0)
        if (off + UtrHdrSize > size)
            return v;
        if (be16(frame + off + 4) != EthTypeIp)
            return v;                   // внутри туннеля не IPv4
        const quint16 lenFlag = be16(frame + off);
        v.hsrLane = (lenFlag & 0x1000) ? 1 : 0;   // lane из тега
        ip = frame + off + UtrHdrSize;
        // Проверка заголовка IPv4 и кросс-проверка длины: младшие 12 бит
        // поля длины туннеля = total length IPv4 (выполнено во всех
        // кадрах реальной записи). Несовпадение — кадр не наш формат.
        if (size - (off + UtrHdrSize) < 20 || (ip[0] >> 4) != 4)
            return v;
        if (be16(ip + 2) != (lenFlag & 0x0fff))
            return v;
        v.utrTunnel = true;
        v.utrSeq = be16(frame + off + 2);
    } else {
        return v;                       // чужой EtherType
    }
    v.ip = ip;
    v.size = size - int(ip - frame);
    return v;
}

// Разбор IPv4 → UDP (внутри Ipv4View). Возвращает false, если внутри
// не UDP или заголовки не умещаются. Поля длины ограничиваются
// фактическим размером кадра (обрезанный захват не ломает разбор).
struct UdpView {
    quint16 srcPort = 0, dstPort = 0;
    const quint8 *payload = nullptr;
    int payloadLen = 0;
    quint32 srcIp = 0, dstIp = 0;       // сетевой порядок байт
};
inline bool toUdp(const Ipv4View &v, UdpView &out)
{
    if (!v.ip || v.size < 20)
        return false;
    const quint8 *ip = v.ip;
    if ((ip[0] >> 4) != 4)
        return false;
    const int ihl = (ip[0] & 0x0f) * 4;
    if (ihl < 20 || v.size < ihl + 8)
        return false;
    if (ip[9] != 17)
        return false;                   // не UDP
    const quint8 *u = ip + ihl;
    out.srcPort = be16(u);
    out.dstPort = be16(u + 2);
    const quint16 ulen = be16(u + 4);
    if (ulen < 8)
        return false;
    const int avail = v.size - ihl;     // фактические байты UDP в кадре
    const int udpLen = qMin<int>(ulen, avail);
    if (udpLen < 8)
        return false;
    out.payload = u + 8;
    out.payloadLen = udpLen - 8;
    out.srcIp = be32(ip + 12);
    out.dstIp = be32(ip + 16);
    return true;
}

#ifdef Q_OS_UNIX
// Перевести дескриптор в НЕБЛОКИРУЮЩИЙ режим (POSIX).
// КРИТИЧНО для сырых сокетов приёма (AF_PACKET): QSocketNotifier
// сообщает только о НАЛИЧИИ данных, а цикл чтения в слоте останавливается
// по признаку «очередь пуста». На БЛОКИРУЮЩЕМ сокете read() вместо
// «очередь пуста» ЖДЁТ следующий кадр: при живом трафике слот
// подолгу не возвращает управление потоку интерфейса (фризы при
// перемещении по схеме), а после прекращения трафика блокируется
// НАВСЕГДА — приложение «намертво повисает» вместе с таймером TTL.
inline bool setNonBlocking(int fd)
{
    const int fl = ::fcntl(fd, F_GETFL, 0);
    if (fl < 0)
        return false;
    return ::fcntl(fd, F_SETFL, fl | O_NONBLOCK) == 0;
}
#endif

} // namespace raweth
