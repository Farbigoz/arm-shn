#pragma once

// Разбор УПРАВЛЯЕМОЙ ДИАГНОСТИКИ udiag прошивки УТР v1.0.3
// (utr_v1.0.3: port/general/udiag/udiag.hpp + udp_dbg_schema.hpp,
//  отправка — port/a_stm32f407/main.cpp: send_udp_debug_schema,
//  send_udp_debug_info; приём — тут).
//
// ЧТО ЭТО: телеметрия УТР перешла с текстовых строк «TIME=...,CH=K_OK,...»
// (диалект udp_debug старой прошивки, FSFB/2-обмен тогда же сопровождал
// перенос данных) на ДВОИЧНЫЙ формат udiag версии 2. Формат самодокументи-
// руемый: устройство периодически (2 с) рассылает «СХЕМУ» — описание
// перечислений, полей и записей со смещениями битов, а по изменению/перио-
// дически (200 мс) — сообщения «ДАННЫЕ» с записями каналов и логики.
// FSFB/2-обмена в новой прошивке НЕТ: UDP-сокет один (порт 30000), теле-
// метрия уходит broadcast на порт 12345 с HSR-интерфейса кольца.
//
// ФОРМАТ СООБЩЕНИЯ (udiag.hpp, версия 2):
//   байт 0..1   магия 0xD5 0xB7 (не ASCII)
//   байт 2      версия формата = 2
//   байт 3      тип: 0 = схема, 1 = данные
//   байт 4..7   CRC-32 тела схемы (общий у схемы и данных; у данных
//               без схемы отбрасывается)
//   байт 8..9   источник (номер модуля УТР)
//   байт 10..11 порядковый номер сообщения (общий для схемы и данных,
//               инкремент на каждое; по разрыву приёмник видит потерю)
//   байт 12..19 время устройства, мкс (тике FreeRTOS × 1000)
//   далее — тело сообщения. Всё little-endian.
//
// ТЕЛО СХЕМЫ (сообщение типа 0):
//   u8 part, u8 parts, u8 имя_длины, имя (UTF-8, «UTR <n>/A»),
//   затем кусок тела схемы (собирается из частей по part/parts).
//   Тело схемы:
//     u8 число перечислений; для каждого: u16 count, затем count ×
//       (u32 значение, u8 длина имени, имя) — имена подряд от 0;
//     u16 число полей; для каждого: имя (u8 len + текст), u8 тип
//       (0 uint, 1 int, 2 float, 3 string), u16 bit_offset, u16 bit_width,
//       u8 attrs (СЧЁТЧИК атрибутов: у отправителя scale+offset идут
//       ПАРОЙ и дают вклад «2»); за attrs — ровно attrs атрибутов,
//       каждый: u8 тег, u8 длина, данные длины байт:
//       1 enum_id (len 1), 2 unit (u8 len + текст), 3 scale (f64),
//       4 offset (f64), 5 format (u8: 0 dec, 1 hex, 2 bin);
//       атрибут с НЕИЗВЕСТНЫМ тегом пропускается по длине;
//     u8 число записей; для каждой: u8 rec_id, имя, u16 payload_size
//       (постоянная часть), u16 число полей, номера полей u16.
//   Идентификатор записи = индекс в таблице записей; поле — в таблице полей.
//   Части схемы (part/parts) приживаются в ЛЮБОМ порядке и любой длины
//   (последняя короче): собираем по индексам, свертка CRC-32 после
//   склейки (как эталонный приёмник unimon, src/proto/udiagrx.cpp).
//
// ТЕЛО ДАННЫХ (сообщение типа 1) — цепочка элементов:
//   u8 rec_id, u16 len, затем len байт записи (payload).
//   Служебный элемент rec_id = 0xFF: МЕТКА ВРЕМЕНИ (u32 младших битов
//   разности времени с заголовком, мкс) — время СЛЕДУЮЩИХ за ней записей;
//   запись без метки получает время из заголовка сообщения.
//
// СХЕМА УТР (udp_dbg_schema.hpp v1.0.3): 5 перечислений (CH_STATUS,
// CH_STATE, CH_SETUP, FSM, FSFB2), записи K_OK/N_ON (12 байт, с АЦП),
// I_OI/ZS_OZS (8 байт, без АЦП), LOGIC (17 байт, по событиям FSM с
// полями RST_LOCAL/RST_REMOTE/RST_DONE/WD_STATE/LOCK_CNT). Схема от
// старой отличается: у каналов появились HAL/ETH_STATUS+STATE, SETUP,
// выходы UP/UG/LP/LG/LD/SHNT/BLST, датчики PVS/NVS обоих процессоров;
// у LOGIC вместо счётчиков IPC — счётчики сбросов синхронизации.
// Разбор СТРОГО ПО СХЕМЕ: имена полей не зашиты — пришла схема от
// прошивки другой версии, поля лягут по описанию.
//
// ПАКЕТЫ СТАРОГО ТЕКСТОВОГО ПРОТОКОЛА РАСПОЗНАЮТСЯ И РАЗБИРАЮТСЯ КАК РАНЬШЕ
// (см. UdpTelemetry): в сети могут стоять устройства со старой прошивкой.

#include <QByteArray>
#include <QHash>
#include <QMetaType>
#include <QString>

#include <cstdint>

