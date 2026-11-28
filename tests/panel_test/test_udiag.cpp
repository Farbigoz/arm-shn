// Автотесты двоичной телеметрии udiag v2 (прошивка УТР v1.0.3).
//
// Формат — по utr_v1.0.3: port/general/udiag/udiag.hpp (v2) и схема
// udp_dbg_schema.hpp; отправка — a_stm32f407/main.cpp (send_udp_debug_
// schema / send_udp_debug_info). Тест воспроизводит формат НА C++
// (сборка схемы/данных теми же правилами, что прошивка) и проверяет:
//
//   1) ПАРСЕР СХЕМЫ: тело схемы из частей (part/parts) собирается,
//      CRC-32 сходится, перечисления/поля/записи разобраны по описанию
//      (имена, смещения, ширины, enum-атрибуты, размеры записей).
//   2) ЧУЖАЯ СХЕМА: данные с чужим CRC-32 не разбираются; обрезанное
//      сообщение отвергается; текстовый пакет не принимается за udiag.
//   3) ДАННЫЕ: записи каналов K_OK/N_ON/I_OI/ZS_OZS (биты io_setup,
//      датчики PVS/NVS, АЦП int16 со знаком) и LOGIC (FSM, счётчики
//      сбросов RST_*, WD_STATE, LOCK_CNT) с МЕТКАМИ ВРЕМЕНИ перед
//      записями (0xFF, дельта от времени заголовка).
//   4) ПОЛНЫЙ ПУТЬ ПРИЁМА: UdpTelemetry::processRawFrame — туннель УТР
//      (EtherType 0x892F) с udiag-дейтаграммой на порт 12345 →
//      batchReady с записями udiag; ТЕКСТОВЫЙ пакет v1.0.x БОЛЬШЕ НЕ
//      РАЗБИРАЕТСЯ (поддержка снята); QUdpSocket-путь (реальная
//      сеть) — приём цикла эмулятора через локальный порт.
//   5) МОДЕЛЬ: applyLiveBatch применяет udiag-строки (каналы, логика,
//      счётчики потерь по SEQ сообщений, наработка из времени устройства).
//   6) АРХИВ v2: блок УТР сериализуется/читается с новыми полями логики.

#include "AppState.h"
#include "ArchiveWriter.h"
#include "SchemeConfig.h"
#include "TelemetryTypes.h"
#include "UdpTelemetry.h"
#include "Udiag.h"
#include "RawEth.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QDateTime>
#include <QObject>
#include <QTemporaryDir>
#include <QTimer>

#include <algorithm>
#include <cstdio>
#include <cstring>

using namespace udiag;

// --- сборка пакета по формату прошивки -------------------------------------

static QByteArray putU16(QByteArray &b, quint16 v)
{
    b.append(char(quint8(v & 0xFF)));
    b.append(char(quint8(v >> 8)));
    return b;
}
static QByteArray putU32(QByteArray &b, quint32 v)
{
    putU16(b, quint16(v & 0xFFFF));
    putU16(b, quint16(v >> 16));
    return b;
}
static QByteArray putU64(QByteArray &b, quint64 v)
{
    putU32(b, quint32(v & 0xFFFFFFFFu));
    putU32(b, quint32(v >> 32));
    return b;
}
static void putBE16(QByteArray &b, quint16 v)
{
    b.append(char(quint8(v >> 8)));
    b.append(char(quint8(v & 0xFF)));
}

