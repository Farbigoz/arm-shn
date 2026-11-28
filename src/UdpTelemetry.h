#pragma once

// Приём и разбор UDP-телеметрии УТР: ДВОИЧНЫЙ формат udiag v2
// (прошивка v1.0.3) на порту 12345. Сообщения начинаются с магии
// 0xD5 0xB7 — см. Udiag.h. Прибор рассылает схему каждые 2 с (части
// подряд), данные — по изменению не чаще 10 мс и полным пакетом каждые
// 200 мс. Записи каналов и логики разбираются СТРОГО ПО ПРИСЛАННОЙ
// СХЕМЕ (имена полей не зашиты в АРМ). Данные до первой схемы не
// разбираются. Прежний текстовый протокол v1.0.x (строки «TIME=…»)
// ПОДДЕРЖКИ БОЛЬШЕ НЕ ИМЕЕТ: дейтаграммы без магии udiag считаются
// мусором и считаются в badLines.
//
// ДВА ПУТИ ПРИЁМА:
//  1) обычный QUdpSocket (bind на адрес адаптера/0.0.0.0) — работает
//     с эмулятором и любым источником, шлющим ОБЫЧНЫЙ IPv4/UDP
//     (EtherType 0x0800);
//  2) (Linux) «сырой» сокет AF_PACKET с фильтром EtherType 0x892F —
//     РЕАЛЬНЫЕ УТР передают телеметрию в собственном туннеле
//     (см. RawEth.h), который IP-стек ОС не разбирает; сырой сокет —
//     единственный способ её принять. Требуется CAP_NET_RAW (запуск
//     через sudo или «setcap cap_net_raw+ep arm_shn»).
// Дублирования нет: обычные IPv4-кадры приходят только в QUdpSocket
// (сырой сокет фильтруется по 0x892F), кадры туннеля — только в сырой
// сокет (IP-стек их отбрасывает).

#include "TelemetryTypes.h"
#include "Udiag.h"

#include <QHash>
#include <QHostAddress>
#include <QObject>
#include <QUdpSocket>

class QSocketNotifier;

// Пакет разобранных записей одного udiag-дейтаграмма
struct TelemetryBatch {
    // Поля по схеме, имена полей — ключи таблицы
    struct UdiagLine {
        int module = 0;
        QString deviceName;          // имя из схемы («UTR 0/A»)
        int chIdx = -1;              // -1 = логика
        // Раунд 44 (П2): lane HSR-тега кадра, из которого пришла
        // запись (−1 — кадр без тега / через UDP-сокет). Раунд 46:
        // laneid 0 = порт ВОЛС 2, laneid 1 = порт ВОЛС 1 (инверсия
        // в индекс порта — в applyLiveBatch)
        int hsrLane = -1;
        utr::ChannelData data;
        // Логика (запись LOGIC)
        int fsmId = 0, fsm = 0, fsmLine = 0;
        quint32 rstLocal = 0, rstRemote = 0, rstDone = 0;
        int wdState = 0, lockCnt = 0;
        bool hasResets = false;
        quint32 devTimeMs = 0;       // TIME записи (перевёрнуто в мс)
        int msgSeq = 0;              // SEQ сообщения udiag (заголовок)
    };
    QList<UdiagLine> lines;           // записи каналов и логики
    int totalLines = 0;
    int badLines    = 0;
};

class UdpTelemetry : public QObject {
    Q_OBJECT
public:
    explicit UdpTelemetry(QObject *parent = nullptr);
    ~UdpTelemetry() override;

    bool start(const QHostAddress &localAddr, quint16 port);
    // (Linux) приём туннеля УТР (EtherType 0x892F) сырым сокетом AF_PACKET.
    // ifname — интерфейс; пустая строка = все интерфейсы (без bind).
    // Вызывать ПОСЛЕ start() (нужен номер порта телеметрии).
    bool startRaw(const QString &ifname);
    void stop();
    bool isActive() const { return m_sock != nullptr; }
    bool isRawActive() const;
    QHostAddress boundAddress() const { return m_boundAddr; }
    quint16 boundPort() const { return m_port; }

