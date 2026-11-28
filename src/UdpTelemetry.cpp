#include "UdpTelemetry.h"
#include "RawEth.h"

#include <QDateTime>
#include <QNetworkDatagram>
#include <QtGlobal>

#include <cerrno>
#include <cstring>

#ifdef Q_OS_LINUX
#include <QNetworkInterface>
#include <QSocketNotifier>

#include <arpa/inet.h>
#include <cstring>
#include <net/ethernet.h>
#include <netpacket/packet.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

UdpTelemetry::UdpTelemetry(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<TelemetryBatch>();
    qRegisterMetaType<udiag::Schema>();
}

UdpTelemetry::~UdpTelemetry()
{
    stop();
}

bool UdpTelemetry::start(const QHostAddress &localAddr, quint16 port)
{
    stop();
    m_sock = new QUdpSocket(this);
    // ShareAddress — чтобы несколько экземпляров АРМ могли слушать одновременно.
    if (!m_sock->bind(localAddr, port,
                      QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
        m_sock->deleteLater();
        m_sock = nullptr;
        return false;
    }
    connect(m_sock, &QUdpSocket::readyRead,
            this, &UdpTelemetry::readPending);
    m_boundAddr = localAddr;
    m_port = port;
    m_rateMarkMs = QDateTime::currentMSecsSinceEpoch();
    return true;
}

// Сырой сокет AF_PACKET с фильтром по EtherType 0x892F: ядро доставляет
// в сокет ТОЛЬКО кадры туннеля УТР (обычный трафик интерфейса сюда не
// попадает — фильтр по протоколу сокета). Привязка к конкретному
// интерфейсу — если задан; без имени — приём со всех интерфейсов.
bool UdpTelemetry::startRaw(const QString &ifname)
{
#ifdef Q_OS_LINUX
    if (m_port == 0) {
        emit warning(QStringLiteral(
            "Телеметрия: сырой сокет открывается до start() — "
            "порт телеметрии неизвестен"));
        return false;
    }
    // Закрыть предыдущий сырой сокет, если был открыт
    if (m_rawNotifier) {
        m_rawNotifier->setEnabled(false);
        m_rawNotifier->deleteLater();
        m_rawNotifier = nullptr;
    }
    if (m_rawFd >= 0) {
        ::close(m_rawFd);
        m_rawFd = -1;
    }
    const int fd = ::socket(AF_PACKET, SOCK_RAW, htons(raweth::EthTypeUtr));
    if (fd < 0) {
        emit warning(QStringLiteral(
            "Туннель УТР (EtherType 0x892F) не принимается: не удалось "
            "открыть сырой сокет (нужен CAP_NET_RAW: запустите через "
            "sudo или выполните «setcap cap_net_raw+ep arm_shn»)"));
        return false;
    }
    // НЕБЛОКИРУЮЩИЙ режим обязателен: слот чтения завершается по
    // «очередь пуста» (read() → −1/EAGAIN). Блокирующий сокет заморозил
    // бы поток интерфейса в ожидании следующего кадра (фризы, а после
    // прекращения трафика — полное зависание, см. raweth::setNonBlocking).
    if (!raweth::setNonBlocking(fd)) {
        ::close(fd);
        emit warning(QStringLiteral(
            "Туннель УТР: не удалось перевести сырой сокет в неблокирующий "
            "режим (%1)").arg(QString::fromLocal8Bit(strerror(errno))));
        return false;
    }
    if (!ifname.isEmpty()) {
        const QNetworkInterface ni = QNetworkInterface::interfaceFromName(ifname);
        if (!ni.isValid()) {
            ::close(fd);
            emit warning(QStringLiteral(
                "Туннель УТР: интерфейс %1 не найден").arg(ifname));
            return false;
        }
        sockaddr_ll sll;
        std::memset(&sll, 0, sizeof(sll));
        sll.sll_family = AF_PACKET;
        sll.sll_protocol = htons(raweth::EthTypeUtr);
        sll.sll_ifindex = ni.index();
        if (::bind(fd, reinterpret_cast<sockaddr *>(&sll), sizeof(sll)) < 0) {
            ::close(fd);
            emit warning(QStringLiteral(
                "Туннель УТР: ошибка привязки к интерфейсу %1").arg(ifname));
            return false;
        }
    }
    m_rawFd = fd;
    m_rawBuf.resize(65536);
    m_rawNotifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    connect(m_rawNotifier, &QSocketNotifier::activated,
            this, &UdpTelemetry::readRaw);
    return true;
#else
    Q_UNUSED(ifname);
    emit warning(QStringLiteral(
        "Туннель УТР (EtherType 0x892F) принимается только в сборке под "
        "Linux; реальные УТР используют нестандартный EtherType, который "
        "IP-стек Windows не доставляет обычным сокетам"));
    return false;
#endif
}

bool UdpTelemetry::isRawActive() const
{
#ifdef Q_OS_LINUX
    return m_rawFd >= 0;
#else
    return false;
#endif
}

void UdpTelemetry::stop()
{
    if (m_sock) {
        m_sock->deleteLater();
        m_sock = nullptr;
    }
#ifdef Q_OS_LINUX
    if (m_rawNotifier) {
        m_rawNotifier->setEnabled(false);
        m_rawNotifier->deleteLater();
        m_rawNotifier = nullptr;
    }
    if (m_rawFd >= 0) {
        ::close(m_rawFd);
        m_rawFd = -1;
    }
#endif
}

void UdpTelemetry::readPending()
{
    if (!m_sock) return;
    while (m_sock->hasPendingDatagrams()) {
        QNetworkDatagram dg = m_sock->receiveDatagram(65536);
        if (dg.data().isEmpty()) continue;
        ++m_datagrams;
        // Сырой дейтаграмм для записи захвата .umrec: адреса — из
        // QNetworkDatagram (IPv4 в a<<24|b<<16|c<<8|d)
        const QHostAddress ha = dg.senderAddress();
        quint32 srcIp = 0;
        if (ha.protocol() == QAbstractSocket::IPv4Protocol)
            srcIp = ha.toIPv4Address();   // a<<24|b<<16|c<<8|d (как unimon)
        emit rawDatagram(dg.data(), srcIp,
                         quint16(dg.senderPort()),
                         quint16(dg.destinationPort()));
        consumeDatagram(dg.data(), -1);
    }
}

// (Linux) чтение кадров туннеля УТР из сырого сокета.
void UdpTelemetry::readRaw()
{
#ifdef Q_OS_LINUX
    // Читаем из дескриптора, который отслеживает ЭТОТ нотификатор:
    // m_rawFd мог уже смениться (перезапуск сети — смена адаптера, замена
    // конфигурации), а освободившийся номер мог быть тут же занят другим
    // файлом — чтение «чужого» дескриптора исключено. Сокет неблокирующий:
    // пустая очередь → read() немедленно возвращает −1/EAGAIN и цикл
    // завершается, поток интерфейса НИКОГДА не ждёт следующий кадр.
    const int fd = m_rawNotifier ? int(m_rawNotifier->socket()) : -1;
    if (fd < 0) return;
    for (int guard = 0; guard < 64; ++guard) {
        const ssize_t n = ::read(fd, m_rawBuf.data(), m_rawBuf.size());
        if (n <= 0) break;               // EAGAIN — очередь пуста
        processRawFrame(reinterpret_cast<const quint8 *>(m_rawBuf.constData()),
                        int(n));
    }
#endif
}

// Разбор одного Ethernet-кадра: принимаются только кадры туннеля УТР
// (EtherType 0x892F) с UDP-дейтаграммой телеметрии на настроенный порт.
// Обычные IPv4-кадры приходят в QUdpSocket — здесь они игнорируются
// (защита от двойного учёта одного и того же пакета).
bool UdpTelemetry::processRawFrame(const quint8 *frame, int size)
{
    const raweth::Ipv4View v = raweth::parse(frame, size);
    if (!v.ip || !v.utrTunnel)
        return false;                     // не туннель УТР
    raweth::UdpView u;
    if (!raweth::toUdp(v, u))
        return false;                     // внутри не UDP
    if (u.dstPort != m_port)
        return false;                     // не телеметрия (порт назначения)
    ++m_datagrams;
    ++m_rawDatagrams;
    // Сырой дейтаграмм для архива — одна копия кадра HSR из двух
    if (!hsrDuplicate(u.srcIp, quint16(v.utrSeq)))
        emit rawDatagram(QByteArray(reinterpret_cast<const char *>(u.payload),
                                    u.payloadLen),
                         u.srcIp, u.srcPort, u.dstPort);
    else
        ++m_hsrDuplicates;
    consumeDatagram(QByteArray(reinterpret_cast<const char *>(u.payload),
                               u.payloadLen), v.hsrLane);
    return true;
}

// Вторая копия кадра HSR (тот же отправитель и счётчик туннеля среди
// последних 64 кадров этого отправителя). Копии приходят почти подряд,
// окна в 64 кадра хватает с большим запасом.
bool UdpTelemetry::hsrDuplicate(quint32 srcIp, quint16 seq)
{
    HsrSeen &w = m_hsrSeen[srcIp];
    for (int i = 0; i < w.count; ++i)
        if (w.seq[i] == seq)
            return true;
    w.seq[w.pos] = seq;
    w.pos = (w.pos + 1) % 64;
    if (w.count < 64)
        ++w.count;
    return false;
}

void UdpTelemetry::feedMessage(const QByteArray &payload)
{
    // Воспроизведение .umrec: разбор БЕЗ счётчиков приёма и БЕЗ
    // rawDatagram (файл не должен сам в себя записываться)
    TelemetryBatch batch;
    const quint8 *raw = reinterpret_cast<const quint8 *>(payload.constData());
    const int rawSize = payload.size();
    consumeUdiag(raw, rawSize, batch, -1);
    m_badLines += quint64(qMax(0, batch.badLines));
    if (!batch.lines.isEmpty())
        emit batchReady(batch);
}

void UdpTelemetry::consumeDatagram(const QByteArray &payload, int hsrLane)
{
    // hsrLane (Раунд 44 П2): lane HSR-тега кадра, из которого пришёл
    // дейтаграмм. Раунд 46 (инверсия laneid): 0 — порт ВОЛС 2,
    // 1 — порт ВОЛС 1, −1 — без тега
    TelemetryBatch batch;
    // Только udiag v2 (магия 0xD5 0xB7). Прочее — мусор (старый
    // текстовый протокол v1.0.x поддержкой снят) и уходит в badLines.
    const quint8 *raw = reinterpret_cast<const quint8 *>(payload.constData());
    const int rawSize = payload.size();
    consumeUdiag(raw, rawSize, batch, hsrLane);
    m_badLines += quint64(qMax(0, batch.badLines));

    // Скользящая оценка скорости (каждую секунду)
    m_rateDgAccum++;
    m_rateLinesAccum += quint64(qMax(0, batch.totalLines));
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_rateMarkMs == 0)
        m_rateMarkMs = now;
    if (now - m_rateMarkMs >= 1000) {
        const double sec = double(now - m_rateMarkMs) / 1000.0;
        m_rateDg    = double(m_rateDgAccum) / sec;
        m_rateLines = double(m_rateLinesAccum) / sec;
        m_rateMarkMs = now;
        m_rateDgAccum = 0;
        m_rateLinesAccum = 0;
    }

    if (!batch.lines.isEmpty())
        emit batchReady(batch);
}