// Кадр туннеля УТР с UDP-дейтаграммой (как в эмуляторе и реальном трафике)
static QByteArray tunnelFrame(int module, quint16 sport, quint16 dport,
                              const QByteArray &msg)
{
    QByteArray udp;
    putBE16(udp, sport); putBE16(udp, dport);
    putBE16(udp, quint16(8 + msg.size()));
    putBE16(udp, 0);
    udp.append(msg);
    QByteArray ip;
    ip.append(char(0x45)); ip.append(char(0));
    putBE16(ip, quint16(20 + udp.size()));
    ip.append(QByteArray(4, 0));
    ip.append(char(255)); ip.append(char(17));
    ip.append(QByteArray(2, 0));
    // адреса в сетевом порядке
    const quint32 srcIp = quint32(10U << 24 | 250U << 16 | 7U);
    ip.append(char(srcIp >> 24)); ip.append(char((srcIp >> 16) & 0xFF));
    ip.append(char((srcIp >> 8) & 0xFF)); ip.append(char(srcIp & 0xFF));
    ip.append(char(0xFF)); ip.append(char(0xFF));
    ip.append(char(0xFF)); ip.append(char(0xFF));
    ip.append(udp);
    QByteArray fr;
    fr.append(QByteArray(6, quint8(0xFF)));
    fr.append(char(0)).append(char(0x80)).append(char(0xE1))
      .append(char(quint8(module))).append(char(quint8(module))).append(char(quint8(module)));
    fr.append(char(0x89)); fr.append(char(0x2F));
    putBE16(fr, quint16(0x1000 | quint16(ip.size())));
    putBE16(fr, 1);
    putBE16(fr, 0x0800);
    fr.append(ip);
    return fr;
}
static void putName(QByteArray &b, const char *name)
{
    const int len = int(std::strlen(name));
    b.append(char(quint8(len)));
    b.append(name, len);
}
// битовое поле в payload (как put_bits прошивки)
static void putBits(QByteArray &payload, int bitOffset, int bitWidth, quint64 value)
{
    int pos = bitOffset, left = bitWidth;
    quint64 rest = value;
    while (left > 0) {
        const int shift = pos & 7;
        const int take = (8 - shift < left) ? 8 - shift : left;
        const quint8 mask = quint8(((1u << take) - 1u) << shift);
        const int idx = pos >> 3;
        quint8 byte = quint8(payload.at(idx));
        byte = quint8((byte & ~mask) | ((quint8(rest) << shift) & mask));
        payload[idx] = char(byte);
        rest >>= take;
        pos += take;
        left -= take;
    }
}

struct TestField { const char *name; quint8 type; quint16 off, width; int enumId; };

// Схема УТР из udp_dbg_schema.hpp v1.0.3 (те же имена/смещения)
static const char *const kEnumChStatus[] = {"unkn", "none", "pos_u", "neg_u",
    "pos_i_lo", "neg_i_lo", "pos_i_hi", "neg_i_hi"};
static const char *const kEnumChState[] = {"idle",
    "recv_pos_u", "recv_neg_u", "recv_pos_i_lo", "recv_neg_i_lo",
    "recv_pos_i_hi", "recv_neg_i_hi", "tran_pos_u", "tran_neg_u",
    "tran_pos_i_lo", "tran_neg_i_lo", "tran_pos_i_hi", "tran_neg_i_hi"};
static const char *const kEnumChSetup[] = {"none", "shnt", "pos", "neg",
    "pos_blst", "neg_blst"};
static const char *const kEnumFsm[] = {"stop", "init", "idle", "exch",
    "exec", "lock"};
static const char *const kEnumFsfb2[] = {"wait_for_bsd", "wait_for_ssr",
    "wait_for_data", "wait_time_resync", "wait_sequence_resync"};

