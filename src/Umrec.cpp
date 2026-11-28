// Реализация записи/чтения .umrec — формат unimon (см. Umrec.h).
// Портировано с unimon src/io/recorder.cpp (v1.0.2), байт-в-байт.

#include "Umrec.h"

#include "unimon/io/recorder.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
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
// Чтение — библиотекой unimon (um::RecordReader): UMREC1 (прежние захваты
// АРМ-ШН и unimon) и UMREC2 (сжатые блоки — архив АРМ-ШН с v1.1.0).

struct UmrecReader::Impl {
    um::RecordReader reader;
    qint64 fileSize = 0;
    quint64 totalRecords = 0;   // UMREC2: сумма по оглавлению блоков
    quint64 bytesV1 = 0;        // UMREC1: точная позиция (записи не сжаты)
};

UmrecReader::~UmrecReader()
{
    close();
}

bool UmrecReader::open(const QString &path, QString *error)
{
    close();
    auto *impl = new Impl;
    QString err;
    if (!impl->reader.open(path, &err)) {
        if (error)
            *error = err.isEmpty()
                ? QStringLiteral("это не файл записи unimon (.umrec)") : err;
        delete impl;
        return false;
    }
    impl->fileSize = QFileInfo(path).size();
    for (const um::RecordBlock &b : impl->reader.blocks())
        impl->totalRecords += b.records;
    impl->bytesV1 = kFileHeaderSize;
    m_info.startWallMs = impl->reader.startWallMs();
    m_info.startMonoUs = impl->reader.startMonoUs();
    m_damaged = false;
    m_datagrams = 0;
    m_impl = impl;
    m_path = path;
    return true;
}

void UmrecReader::close()
{
    delete m_impl;
    m_impl = nullptr;
}

bool UmrecReader::next(UmrecDatagram &out)
{
    if (!m_impl)
        return false;
    um::Datagram d;
    if (!m_impl->reader.next(d)) {
        m_damaged = m_impl->reader.damaged();
        return false;
    }
    out.pcUs = d.pcUs;
    out.source = d.source;
    out.srcIp = d.srcIp;
    out.srcPort = d.srcPort;
    out.dstPort = d.dstPort;
    out.payload = d.payload;
    out.knownSchema = um::isKnownSchema(d);
    ++m_datagrams;
    if (m_impl->reader.version() == 1)
        m_impl->bytesV1 += 4 + kRecordFixedSize
                           + quint64(d.source.toUtf8().size())
                           + quint64(d.payload.size());
    return true;
}

// Сколько байт прочитано (для прогресса фонового скана): UMREC1 — точно,
// UMREC2 — по доле прочитанных записей от числа записей в оглавлении
quint64 UmrecReader::bytesRead() const
{
    if (!m_impl)
        return 0;
    if (m_impl->reader.version() == 1)
        return m_impl->bytesV1;
    if (m_impl->totalRecords == 0)
        return 0;
    const double f = qMin(1.0, double(m_datagrams) / double(m_impl->totalRecords));
    return quint64(f * double(m_impl->fileSize));
}