    quint64 datagrams() const { return m_datagrams; }
    quint64 rawDatagrams() const { return m_rawDatagrams; } // из туннеля УТР
    quint64 badLines() const { return m_badLines; }
    double  datagramsPerSec() const { return m_rateDg; }
    double  linesPerSec() const { return m_rateLines; }

    // udiag: собранная схема источника (пустая, если не собрана)
    const udiag::Schema &schemaOf(int source) const;
    // udiag: принята ли схема от источника (и имя устройства)
    bool udiagSchemaKnown(int source) const;
    QString udiagDeviceName(int source) const;
    int udiagSchemasReceived() const;     // источников со схемой

    // Обработка одного Ethernet-кадра «извне» (автотесты, --replay-pcap):
    // тот же путь, что и живой приём из сырого сокета. Возвращает true,
    // если кадр оказался туннелем УТР с телеметрией на настроенный порт
    // (дейтаграмма учтена и разобрана).
    bool processRawFrame(const quint8 *frame, int size);
    // Прогон ОДНОГО udiag-сообщения через разбор (воспроизведение
    // .umrec): датаграмма НЕ считается в счётчиках приёма и НЕ эмитит
    // rawDatagram (иначе воспроизводимый файл писался бы в захват).
    // batchReady эмитится как обычно (тот же путь, что живой приём).
    void feedMessage(const QByteArray &payload);

signals:
    void batchReady(const TelemetryBatch &batch);
    void warning(const QString &msg);
    // Схема источника собрана (после сборки всех частей): source — номер
    // источника udiag. Для вписывания известных схем в захват .umrec.
    void schemaArrived(int source);
    // Сырой udiag-дейтаграмм ДО разбора — для записи захвата .umrec
    // (формат unimon). srcIp — сетевой порядок байт (a<<24|b<<16|c<<8|d).
    void rawDatagram(const QByteArray &payload, quint32 srcIp,
                     quint16 srcPort, quint16 dstPort);

private slots:
    void readPending();
    void readRaw();

private:
    // Разбор одного дейтаграмма (payload UDP) и эмиссия batchReady.
    void consumeDatagram(const QByteArray &payload, int hsrLane = -1);
    // udiag: сообщение udiag -> строки TelemetryBatch. true — разобрано.
    bool consumeUdiag(const quint8 *data, int size, TelemetryBatch &batch,
                      int hsrLane = -1);
    // udiag: запись данных по схеме -> UdiagLine (канал или логика).
    static bool udiagToLine(const udiag::Schema &s, const udiag::Item &it,
                            TelemetryBatch::UdiagLine &out);

    QUdpSocket *m_sock = nullptr;
    QHostAddress m_boundAddr;
    quint16 m_port = 0;
    quint64 m_datagrams = 0;
    quint64 m_rawDatagrams = 0;
    // Дубли HSR: каждый кадр приходит дважды (копии A и B с одним
    // счётчиком туннеля). В архив (rawDatagram) идёт только первая
    // копия; разбор видит обе (диагностика обрыва ВОЛС по копиям).
    struct HsrSeen {
        quint16 seq[64];
        int count = 0;
        int pos = 0;
    };
    QHash<quint32, HsrSeen> m_hsrSeen;     // адрес отправителя → окно счётчиков
    bool hsrDuplicate(quint32 srcIp, quint16 seq);
public:
    quint64 hsrDuplicates() const { return m_hsrDuplicates; }
private:
    quint64 m_hsrDuplicates = 0;
    quint64 m_badLines  = 0;
    double  m_rateDg = 0, m_rateLines = 0;
    qint64  m_rateMarkMs = 0;
    quint64 m_rateDgAccum = 0, m_rateLinesAccum = 0;

    // Схемы udiag по источникам (номеру модуля УТР)
    QHash<int, udiag::Schema> m_schemas;

    // Сырой сокет туннеля УТР (Linux)
    int m_rawFd = -1;
    QSocketNotifier *m_rawNotifier = nullptr;
    QByteArray m_rawBuf;
};

Q_DECLARE_METATYPE(TelemetryBatch)