namespace udiag {

// Константы формата (повторяют udiag.hpp прошивки)
inline constexpr quint8 Magic0 = 0xD5;
inline constexpr quint8 Magic1 = 0xB7;
inline constexpr quint8 ProtoVersion = 2;
inline constexpr int HeaderSize = 20;
inline constexpr int ItemHeaderSize = 3;   // u8 rec_id + u16 len
inline constexpr int TimeMarkSize = 4;
inline constexpr quint8 RecTimeMark = 0xFF;
inline constexpr quint8 MsgSchema = 0;
inline constexpr quint8 MsgData = 1;
// Размер буфера сборки схемы: потолок сообщения у прошивки 800 байт,
// часть тела схемы ~770; 4 таких части влезают в 3200 байт с запасом
// на имя, если прошивка начнёт слать крупнее.
inline constexpr int MaxSchemaBody = 65536;

// Тип поля схемы
enum FieldType : quint8 {
    TypeUint = 0,
    TypeInt = 1,
    TypeFloat = 2,
    TypeString = 3
};

// Значение перечисления схемы
struct EnumValue {
    qint32 value = 0;
    QString name;
};

// Атрибуты поля: перечисление, единица, масштаб/смещение, формат вывода
struct FieldDesc {
    QString name;
    quint8 type = TypeUint;
    quint16 bitOffset = 0;
    quint16 bitWidth = 0;
    int enumId = -1;        // индекс в enums или -1
    QString unit;
    double scale = 1.0;
    double offset = 0.0;
    bool scaled = false;
    quint8 format = 0;      // 0 dec, 1 hex, 2 bin
};

// Запись схемы (канал или логика)
struct RecordDesc {
    QString name;
    quint16 payloadSize = 0;   // постоянная часть, байт
    QList<quint16> fields;     // номера полей (индексы в fields[])
};

// Распознанное сообщение udiag (после заголовка)
struct Message {
    quint8 type = MsgData;
    quint32 schemaHash = 0;
    quint16 source = 0;        // номер модуля УТР
    quint16 seq = 0;
    quint64 timeUs = 0;        // время устройства, мкс
    QByteArray body;
};

// Одна запись данных со своим временем
struct Item {
    quint64 timeUs = 0;        // время устройства записи, мкс
    quint8 recId = 0;
    QByteArray payload;
};

// Таблицы схемы + собранное из частей тело (для сверки хеша)
struct Schema {
    QList<QList<EnumValue>> enums;
    QList<FieldDesc> fields;
    QList<RecordDesc> records;
    quint32 hash = 0;           // CRC-32 тела схемы
    QString deviceName;         // «UTR 1/A» из сообщения схемы
    // Сборка схемы из частей: части приживаются по СВОЕМУ индексу
    // в любом порядке и любой длины (последняя обычно короче);
    // parts == 0 — сборка не начата, received — сколько частей уже есть
    int parts = 0;
    int received = 0;
    quint32 assemblingHash = 0; // хеш серии (части одной схемы)
    QList<QByteArray> chunks;  // части тела схемы по индексам
    QByteArray body;           // копится по частям, применён после сборки

    bool isComplete() const { return parts > 0 && body.size() == 0; }
    const RecordDesc *record(quint8 id) const {
        return int(id) < records.size() ? &records.at(id) : nullptr;
    }
};

// CRC-32 (полином 0xEDB88320, как в udiag.hpp)
quint32 crc32(const quint8 *data, int size);

// Пересобрать сообщение схемы из собранного тела (одна часть):
// заголовок (время 0, SEQ 0 — «известная программе схема») + part=0
// parts=1 + имя устройства + тело. Для вписывания известных схем
// в начало файлов захвата .umrec (как knownSchemas() unimon).
QByteArray buildSchemaMessage(int source, const QString &deviceName,
                               const QByteArray &body, quint32 hash);

// Проверка заголовка и извлечение сообщения. false — не udiag: длина
// мала, магия/версия не те, длина тела меньше заявленной.
bool peek(const quint8 *data, int size, Message &out);

// Приём части схемы: копит по part/parts, после последней части
// РАЗБИРАЕТ тело и заполняет out. Возвраты:
//   0 — часть принята (ждём дальше), 1 — схема собрана и разобрана,
//   -1 — ошибка (несовпадение частей, тело не разбирается, размер).
int feedSchemaPart(const Message &msg, Schema &out);

// Разбор сообщения данных по СХЕМЕ: записи с метками времени. Пустой
// список — тело пусто, запись неизвестна схеме или формат ломан
// (возврат false — совсем не данные, true — что-то разобрано).
bool parseData(const Message &msg, const Schema &schema, QList<Item> &out);

// Значение поля записи: u64 для uint/бит; int64 со знаком по ширине для
// int; double для float; биты TYPE_STRING возвращаются как u64 = 0.
// payload меньше поля — возвращает false.
bool fieldValue(const QByteArray &payload, const FieldDesc &f, quint64 &outInt,
                double &outDbl, QString &outText);

// Имя значения перечисления (по полю с enum_id) — «run» или «5(run)»,
// если значения в таблице нет. Форматирование с масштабом — для панелей.
QString fieldDisplay(const QByteArray &payload, const Schema &s,
                     const FieldDesc &f, int recPayloadSize);

} // namespace udiag

Q_DECLARE_METATYPE(udiag::Schema)
