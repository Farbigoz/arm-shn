// Реализация записи/чтения .umrec — формат unimon (см. Umrec.h).
// Портировано с unimon src/io/recorder.cpp (v1.0.2), байт-в-байт.

#include "Umrec.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QtEndian>

#include <cstring>

namespace {

constexpr char kMagic[8] = {'U', 'M', 'R', 'E', 'C', '1', '\r', '\n'};
constexpr int kFileHeaderSize = 8 + 8 + 8;
constexpr int kRecordFixedSize = 8 + 4 + 2 + 2 + 2;   // pcUs + ip + 2 порта + u16 имя
constexpr quint32 kMaxRecordSize = 1u << 20;

template <class T>
void put(QByteArray &out, const T value)
{
    char raw[sizeof(T)];
    qToLittleEndian<T>(value, raw);
    out.append(raw, static_cast<int>(sizeof(T)));
}

template <class T>
T get(const char *&p)
{
    const T value = qFromLittleEndian<T>(p);
    p += sizeof(T);
    return value;
}

} // namespace

// --- UmrecWriter -------------------------------------------------------------

UmrecWriter::~UmrecWriter()
{
    stop();
}

bool UmrecWriter::start(const QString &path, qint64 startMonoUs)
{
    stop();

    m_file = new QFile(path);
    if (!m_file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        const QString err = m_file->errorString();
        delete m_file;
        m_file = nullptr;
        Q_UNUSED(err);
        return false;
    }
    m_path = path;
    m_records = 0;
    m_bytes = 0;

    m_startWallMs = QDateTime::currentMSecsSinceEpoch();
    m_startMonoUs = startMonoUs;
    QByteArray header(kMagic, sizeof(kMagic));
    put<qint64>(header, m_startWallMs);
    put<qint64>(header, m_startMonoUs);
    m_file->write(header);
    m_bytes += header.size();
    return true;
}

void UmrecWriter::stop()
{
    if (!m_file)
        return;
    m_file->flush();
    m_file->close();
    delete m_file;
    m_file = nullptr;
    m_openDate = QDate();
    m_openHour = -1;
}

bool UmrecWriter::ensureOpen(const QString &rootDir, qint64 nowMonoUs)
{
    const QDateTime now = QDateTime::currentDateTime();
    if (m_file && m_openDate == now.date()
        && m_openHour == now.time().hour())
        return true;

    // Ротация часа: новый файл <корень>/ГГГГ-ММ-ДД/ЧЧh.umrec.
    // ДОБАВЛЯЕМ к уже существующему файлу часа (Append): перезапуск
    // АРМ внутри часа не рвёт запись.
    if (m_file) {
        m_file->flush();
        m_file->close();
        delete m_file;
        m_file = nullptr;
    }
    m_root = rootDir;
    const QString dir = rootDir + QLatin1Char('/')
                        + now.date().toString(QStringLiteral("yyyy-MM-dd"));
    if (!QDir().mkpath(dir))
        return false;
    m_path = dir + QLatin1Char('/')
           + QString::asprintf("%02dh", now.time().hour())
           + QStringLiteral(".umrec");

    const bool fresh = !QFile::exists(m_path) || QFile(m_path).size() == 0;
    if (!start(m_path, nowMonoUs)) {
        // start() открыл бы WriteOnly|Truncate — для продолжения файла
        // часа переоткрываем в Append
        return false;
    }
    if (!fresh) {
        // Файл часа уже существует (перезапуск АРМ): продолжаем запись.
        // Переписываем заголовок НЕ трогая записи — переоткрыть Append.
        m_file->close();
        delete m_file;
        m_file = new QFile(m_path);
        if (!m_file->open(QIODevice::WriteOnly | QIODevice::Append))
            return false;
        // Время начала — из заголовка существующего файла
        QFile rf(m_path);
        if (rf.open(QIODevice::ReadOnly)) {
            const QByteArray hdr = rf.read(24);
            if (hdr.size() == 24) {
                const char *p = hdr.constData() + 8;
                m_startWallMs = qFromLittleEndian<qint64>(p);
                m_startMonoUs = qFromLittleEndian<qint64>(p);
            }
        }
    }
    // Известные схемы — в начало файла (как knownSchemas() unimon):
    // свежий файл часа разберётся с первой же записи, даже если
    // прошивка за этот час схему не пришлёт
    if (fresh) {
        for (auto it = m_known.constBegin(); it != m_known.constEnd(); ++it)
            writeKnownSchema(it.value());
    }
    // ДАТА/ЧАС открытого файла: без этого ensureOpen «переоткрывал» бы
    // файл КАЖДОЙ датаграммой (start с Truncate — в файле одна запись)
    m_openDate = now.date();
    m_openHour = now.time().hour();
    return true;
}

