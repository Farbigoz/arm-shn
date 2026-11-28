#include "Udiag.h"


#include <QtGlobal>

#include <cmath>
#include <cstring>

namespace udiag {

namespace {

// Little-endian чтение из байтов
inline quint8 rdU8(const quint8 *p) { return p[0]; }
inline quint16 rdU16(const quint8 *p)
{ return quint16(p[0]) | (quint16(p[1]) << 8); }
inline quint32 rdU32(const quint8 *p)
{ return quint32(rdU16(p)) | (quint32(rdU16(p + 2)) << 16); }
inline quint64 rdU64(const quint8 *p)
{ return quint64(rdU32(p)) | (quint64(rdU32(p + 4)) << 32); }
inline double rdF64(const quint8 *p)
{
    quint64 bits = rdU64(p);
    double v;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

// Имя: u8 длина + байты UTF-8
QString rdName(const quint8 *p, int &pos, int size)
{
    if (pos >= size)
        return QString();
    const int len = p[pos++];
    if (pos + len > size) {
        pos = size;
        return QString();
    }
    const QString s = QString::fromUtf8(reinterpret_cast<const char *>(p + pos), len);
    pos += len;
    return s;
}

bool rdU16At(const quint8 *p, int &pos, int size, quint16 &out)
{
    if (pos + 2 > size)
        return false;
    out = rdU16(p + pos);
    pos += 2;
    return true;
}

bool rdU8At(const quint8 *p, int &pos, int size, quint8 &out)
{
    if (pos + 1 > size)
        return false;
    out = p[pos++];
    return true;
}

// Расширение знака int-поля до qint64 (ширина ≤ 64)
qint64 signExtend(quint64 v, int bits)
{
    if (bits <= 0 || bits > 64)
        return qint64(v);
    if (bits == 64)
        return qint64(v);
    const quint64 signBit = quint64(1) << (bits - 1);
    if (v & signBit)
        v |= ~(quint64(0)) << bits;   // заполнить старшие единицами
    return qint64(v);
}

} // namespace

// Таблица CRC-32 не строится на лету: для разовых пакетов быстрее
// побитный проход с вычислением по байтам через маленькую таблицу
// (построение 256×8 шагов при каждом вызове — линейный перебор).
quint32 crc32(const quint8 *data, int size)
{
    // Классический отражённый CRC-32 (0xEDB88320) — тот же, что в прошивке
    static quint32 table[256];
    static bool init = false;
    if (!init) {
        for (quint32 n = 0; n < 256; ++n) {
            quint32 c = n;
            for (int b = 0; b < 8; ++b)
                c = (c >> 1) ^ ((c & 1u) ? 0xEDB88320u : 0u);
            table[n] = c;
        }
        init = true;
    }
    quint32 crc = 0xFFFFFFFFu;
    for (int i = 0; i < size; ++i)
        crc = table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
    return ~crc;
}

QByteArray buildSchemaMessage(int source, const QString &deviceName,
                               const QByteArray &body, quint32 hash)
{
    // Заголовок сообщения схемы (см. Udiag.h): магия, версия 2, вид 0
    // (схема), CRC-32 тела, источник, SEQ 0, время 0 — «известная
    // программе схема», в файле захвата она не идёт в счётчики времени
    // и потерь (источник "<schema>", как у конвейера unimon).
    QByteArray out;
    out.reserve(HeaderSize + 3 + deviceName.size() + body.size());
    out.append(char(Magic0));
    out.append(char(Magic1));
    out.append(char(ProtoVersion));
    out.append(char(MsgSchema));
    const quint32 h = hash;
    for (int i = 0; i < 4; ++i)
        out.append(char((h >> (8 * i)) & 0xFF));
    const quint16 src = quint16(source);
    out.append(char(src & 0xFF));
    out.append(char((src >> 8) & 0xFF));
    out.append(char(0));                    // SEQ младший
    out.append(char(0));                    // SEQ старший
    for (int i = 0; i < 8; ++i)
        out.append(char(0));                // время устройства 0
    // Тело: одна часть (part=0, parts=1), имя, кусок тела
    const QByteArray name = deviceName.toUtf8();
    out.append(char(0));                    // part
    out.append(char(1));                    // parts
    out.append(char(quint8(name.size())));
    out.append(name);
    out.append(body);
    return out;
}

bool peek(const quint8 *data, int size, Message &out)
{
    if (size < HeaderSize)
        return false;
    if (data[0] != Magic0 || data[1] != Magic1 || data[2] != ProtoVersion)
        return false;
    out.type = data[3];
    if (out.type != MsgSchema && out.type != MsgData)
        return false;                       // неизвестный тип
    out.schemaHash = rdU32(data + 4);
    out.source = rdU16(data + 8);
    out.seq = rdU16(data + 10);
    out.timeUs = rdU64(data + 12);
    out.body = QByteArray(reinterpret_cast<const char *>(data + HeaderSize),
                          size - HeaderSize);
    return true;
}

int feedSchemaPart(const Message &msg, Schema &out)
{
    // Тело сообщения схемы: u8 part, u8 parts, u8 имя_длины, имя, кусок
    if (msg.body.size() < 3)
        return -1;
    const quint8 *p = reinterpret_cast<const quint8 *>(msg.body.constData());
    const int size = msg.body.size();
    int pos = 0;
    quint8 part = 0, parts = 0;
    if (!rdU8At(p, pos, size, part) || !rdU8At(p, pos, size, parts))
        return -1;
    if (parts == 0 || part >= parts)
        return -1;
    // Имя устройства переносится каждой частью — берём из любой
    const QString name = rdName(p, pos, size);
    const QByteArray chunk = msg.body.mid(pos);

    // Серия частей. Части приходят в ЛЮБОМ порядке и любой длины
    // (последняя короче): приживаем каждую по её индексу; как эталонный
    // приёмник unimon. Смена хеша/числа частей — новая серия, начинаем
    // сбор заново (прошивка перезапустилась или сменилась на ходу).
    if (out.parts != parts || out.assemblingHash != msg.schemaHash
        || out.chunks.size() != parts) {
        out.parts = parts;
        out.assemblingHash = msg.schemaHash;
        out.chunks = QList<QByteArray>();
        for (int i = 0; i < parts; ++i)
            out.chunks.append(QByteArray());
        out.received = 0;
    }
    if (!name.isEmpty())
        out.deviceName = name;

    if (out.chunks.at(part).isNull()) {
        out.chunks[part] = chunk;
        ++out.received;
    }
    if (out.received < parts)
        return 0;                            // ждём остальные части

    // Все части на месте: склеиваем, сверяем хеш
    QByteArray body;
    for (const QByteArray &c : out.chunks)
        body.append(c);
    if (crc32(reinterpret_cast<const quint8 *>(body.constData()),
              body.size()) != msg.schemaHash) {
        // Серия битая — к следующей нулевой части соберём заново
        out.chunks.clear();
        out.parts = 0;
        out.received = 0;
        return -1;
    }

    const quint8 *b = reinterpret_cast<const quint8 *>(body.constData());
    int bsize = body.size();
    int bp = 0;

    Schema s;
    s.hash = msg.schemaHash;
    s.deviceName = out.deviceName;
    s.parts = out.parts;

    quint8 enumCount = 0;
    if (!rdU8At(b, bp, bsize, enumCount))
        return -1;
    for (int e = 0; e < enumCount; ++e) {
        quint16 cnt = 0;
        if (!rdU16At(b, bp, bsize, cnt))
            return -1;
        QList<EnumValue> vals;
        for (int i = 0; i < cnt; ++i) {
            EnumValue v;
            if (bp + 5 > bsize)
                return -1;
            v.value = qint32(rdU32(b + bp));
            bp += 4;
            v.name = rdName(b, bp, bsize);
            if (v.name.isEmpty())
                return -1;
            vals.append(v);
        }
        s.enums.append(vals);
    }

    quint16 fieldCount = 0;
    if (!rdU16At(b, bp, bsize, fieldCount))
        return -1;
    for (int i = 0; i < fieldCount; ++i) {
        FieldDesc f;
        f.name = rdName(b, bp, bsize);
        if (f.name.isEmpty())
            return -1;
        quint8 ty = 0;
        if (!rdU8At(b, bp, bsize, ty))
            return -1;
        f.type = ty;
        if (!rdU16At(b, bp, bsize, f.bitOffset) || !rdU16At(b, bp, bsize, f.bitWidth))
            return -1;
        quint8 attrs = 0;
        if (!rdU8At(b, bp, bsize, attrs))
            return -1;
        // За байтом attrs — ровно attrs атрибутов подряд (байт — СЧЁТ-
        // ЧИК, не маска: у отправителя scale+offset идут парой и дают
        // вклад «2»). Каждый атрибут: u8 тег, u8 длина, данные длины.
        // Атрибут с неизвестным тегом ПРОПУСКАЕТСЯ по длине (прямая
        // совместимость с будущими версиями протокола — как у unimon).
        for (int a = 0; a < int(attrs); ++a) {
            if (bp + 2 > bsize)
                return -1;
            const quint8 tag = b[bp];
            const quint8 len = b[bp + 1];
            if (bp + 2 + len > bsize)
                return -1;
            bp += 2;
            switch (tag) {
            case 1:                       // ATTR_ENUM: номер перечисления
                if (len != 1)
                    return -1;
                f.enumId = int(b[bp]);
                break;
            case 2:                       // ATTR_UNIT: u8 длина + текст
                f.unit = QString::fromUtf8(reinterpret_cast<const char *>(b + bp), len);
                break;
            case 3: {                     // ATTR_SCALE: f64
                if (len != 8)
                    return -1;
                f.scale = rdF64(b + bp);
                f.scaled = true;
                break;
            }
            case 4: {                     // ATTR_OFFSET: f64
                if (len != 8)
                    return -1;
                f.offset = rdF64(b + bp);
                f.scaled = true;
                break;
            }
            case 5:                       // ATTR_FORMAT: 0 dec, 1 hex, 2 bin
                if (len != 1)
                    return -1;
                f.format = b[bp];
                break;
            default:
                break;                    // неизвестный — пропустить
            }
            bp += len;
        }
        s.fields.append(f);
    }

    quint8 recCount = 0;
    if (!rdU8At(b, bp, bsize, recCount))
        return -1;
    for (int r = 0; r < recCount; ++r) {
        RecordDesc rec;
        quint8 id = 0;
        if (!rdU8At(b, bp, bsize, id))
            return -1;
        if (int(id) != r)
            return -1;                      // записи по порядку id
        rec.name = rdName(b, bp, bsize);
        if (rec.name.isEmpty())
            return -1;
        quint16 pay = 0, fcnt = 0;
        if (!rdU16At(b, bp, bsize, pay) || !rdU16At(b, bp, bsize, fcnt))
            return -1;
        rec.payloadSize = pay;
        for (int i = 0; i < fcnt; ++i) {
            quint16 fid = 0;
            if (!rdU16At(b, bp, bsize, fid))
                return -1;
            if (int(fid) >= s.fields.size())
                return -1;
            rec.fields.append(fid);
        }
        s.records.append(rec);
    }

    // Тело схемы целиком — сохраняем: по нему пересобирается сообщение
    // схемы для вписывания в захват .umrec (одна часть, part=0 parts=1)
    s.body = body;
    out = s;
    // Тело разобрано: сбрасываем накопитель частей (следующая серия
    // схем от прибора начнёт сбор заново), записи/поля — в таблицах
    out.chunks.clear();
    out.received = 0;
    return 1;
}

bool parseData(const Message &msg, const Schema &schema, QList<Item> &out)
{
    out.clear();
    if (schema.parts == 0 || schema.records.isEmpty())
        return false;
    if (msg.schemaHash != schema.hash)
        return false;                        // данные чужой схемы

    const quint8 *p = reinterpret_cast<const quint8 *>(msg.body.constData());
    const int size = msg.body.size();
    int pos = 0;
    quint64 time = msg.timeUs;              // время записи без метки
    while (pos + ItemHeaderSize <= size) {
        const quint8 recId = p[pos];
        const quint16 len = rdU16(p + pos + 1);
        pos += ItemHeaderSize;
        if (pos + len > size)
            break;                          // обрезанный элемент
        if (recId == RecTimeMark) {
            if (len != TimeMarkSize)
                break;                       // метка обязана быть 4 байта
            // МЕТОЧНОЕ ВРЕМЯ (по формату udiag, см. proto/README.md и
            // markTime() эталона udiagrx): в метке МЛАДШИЕ 32 бита
            // АБСОЛЮТНОГО времени устройства, старшие подбираются так,
            // чтобы получилось БЛИЖАЙШЕЕ к времени заголовка значение
            // (если ближайшее вышло бы отрицательным — следующее за
            // ним). Прежняя трактовка «знаковая дельта от заголовка»
            // была ошибкой: у живых УТР время ~3.3e9 мкс превышает
            // INT32_MAX, дельта разворачивалась в −978 с и каждый пакет
            // с меткой falsely считался перезапуском устройства.
            const quint32 low = rdU32(p + pos);
            const quint64 base = msg.timeUs & 0xFFFFFFFF00000000ull;
            quint64 t = base | quint64(low);
            if (t > msg.timeUs + 0x80000000ull)
                t -= 0x100000000ull;
            else if (t + 0x80000000ull < msg.timeUs)
                t += 0x100000000ull;
            // вырожденный случай «старшие биты нулевые» (заголовок
            // меньше 2^31 мкс, наработка сразу после включения):
            // и base, и коррекция не задают старшие — ограничить
            // результат снизу нулём, как у эталона
            if (t > 0xFFFFFFFFull && msg.timeUs < 0x80000000ull)
                t = quint64(low);
            time = t;
            pos += len;
            continue;
        }
        const RecordDesc *rec = schema.record(recId);
        if (rec == nullptr || len < rec->payloadSize)
            break;                          // неизвестная запись или укорочена
        Item it;
        it.timeUs = time;
        it.recId = recId;
        it.payload = QByteArray(reinterpret_cast<const char *>(p + pos), len);
        out.append(it);
        pos += len;
    }
    return !out.isEmpty();
}

bool fieldValue(const QByteArray &payload, const FieldDesc &f, quint64 &outInt,
                double &outDbl, QString &outText)
{
    outInt = 0;
    outDbl = 0.0;
    outText.clear();
    if (f.type == TypeString) {
        // Строковое поле: байты от bitOffset/8 до конца поля
        const int off = f.bitOffset / 8;
        const int len = f.bitWidth / 8;
        if (off >= payload.size())
            return false;
        const int n = qMin(len > 0 ? len : payload.size() - off,
                           payload.size() - off);
        outText = QString::fromUtf8(payload.constData() + off, n);
        return true;
    }
    // Битовое поле: чтение по битам (как put_bits прошивки, наоборот)
    if (f.bitWidth == 0 || f.bitWidth > 64)
        return false;
    const int needBits = int(f.bitOffset) + int(f.bitWidth);
    if ((needBits + 7) / 8 > payload.size())
        return false;                        // поле вне записи
    quint64 v = 0;
    int bit = 0;
    while (bit < int(f.bitWidth)) {
        const int pos = int(f.bitOffset) + bit;
        const quint8 byte = quint8(payload.at(pos / 8));
        const int shift = pos % 8;
        const int take = qMin(8 - shift, int(f.bitWidth) - bit);
        const quint8 mask = quint8(((1u << take) - 1u) << shift);
        v |= quint64((byte & mask) >> shift) << bit;
        bit += take;
    }
    if (f.type == TypeFloat) {
        if (f.bitWidth == 32) {
            const quint32 bits32 = quint32(v & 0xFFFFFFFFu);
            float fv;
            std::memcpy(&fv, &bits32, sizeof(fv));
            outDbl = double(fv);
        } else {
            quint64 bits = v;
            double dv;
            std::memcpy(&dv, &bits, sizeof(dv));
            outDbl = dv;
        }
        if (f.scaled)
            outDbl = outDbl * f.scale + f.offset;
        return true;
    }
    // Целое: применяем масштаб, если задан
    if (f.type == TypeInt)
        v = quint64(signExtend(v, int(f.bitWidth)));
    if (f.scaled)
        outDbl = double(v) * f.scale + f.offset;
    else
        outInt = v;
    return true;
}

QString fieldDisplay(const QByteArray &payload, const Schema &s,
                     const FieldDesc &f, int recPayloadSize)
{
    Q_UNUSED(recPayloadSize);   // (оставлен для совместимости API)
    quint64 iv = 0;
    double dv = 0.0;
    QString text;
    if (!fieldValue(payload, f, iv, dv, text))
        return QStringLiteral("—");
    // Перечисление (у целых полей)
    if (f.enumId >= 0 && f.enumId < s.enums.size()
        && (f.type == TypeUint || f.type == TypeInt)) {
        const qint64 raw = f.scaled ? qint64(dv) : qint64(f.type == TypeInt
            ? qint64(iv) : qint64(iv));
        const QList<EnumValue> &vals = s.enums.at(f.enumId);
        for (const EnumValue &ev : vals) {
            if (qint64(ev.value) == raw)
                return ev.name;
        }
        return QStringLiteral("%1(?)").arg(raw);
    }
    if (f.type == TypeFloat || f.scaled) {
        QString snum = QString::number(dv, 'f', qAbs(dv) < 10 ? 2 : 1);
        if (f.bitWidth == 64 && f.type == TypeFloat) {
            // точность double
            snum = QString::number(dv, 'g', 10);
        }
        return f.unit.isEmpty() ? snum : snum + QLatin1Char(' ') + f.unit;
    }
    if (f.type == TypeString)
        return text;
    if (f.format == 1)
        return QStringLiteral("0x") + QString::number(quint64(iv), 16);
    if (f.format == 2)
        return QStringLiteral("0b") + QString::number(quint64(iv), 2);
    const qint64 raw = (f.type == TypeInt) ? signExtend(iv, 64) : qint64(iv);
    return QString::number(raw);
}

} // namespace udiag