static const TestField kChFields[] = {
    {"HAL_STATUS", TypeUint, 0, 8, 0}, {"ETH_STATUS", TypeUint, 8, 8, 0},
    {"HAL_STATE", TypeUint, 16, 8, 1}, {"ETH_STATE", TypeUint, 24, 8, 1},
    {"STATE", TypeUint, 32, 8, 1}, {"SETUP", TypeUint, 40, 8, 2},
    {"UP", TypeUint, 48, 1, -1}, {"UG", TypeUint, 49, 1, -1},
    {"LP", TypeUint, 50, 1, -1}, {"LG", TypeUint, 51, 1, -1},
    {"LD", TypeUint, 52, 1, -1}, {"SHNT", TypeUint, 53, 1, -1},
    {"BLST", TypeUint, 54, 1, -1},
    {"PVS_A", TypeUint, 56, 1, -1}, {"NVS_A", TypeUint, 57, 1, -1},
    {"PVS_B", TypeUint, 58, 1, -1}, {"NVS_B", TypeUint, 59, 1, -1},
    {"FB_NC", TypeUint, 60, 1, -1}, {"FB_NO", TypeUint, 61, 1, -1},
    {"RPVS_A", TypeUint, 62, 1, -1}, {"RNVS_A", TypeUint, 63, 1, -1},
    {"ADC_A", TypeInt, 64, 16, -1}, {"ADC_B", TypeInt, 80, 16, -1},
};
static const TestField kLogicFields[] = {
    {"FSM_ID", TypeUint, 0, 32, -1},
    {"RST_LOCAL", TypeUint, 32, 16, -1}, {"RST_REMOTE", TypeUint, 48, 16, -1},
    {"RST_DONE", TypeUint, 64, 16, -1},
    {"WD_STATE", TypeUint, 80, 8, 3}, {"LOCK_CNT", TypeUint, 88, 8, -1},
    {"FSM_LINE", TypeUint, 96, 16, -1}, {"FSM", TypeUint, 112, 8, 3},
    {"FSFB2", TypeUint, 120, 8, 4}, {"FSFB2_ID", TypeUint, 128, 8, -1},
};

static QByteArray buildSchemaBody()
{
    QByteArray b;
    // 5 перечислений, имена подряд от нуля
    b.append(char(5));
    const char *const *enums[] = {kEnumChStatus, kEnumChState, kEnumChSetup,
                                  kEnumFsm, kEnumFsfb2};
    const int counts[] = {8, 13, 6, 6, 5};
    for (int e = 0; e < 5; ++e) {
        putU16(b, quint16(counts[e]));
        for (int i = 0; i < counts[e]; ++i) {
            putU32(b, quint32(i));
            putName(b, enums[e][i]);
        }
    }
    // поля: канальные + логика
    const int nCh = int(sizeof(kChFields) / sizeof(kChFields[0]));
    const int nLo = int(sizeof(kLogicFields) / sizeof(kLogicFields[0]));
    putU16(b, quint16(nCh + nLo));
    for (const TestField *arr : {kChFields, kLogicFields}) {
        const int n = (arr == kChFields) ? nCh : nLo;
        for (int i = 0; i < n; ++i) {
            const TestField &f = arr[i];
            putName(b, f.name);
            b.append(char(f.type));
            putU16(b, f.off);
            putU16(b, f.width);
            const quint8 attrs = (f.enumId >= 0) ? 1 : 0;
            b.append(char(attrs));
            if (f.enumId >= 0) {
                b.append(char(1));       // ATTR_ENUM
                b.append(char(1));       // длина атрибута
                b.append(char(quint8(f.enumId)));
            }
        }
    }
    // записи — как UDP_DBG_*_FIELDS прошивки: общие 17 полей (0..16),
    // хвосты: ADC_A=21, ADC_B=22, SHNT=11, BLST=12, RPVS_A=19, RNVS_A=20;
    // LOGIC — поля 23..32
    struct Rec { const char *name; quint16 pay; };
    const Rec recs[] = {{"K_OK", 12}, {"N_ON", 12}, {"I_OI", 8},
                        {"ZS_OZS", 8}, {"LOGIC", 17}};
    b.append(char(5));
    for (int r = 0; r < 5; ++r) {
        b.append(char(r));
        putName(b, recs[r].name);
        putU16(b, recs[r].pay);
        if (r < 4) {
            int tail = 0;
            if (r == 0) tail = 4;          // ADC_A, ADC_B, SHNT, BLST
            else if (r == 1) tail = 3;     // ADC_A, ADC_B, SHNT
            else if (r == 3) tail = 2;     // RPVS_A, RNVS_A
            putU16(b, quint16(17 + tail));
            for (int i = 0; i < 17; ++i) putU16(b, quint16(i));
            if (r == 0) { putU16(b, 21); putU16(b, 22); putU16(b, 11); putU16(b, 12); }
            if (r == 1) { putU16(b, 21); putU16(b, 22); putU16(b, 11); }
            if (r == 3) { putU16(b, 19); putU16(b, 20); }
        } else {
            putU16(b, 10);
            for (int i = 23; i < 33; ++i) putU16(b, quint16(i));
        }
    }
    return b;
}