// --- udiag v2 (прошивка v1.0.3+) ------------------------------------------

const udiag::Schema &UdpTelemetry::schemaOf(int source) const
{
    static const udiag::Schema kEmpty;
    const auto it = m_schemas.constFind(source);
    return (it != m_schemas.constEnd()) ? it.value() : kEmpty;
}

bool UdpTelemetry::udiagSchemaKnown(int source) const
{
    // Схема собрана и разобрана: таблицы записей заполнены, накопитель
    // частей сброшен (chunks пуст)
    const auto it = m_schemas.constFind(source);
    return it != m_schemas.constEnd() && it->parts > 0
        && it->records.isEmpty() == false && it->chunks.isEmpty();
}

QString UdpTelemetry::udiagDeviceName(int source) const
{
    const auto it = m_schemas.constFind(source);
    return (it != m_schemas.constEnd()) ? it->deviceName : QString();
}

int UdpTelemetry::udiagSchemasReceived() const
{
    int n = 0;
    for (auto it = m_schemas.constBegin(); it != m_schemas.constEnd(); ++it)
        if (!it->records.isEmpty() && it->chunks.isEmpty())
            ++n;
    return n;
}

bool UdpTelemetry::consumeUdiag(const quint8 *data, int size,
                                TelemetryBatch &batch, int hsrLane)
{
    udiag::Message msg;
    if (!udiag::peek(data, size, msg)) {
        ++batch.badLines;
        return false;
    }
    batch.totalLines = 1;                    // одно сообщение в дейтаграмме

    if (msg.type == udiag::MsgSchema) {
        udiag::Schema &s = m_schemas[int(msg.source)];
        const bool wasAssembled = !s.records.isEmpty();
        const int rc = udiag::feedSchemaPart(msg, s);
        if (rc < 0) {
            // Сборка сломалась (хеш не сошёлся): накопитель частей уже
            // сброшен внутри feedSchemaPart — следующая серия соберётся
            ++batch.badLines;
        } else if (!wasAssembled && !s.records.isEmpty()) {
            // Схема только что собрана — сообщаем (захват .umrec впишет
            // её в начало файлов, как knownSchemas() unimon)
            emit schemaArrived(int(msg.source));
        }
        return true;                          // схема не даёт строк данных
    }

    // Данные: нужна собранная схема этого источника
    const auto it = m_schemas.constFind(int(msg.source));
    if (it == m_schemas.constEnd() || it->records.isEmpty()) {
        // Схема ещё не пришла/не собрана — пропускаем (прибор шлёт её
        // каждые 2 с, разбор начнётся максимум через пару секунд)
        return false;
    }
    QList<udiag::Item> items;
    if (!udiag::parseData(msg, *it, items)) {
        ++batch.badLines;
        return false;
    }

    const quint32 devTimeMs = quint32(msg.timeUs / 1000);
    // АДРЕС УТР = source + 1. Прошивка v1.0.3 шлёт в source НОМЕР УТР
    // С НУЛЯ (utr_config.curr_index, см. hardcode_cfg.h: 0..11), а MAC
    // и IP при этом = index+1 (00:80:e1:01..0c, 10.250.0.1..12), и имя
    // устройства в схеме — «UTR <index>/A». Адрес в сети и на схеме —
    // на единицу больше номера источника.
    const int module = int(msg.source) + 1;
    // Имя устройства — из собранной схемы («UTR <index>/A»)
    const QString devName = it->deviceName;
    for (const udiag::Item &item : items) {
        TelemetryBatch::UdiagLine line;
        line.module = module;
        line.deviceName = devName;
        line.hsrLane = hsrLane;      // lane кадра (Раунд 44 П2)
        line.msgSeq = int(msg.seq);
        if (!udiagToLine(*it, item, line)) {
            ++batch.badLines;
            continue;
        }
        line.devTimeMs = quint32(item.timeUs / 1000);
        batch.lines.append(line);
    }
    Q_UNUSED(devTimeMs);
    return !batch.lines.isEmpty();
}