void UmrecWriter::writeRecord(const QString &source, const QByteArray &payload,
                              quint32 srcIp, quint16 srcPort, quint16 dstPort,
                              qint64 pcUs)
{
    if (!m_file)
        return;

    QByteArray out;
    const QByteArray srcUtf8 = source.toUtf8().left(0xFFFF);
    put<quint32>(out, static_cast<quint32>(kRecordFixedSize + srcUtf8.size()
                                            + payload.size()));
    put<qint64>(out, pcUs);
    put<quint32>(out, srcIp);
    put<quint16>(out, srcPort);
    put<quint16>(out, dstPort);
    put<quint16>(out, static_cast<quint16>(srcUtf8.size()));
    out.append(srcUtf8);
    out.append(payload);

    // Сбрасываем сразу: захват нужен как раз тогда, когда что-то идёт
    // не так (как Recorder unimon).
    if (m_file->write(out) != out.size() || !m_file->flush()) {
        m_file->close();
        delete m_file;
        m_file = nullptr;
        return;
    }
    ++m_records;
    m_bytes += out.size();
}

void UmrecWriter::writeDatagram(const QByteArray &payload, quint32 srcIp,
                                quint16 srcPort, quint16 dstPort, qint64 pcUs)
{
    writeRecord(umrecUdpSource(dstPort), payload, srcIp, srcPort, dstPort, pcUs);
}

void UmrecWriter::writeKnownSchema(const QByteArray &schemaMessage)
{
    // Адресация нулевая, время 0: у известной схемы времени приёма нет
    // (сообщение не принималось — известSchemas() у unimon тоже без
    // времени), читатель по имени "<schema>" узнает её и не учтёт в
    // счётчиках времени.
    writeRecord(umrecKnownSchemaSource(), schemaMessage, 0, 0, 0, 0);
}

// --- UmrecReader -------------------------------------------------------------

UmrecReader::~UmrecReader()
{
    close();
}

bool UmrecReader::open(const QString &path, QString *error)
{
    close();

    QFile *f = new QFile(path);
    if (!f->open(QIODevice::ReadOnly)) {
        if (error)
            *error = f->errorString();
        delete f;
        return false;
    }

    const QByteArray header = f->read(kFileHeaderSize);
    if (header.size() != kFileHeaderSize
        || std::memcmp(header.constData(), kMagic, sizeof(kMagic)) != 0) {
        if (error)
            *error = QStringLiteral("это не файл записи unimon (.umrec)");
        delete f;
        return false;
    }

    const char *p = header.constData() + sizeof(kMagic);
    m_info.startWallMs = get<qint64>(p);
    m_info.startMonoUs = get<qint64>(p);
    m_damaged = false;
    m_datagrams = 0;

    m_file = f;
    m_path = path;
    return true;
}

void UmrecReader::close()
{
    if (!m_file)
        return;
    m_file->close();
    delete m_file;
    m_file = nullptr;
}

bool UmrecReader::next(UmrecDatagram &out)
{
    if (!m_file)
        return false;

    const QByteArray sizeRaw = m_file->read(4);
    if (sizeRaw.isEmpty())
        return false;                     // конец файла

    // Дальше любой отказ — уже не конец файла, а обрыв или порча.
    m_damaged = true;

    if (sizeRaw.size() != 4)
        return false;

    const quint32 size = qFromLittleEndian<quint32>(sizeRaw.constData());
    if (size < static_cast<quint32>(kRecordFixedSize) || size > kMaxRecordSize)
        return false;

    const QByteArray record = m_file->read(static_cast<int>(size));
    if (record.size() != static_cast<int>(size))
        return false;

    const char *p = record.constData();
    out.pcUs = get<qint64>(p);
    out.srcIp = get<quint32>(p);
    out.srcPort = get<quint16>(p);
    out.dstPort = get<quint16>(p);

    const int sourceSize = get<quint16>(p);
    const int rest = static_cast<int>(size) - kRecordFixedSize;
    if (sourceSize > rest)
        return false;

    out.source = QString::fromUtf8(p, sourceSize);
    out.payload = QByteArray(p + sourceSize, rest - sourceSize);
    out.knownSchema = (out.source == umrecKnownSchemaSource());
    m_damaged = false;
    ++m_datagrams;
    return true;
}

// v1.0.4: сколько байт прочитано (для прогресса фонового скана)
quint64 UmrecReader::bytesRead() const
{
    return m_file ? quint64(m_file->pos()) : 0;
}