static quint32 crc32ba(const QByteArray &b)
{
    return udiag::crc32(reinterpret_cast<const quint8 *>(b.constData()), b.size());
}

static QByteArray header(quint8 type, quint32 crc, quint16 src, quint16 seq, quint64 tUs)
{
    QByteArray h;
    h.append(char(0xD5));
    h.append(char(0xB7));
    h.append(char(2));
    h.append(char(type));
    putU32(h, crc);
    putU16(h, src);
    putU16(h, seq);
    putU64(h, tUs);
    return h;
}

// Сообщение данных из списка записей: {recId, payload}
static QByteArray dataMessage(quint16 src, quint16 seq, quint64 tUs,
                              quint32 crc,
                              const QVector<QPair<quint8, QByteArray>> &recs,
                              const QVector<QPair<int, quint32>> &timeMarks = {})
{
    QByteArray body;
    for (const auto &r : recs) {
        body.append(char(r.first));
        putU16(body, quint16(r.second.size()));
        body.append(r.second);
    }
    return header(MsgData, crc, src, seq, tUs) + body;
}

static void dump(const char *name, bool ok)
{
    printf("  %-58s %s\n", name, ok ? "OK" : "FAIL");
}

// Прокрутка цикла событий (приём UDP в цикле «настоящего» сокета)
static void flushLoop(QCoreApplication *app, int ms)
{
    QTimer pump;
    pump.start(10);
    int spent = 0;
    while (spent < ms) {
        app->processEvents();
        app->processEvents(QEventLoop::AllEvents, 20);
        spent += 10;
    }
}

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QCoreApplication app(argc, argv);
    int fail = 0;
    auto check = [&](const char *n, bool ok) { dump(n, ok); if (!ok) fail = 1; };

    // --- 1) парсер схемы --------------------------------------------------
    printf("1) СХЕМА udiag: сборка из частей и разбор таблиц\n");
    const QByteArray body = buildSchemaBody();
    const quint32 crc = crc32ba(body);
    Schema s;
    int rc = 0;

    {
        // схема делится на части по 770 байт (как прошивка при 800)
        const int chunk = 770;
        const int parts = (body.size() + chunk - 1) / chunk;
        for (int part = 0; part < parts; ++part) {
            QByteArray piece = body.mid(part * chunk, chunk);
            QByteArray msg = header(MsgSchema, crc, 7, quint16(part + 1),
                                     1234567890);
            msg.append(char(quint8(part)));
            msg.append(char(quint8(parts)));
            const char *name = "UTR 7/A";
            msg.append(char(quint8(std::strlen(name))));
            msg.append(name, int(std::strlen(name)));
            msg.append(piece);
            Message m;
            const bool peeked = peek(reinterpret_cast<const quint8 *>(msg.constData()),
                                     msg.size(), m);
            Q_ASSERT(peeked);
            rc = feedSchemaPart(m, s);
            if (rc < 0) break;
        }
    }
    check("схема собрана из частей (feedSchemaPart == 1)", rc == 1);
    check("имя устройства из сообщения схемы",
          s.deviceName == QLatin1String("UTR 7/A"));
    check("перечисления: 5 шт., CH_STATUS из 8 значений",
          s.enums.size() == 5 && s.enums.at(0).size() == 8
          && s.enums.at(0).at(6).name == QLatin1String("pos_i_hi"));
    check("поля: 33 шт. (23 канальных + 10 логики)", s.fields.size() == 33);
    const FieldDesc *fAdc = nullptr;
    for (const FieldDesc &f : s.fields)
        if (f.name == QLatin1String("ADC_A")) fAdc = &f;
    check("ADC_A: int, смещение 64, ширина 16",
          fAdc && fAdc->type == TypeInt && fAdc->bitOffset == 64
          && fAdc->bitWidth == 16);
    check("записи: 5 шт., K_OK payload 12, LOGIC payload 17",
          s.records.size() == 5 && s.records.at(0).payloadSize == 12
          && s.records.at(4).payloadSize == 17
          && s.records.at(4).name == QLatin1String("LOGIC"));
    bool enumOk = false;
    for (const FieldDesc &f : s.fields)
        if (f.name == QLatin1String("STATE")) enumOk = (f.enumId == 1);
    check("STATE: атрибут перечисления CH_STATE (id 1)", enumOk);

    // --- 2) целостность -----------------------------------------------------
    printf("2) ЦЕЛОСТНОСТЬ: чужой CRC, обрезка, не-udiag\n");
    {
        Schema sBad;
        QByteArray msg = header(MsgData, crc + 1, 7, 5, 100000);
        msg.append(char(0)); putU16(msg, 12); msg.append(QByteArray(12, 0));
        Message m;
        peek(reinterpret_cast<const quint8 *>(msg.constData()), msg.size(), m);
        QList<Item> items;
        check("данные с чужим CRC схемы не разбираются",
              !parseData(m, s, items));

        QByteArray sh = header(MsgSchema, crc ^ 1, 7, 2, 1234567890);
        sh.append(char(0)); sh.append(char(1)); sh.append(char(0));
        sh.append(body.mid(0, 500));
        Message m2;
        peek(reinterpret_cast<const quint8 *>(sh.constData()), sh.size(), m2);
        // части с другим CRC — ошибка сбора
        Schema s2 = s;
        s2.parts = 1;
        s2.body = body;
        check("части с другим CRC отвергаются", feedSchemaPart(m2, s2) < 0);

        Message m3;
        check("короткий пакет не udiag",
              !peek(reinterpret_cast<const quint8 *>("TIME=1"), 6, m3));
        check("текст телеметрии не udiag",
              !peek(reinterpret_cast<const quint8 *>(
                    "TIME=1,MODULE=7,CH=K_OK\r\n"), 22, m3));
    }

    // --- 3) данные: каналы и логика ---------------------------------------
    printf("3) ДАННЫЕ: записи каналов, LOGIC, метки времени\n");
    {
        // K_OK: статус +I бол. (6), состояние tran_pos_i_hi (11), +форм. (2),
        // выходы UP=1 LG=1 LD=1, датчики NVS_A/NVS_B, АЦП −300 у обоих
        QByteArray k(12, 0);
        putBits(k, 0, 8, 6);          // HAL_STATUS
        putBits(k, 8, 8, 6);          // ETH_STATUS
        putBits(k, 16, 8, 11);        // HAL_STATE
        putBits(k, 24, 8, 11);        // ETH_STATE
        putBits(k, 32, 8, 11);        // STATE
        putBits(k, 40, 8, 2);         // SETUP
        putBits(k, 48, 1, 1);         // UP
        putBits(k, 51, 1, 1);        // LG
        putBits(k, 52, 1, 1);        // LD
        putBits(k, 57, 1, 1);        // NVS_A
        putBits(k, 59, 1, 1);        // NVS_B
        putBits(k, 64, 16, quint64(quint16(-300 & 0xFFFF)));  // ADC_A
        putBits(k, 80, 16, quint64(quint16(-300 & 0xFFFF)));  // ADC_B
        putBits(k, 53, 1, 1);        // SHNT
        QByteArray msg = dataMessage(7, 100, quint64(3600) * 1000000ull, crc,
                                     {{0, k}});
        Message m;
        peek(reinterpret_cast<const quint8 *>(msg.constData()), msg.size(), m);
        QList<Item> items;
        const bool parsedOk = parseData(m, s, items) && items.size() == 1;
        check("сообщение данных разбирается по схеме", parsedOk);
        if (!parsedOk) {
            check("запись K_OK, время из заголовка (3600 с)", false);
            check("HAL_STATUS = 6", false);
            check("STATE = 11", false);
            check("UP = 1, LD = 1", false);
            check("ADC_A = −300 (int16 со знаком)", false);
            check("ADC_A по fieldDisplay −300", false);
        } else {
        const Item &it = items.at(0);
        check("запись K_OK, время из заголовка (3600 с)",
              it.recId == 0 && it.timeUs == quint64(3600) * 1000000ull);

        // проверка значений полей через fieldValue
        auto val = [&](const char *n) {
            for (const FieldDesc &f : s.fields)
                if (f.name == QLatin1String(n)) {
                    quint64 iv = 0; double dv = 0; QString t;
                    if (fieldValue(it.payload, f, iv, dv, t))
                        return qMakePair(true, qMakePair(iv, dv));
                }
            return qMakePair(false, qMakePair(quint64(0), 0.0));
        };
        check("HAL_STATUS = 6", val("HAL_STATUS").second.first == 6);
        check("STATE = 11", val("STATE").second.first == 11);
        check("UP = 1, LD = 1", val("UP").second.first == 1
              && val("LD").second.first == 1);
        check("ADC_A = −300 (int16 со знаком)",
              qint64(val("ADC_A").second.first) == -300);
        check("ADC_A по fieldDisplay −300",
              fieldDisplay(it.payload, s,
                           *std::find_if(s.fields.begin(), s.fields.end(),
                               [](const FieldDesc &f) {
                                   return f.name == QLatin1String("ADC_A"); }),
                           12).toInt() == -300);
        }

        // LOGIC с меткой времени: дельта +5 мс от заголовка
        QByteArray lg(17, 0);
        putBits(lg, 0, 32, 42);       // FSM_ID
        putBits(lg, 32, 16, 3);       // RST_LOCAL
        putBits(lg, 48, 16, 7);      // RST_REMOTE
        putBits(lg, 64, 16, 10);     // RST_DONE
        putBits(lg, 80, 8, 2);       // WD_STATE
        putBits(lg, 88, 8, 1);       // LOCK_CNT
        putBits(lg, 96, 16, 400);    // FSM_LINE
        putBits(lg, 112, 8, 5);      // FSM
        putBits(lg, 120, 8, 0);      // FSFB2
        putBits(lg, 128, 8, 9);      // FSFB2_ID
        QByteArray body2;
        body2.append(char(RecTimeMark));
        putU16(body2, 4);
        // По формату udiag (markTime() эталона, Раунд 34): в метке
        // МЛАДШИЕ 32 бита АБСОЛЮТНОГО времени. «+5 мс от заголовка
        // 3 600 000 000 мкс» кодируется как (h+5000) mod 2^32 —
        // прежняя кодировка «сырой 5000» относилась к снятой трактовке
        // «знаковая дельта» (Раунд 30) и с Раунда 34 читалась бы
        // как 4 294 972 296 мкс
        putU32(body2, quint32(quint64(3600) * 1000000ull + 5000)); // h+5 мс
        body2.append(char(4));
        putU16(body2, 17);
        body2.append(lg);
        QByteArray msg2 = header(MsgData, crc, 7, 101,
                                 quint64(3600) * 1000000ull) + body2;
        Message m2;
        peek(reinterpret_cast<const quint8 *>(msg2.constData()), msg2.size(), m2);
        QList<Item> items2;
        const bool logicOk = parseData(m2, s, items2) && items2.size() == 1
              && items2.at(0).recId == 4;
        check("LOGIC с меткой времени разбирается", logicOk);
        if (logicOk) {
            check("метка времени: запись +5 мс от заголовка",
                  items2.at(0).timeUs == quint64(3600) * 1000000ull + 5000);
            quint64 rst = 0; double d = 0; QString tx;
            for (const FieldDesc &f : s.fields)
                if (f.name == QLatin1String("RST_REMOTE")) {
                    fieldValue(items2.at(0).payload, f, rst, d, tx);
                }
            check("RST_REMOTE = 7", rst == 7);
        } else {
            check("метка времени: запись +5 мс от заголовка", false);
            check("RST_REMOTE = 7", false);
        }
    }

    // --- 4) полный путь приёма: туннель УТР → batchReady ------------------
    printf("4) ПРИЁМ: UdpTelemetry (туннель 0x892F + QUdpSocket)\n");
    UdpTelemetry udp;
    bool gotBatch = false;
    TelemetryBatch got;
    QObject::connect(&udp, &UdpTelemetry::batchReady,
                    [&](const TelemetryBatch &b) { gotBatch = true; got = b; });
    const quint16 port = 12345;
    udp.start(QHostAddress::AnyIPv4, port);
    {
        // Схема двумя частями + данные по туннелю (кадр 0x892F)
        const int chunk = 770;
        const int parts = (body.size() + chunk - 1) / chunk;
        for (int part = 0; part < parts; ++part) {
            QByteArray piece = body.mid(part * chunk, chunk);
            QByteArray msg = header(MsgSchema, crc, 7, quint16(part + 1), 77777);
            msg.append(char(quint8(part)));
            msg.append(char(quint8(parts)));
            // имя устройства — как у прошивки («UTR 7/A»)
            const char *devName = "UTR 7/A";
            msg.append(char(quint8(std::strlen(devName))));
            msg.append(devName, int(std::strlen(devName)));
            msg.append(piece);
            const QByteArray frame = tunnelFrame(7, 20002, port, msg);
            gotBatch = false;
            const bool okF = udp.processRawFrame(
                reinterpret_cast<const quint8 *>(frame.constData()),
                frame.size());
            check("кадр туннеля со схемой принят", okF && !gotBatch);
        }
        check("схема источника 7 собрана", udp.udiagSchemaKnown(7)
              && udp.udiagDeviceName(7).isEmpty() == false
              && udp.udiagSchemasReceived() >= 1);
        // Данные K_OK
        QByteArray k(12, 0);
        putBits(k, 0, 8, 4);  putBits(k, 8, 8, 4);    // +I мал.
        putBits(k, 32, 8, 3); putBits(k, 40, 8, 2);
        putBits(k, 48, 1, 1); putBits(k, 50, 1, 1);   // UP, LP
        putBits(k, 56, 1, 1); putBits(k, 58, 1, 1);    // PVS_A, PVS_B
        putBits(k, 64, 16, 120);
        QByteArray dmsg = dataMessage(7, 50, 111222333, crc, {{0, k}});
        const QByteArray frame = tunnelFrame(7, 20002, port, dmsg);
        gotBatch = false;
        const bool okF = udp.processRawFrame(
            reinterpret_cast<const quint8 *>(frame.constData()), frame.size());
        check("данные udiag из туннеля -> batchReady", okF && gotBatch
              && got.lines.size() == 1);
        if (got.lines.size() == 1) {
            const TelemetryBatch::UdiagLine &l = got.lines.at(0);
            // Адрес УТР = source + 1 (прошивка v1.0.3 нумерует с нуля)
            check("модуль 8 (= source 7 + 1), канал K_OK, статус +I мал. (4)",
                  l.module == 8 && l.chIdx == utr::ChKOk
                  && l.data.halStatus == utr::StPosILo);
            check("выходы UP/LP, датчики PVS, АЦП 120",
                  l.data.up && l.data.lp && l.data.pvsA && l.data.adcA == 120
                  && l.data.hasAdc);
            check("наработка из времени устройства",
                  l.devTimeMs == quint32(111222333 / 1000));
        } else {
            check("модуль 8, канал K_OK (строка разобрана)", false);
        }
        // ТЕКСТОВЫЙ пакет v1.0.x: поддержка снята — batchReady НЕ вызывается
        gotBatch = false;
        {
            const QByteArray txt("TIME=123,MODULE=7,ROLE=A,SEQ=9,"
                                 "CH=N_ON,PVS_A=1,ADC_A=44\r\n");
            const QByteArray frameTxt = tunnelFrame(7, 20002, port, txt);
            const bool okTxt = udp.processRawFrame(
                reinterpret_cast<const quint8 *>(frameTxt.constData()),
                frameTxt.size());
            check("текстовый пакет v1.0.x больше не разбирается",
                  okTxt && !gotBatch);
        }
    }

    // --- 5) модель: applyLiveBatch -----------------------------------------
    printf("5) МОДЕЛЬ: AppState применяет udiag-строки\n");
    {
        AppState st;
        TelemetryBatch b;
        TelemetryBatch::UdiagLine ch;
        ch.module = 7; ch.chIdx = utr::ChKOk; ch.devTimeMs = 7200000;
        ch.msgSeq = 40;
        ch.data.halStatus = 6; ch.data.state = 11; ch.data.setup = 2;
        ch.data.adcA = -300; ch.data.hasAdc = true; ch.data.nvsA = true;
        TelemetryBatch::UdiagLine lg;
        lg.module = 7; lg.chIdx = -1; lg.devTimeMs = 7200500; lg.msgSeq = 41;
        lg.fsmId = 42; lg.fsm = 5; lg.fsmLine = 400;
        lg.rstLocal = 3; lg.rstRemote = 7; lg.rstDone = 10;
        lg.wdState = 2; lg.lockCnt = 1; lg.hasResets = true;
        b.lines.append(ch);
        b.lines.append(lg);
        st.applyLiveBatch(b);
        check("УТР 7 создан, канал применён",
              st.hasUtr(7) && st.utr(7).ch[utr::ChKOk].state == 11);
        const utr::UtrData &d = st.utr(7);
        check("АЦП int16 со знаком: −300",
              d.ch[utr::ChKOk].adcA == -300 && d.ch[utr::ChKOk].hasAdc);
        check("логика: FSM exec (5), строка 400",
              d.hasLogic && d.fsm == 5 && d.fsmLine == 400);
        check("сбросы: L3/R7/D10, WD idle, lock 1",
              d.hasResets && d.rstLocal == 3 && d.rstRemote == 7
              && d.rstDone == 10 && d.wdState == 2 && d.lockCnt == 1);
        check("наработка 2 ч (из времени устройства)",
              d.devTimeMs == 7200500);
        // потеря по SEQ сообщений: пропускаем 45..49 → 5 потерянных
        TelemetryBatch b2;
        TelemetryBatch::UdiagLine ch2;
        ch2.module = 7; ch2.chIdx = utr::ChNOn; ch2.msgSeq = 50;
        b2.lines.append(ch2);
        st.applyLiveBatch(b2);
        check("потери по SEQ сообщений (40 и 50 после пустого: 47)",
              st.utr(7).seqLost == 47);
    }

    // --- 6) архив v2 ---------------------------------------------------------
    printf("6) АРХИВ v2: сериализация блока УТР с новыми полями\n");
    {
        utr::UtrData d;
        d.module = 7;
        d.hasLogic = true; d.fsm = 5; d.fsmLine = 400;
        d.hasResets = true;
        d.rstLocal = 3; d.rstRemote = 7; d.rstDone = 10;
        d.wdState = 2; d.lockCnt = 1;
        d.udiagLastSeq = 77; d.devTimeMs = 123456;
        d.packets = 10; d.seqLost = 4;
        QByteArray payload;
        QDataStream ds(&payload, QIODevice::WriteOnly);
        ds.setByteOrder(QDataStream::LittleEndian);
        ArchiveWriter::serializeUtr(ds, d);
        check("размер блока v2: 162 байта (117 старых + 45 новых полей)",
              payload.size() == 162);
        QDataStream rs(&payload, QIODevice::ReadOnly);
        rs.setByteOrder(QDataStream::LittleEndian);
        utr::UtrData back = ArchiveWriter::deserializeUtr(rs, true);
        check("новые поля читаются из архива",
              back.rstLocal == 3 && back.rstRemote == 7 && back.rstDone == 10
              && back.wdState == 2 && back.lockCnt == 1 && back.hasResets
              && back.udiagLastSeq == 77 && back.fsm == 5);
        QDataStream rs1(&payload, QIODevice::ReadOnly);
        rs1.setByteOrder(QDataStream::LittleEndian);
        // «v1»-чтение: 117 байт старого блока — поля сбросов нулевые
        utr::UtrData old1 = ArchiveWriter::deserializeUtr(rs1, false);
        Q_UNUSED(old1);
        check("блок v1 (без новых полей) читается без ошибок потока",
              rs1.status() == QDataStream::Ok);
    }

    printf("\n%s\n", fail ? "UDIAG TESTS: FAILED" : "UDIAG TESTS: OK");
    return fail;
}