// Запись udiag -> UdiagLine: имена полей берутся ИЗ СХЕМЫ (прошивка
// может изменить состав — тогда лягут только совпавшие имена).
// Время записи (для devTime): header для записей без метки.
bool UdpTelemetry::udiagToLine(const udiag::Schema &s, const udiag::Item &it,
                               TelemetryBatch::UdiagLine &out)
{
    const udiag::RecordDesc *rec = s.record(it.recId);
    if (rec == nullptr)
        return false;
    // Имя записи: каналы УТР известны, LOGIC — логика; прочие записи
    // (расширения будущих прошивок) пропускаем
    static const char *kChNames[utr::ChCount] = {"K_OK", "N_ON", "I_OI", "ZS_OZS"};
    int chIdx = -1;
    for (int i = 0; i < utr::ChCount; ++i)
        if (rec->name == QLatin1String(kChNames[i]))
            chIdx = i;
    const bool isLogic = rec->name == QLatin1String("LOGIC");
    if (chIdx < 0 && !isLogic)
        return false;                        // не известная АРМу запись

    // Достаём значения полей по именам из схемы
    const udiag::FieldDesc *fd[32];
    int nFields = 0;
    for (int id : rec->fields) {
        if (id >= 0 && id < s.fields.size() && nFields < 32)
            fd[nFields++] = &s.fields.at(id);
    }
    auto fieldByName = [&](const char *name) -> const udiag::FieldDesc * {
        const QString n = QLatin1String(name);
        for (int i = 0; i < nFields; ++i)
            if (fd[i]->name == n)
                return fd[i];
        return nullptr;
    };
    auto uintOf = [&](const char *name) -> int {
        const udiag::FieldDesc *f = fieldByName(name);
        if (f == nullptr)
            return 0;
        quint64 v = 0;
        double d = 0;
        QString t;
        if (!udiag::fieldValue(it.payload, *f, v, d, t))
            return 0;
        return f->scaled ? int(d) : int(v);
    };

    if (isLogic) {
        out.chIdx = -1;
        out.fsmId = uintOf("FSM_ID");
        out.fsm = uintOf("FSM");
        out.fsmLine = uintOf("FSM_LINE");
        out.rstLocal = quint32(uintOf("RST_LOCAL"));
        out.rstRemote = quint32(uintOf("RST_REMOTE"));
        out.rstDone = quint32(uintOf("RST_DONE"));
        out.wdState = uintOf("WD_STATE");
        out.lockCnt = uintOf("LOCK_CNT");
        out.hasResets = fieldByName("RST_LOCAL") != nullptr;
        return true;
    }

    out.chIdx = chIdx;
    utr::ChannelData &d = out.data;
    // Поля второго процессора: прошивка v1.0.3 их НЕ шлёт (в схеме они
    // есть, в данных всегда 0). Признак — поле ETH_STATUS реально
    // установлено записью (не «отсутствует и не 0»), т.е. прошивка v1.0.4+
    // начала их выставлять. Схема от v1.0.3 содержит поле, поэтому
    // проверяем наличие поля в схеме И ненулевое значение: ноль от
    // отсутствия и ноль от «unkn» неразличимы, но живой второй CPU
    // рано или поздно шлёт не-unkn. Достаточно надёжный маркер —
    // ETH_STATUS != 0 хотя бы в одной записи сессии: помечено hasEth.
    const bool ethInSchema = fieldByName("ETH_STATUS") != nullptr;
    d.halStatus = uintOf("HAL_STATUS");
    d.ethStatus = uintOf("ETH_STATUS");
    d.halState  = uintOf("HAL_STATE");
    d.ethState  = uintOf("ETH_STATE");
    d.hasEth    = ethInSchema && (d.ethStatus != 0 || d.ethState != 0);
    d.state     = uintOf("STATE");
    d.setup     = uintOf("SETUP");
    d.up = uintOf("UP") != 0;
    d.ug = uintOf("UG") != 0;
    d.lp = uintOf("LP") != 0;
    d.lg = uintOf("LG") != 0;
    d.ld = uintOf("LD") != 0;
    d.shnt = uintOf("SHNT") != 0;
    d.blst = uintOf("BLST") != 0;
    d.pvsA = uintOf("PVS_A") != 0;
    d.nvsA = uintOf("NVS_A") != 0;
    d.pvsB = uintOf("PVS_B") != 0;
    d.nvsB = uintOf("NVS_B") != 0;
    d.rawPvs = uintOf("RPVS_A") != 0;
    d.rawNvs = uintOf("RNVS_A") != 0;
    const udiag::FieldDesc *fa = fieldByName("ADC_A");
    const udiag::FieldDesc *fb = fieldByName("ADC_B");
    if (fa != nullptr) {
        quint64 v = 0;
        double dd = 0;
        QString tt;
        if (udiag::fieldValue(it.payload, *fa, v, dd, tt)) {
            if (fa->type == udiag::TypeInt && fa->bitWidth <= 16) {
                // int16 со знаком: расширяем знак вручную (0..0xFFFF → ±)
                const quint16 raw16 = quint16(v & 0xFFFF);
                d.adcA = (raw16 & 0x8000u) ? int(raw16) - 0x10000 : int(raw16);
            } else {
                d.adcA = int(v);
            }
            d.hasAdc = true;
        }
    }
    if (fb != nullptr) {
        quint64 v = 0;
        double dd = 0;
        QString tt;
        if (udiag::fieldValue(it.payload, *fb, v, dd, tt)) {
            if (fb->type == udiag::TypeInt && fb->bitWidth <= 16) {
                const quint16 raw16 = quint16(v & 0xFFFF);
                d.adcB = (raw16 & 0x8000u) ? int(raw16) - 0x10000 : int(raw16);
            } else {
                d.adcB = int(v);
            }
        }
    }
    return true;
}
