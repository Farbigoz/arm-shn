// Архив АРМ-ШН в формате unimon — реализация (см. ArchiveRecorder.h).

#include "ArchiveRecorder.h"

#include <QFileInfo>
#include <QLocale>
#include <QTimer>

#include "unimon/core/datagram.h"
#include "unimon/core/marks.h"
#include "unimon/core/timebase.h"
#include "unimon/io/archivefolder.h"
#include "unimon/io/archivewriter.h"

namespace {
QString gb(qint64 bytes)
{
    return QLocale(QLocale::Russian).toString(double(bytes) / double(1LL << 30),
                                              'f', 1)
           + QStringLiteral(" ГБ");
}
} // namespace

ArchiveRecorder::ArchiveRecorder(QObject *parent)
    : QObject(parent)
    , m_writer(std::make_unique<um::ArchiveWriter>())
    , m_folder(std::make_unique<um::ArchiveFolder>(m_writer.get()))
    , m_batch(new QVector<um::Datagram>())
{
    um::registerDatagramTypes();
    m_flushTimer = new QTimer(this);
    m_flushTimer->setInterval(100);
    connect(m_flushTimer, &QTimer::timeout, this, &ArchiveRecorder::flush);

    connect(m_folder.get(), &um::ArchiveFolder::partStarted, this,
            [this](const QString &path, qint64) {
        emit message(QStringLiteral("Архив: начата часть %1")
                     .arg(QFileInfo(path).fileName()));
    });
    connect(m_folder.get(), &um::ArchiveFolder::partDeleted, this,
            [this](const QString &path) {
        emit message(QStringLiteral("Архив: удалена старая часть %1 "
                                    "(предел объёма/срока хранения)")
                     .arg(QFileInfo(path).fileName()));
    });
    connect(m_folder.get(), &um::ArchiveFolder::spaceLow, this,
            [this](qint64 freeBytes) {
        emit message(QStringLiteral("Архив: мало места на диске — свободно %1")
                     .arg(gb(freeBytes)));
    });
    connect(m_folder.get(), &um::ArchiveFolder::stateChanged, this,
            [this](bool recording, const QString &path, const QString &error) {
        if (!recording && !error.isEmpty()) {
            emit message(QStringLiteral("Архив: запись остановлена (%1): %2")
                         .arg(path, error));
            emit failed(error);
        }
    });
}

ArchiveRecorder::~ArchiveRecorder()
{
    stop();
    m_folder.reset();     // папка ссылается на writer — удаляется первой
    m_writer.reset();
    delete m_batch;
}

bool ArchiveRecorder::start(const Options &options, QString *error)
{
    stop();
    m_options = options;
    um::ArchiveFolderOptions o;
    o.folder = options.folder;
    o.prefix = prefix();
    o.partSeconds = options.partSeconds;
    o.maxPartBytes = um::kGiB;
    o.limit = um::ArchiveLimit::Ring;
    o.ringMaxBytes = options.maxBytes;
    o.ringMaxDays = options.maxDays;
    o.minFreeBytes = options.minFreeBytes;
    o.warnFreeBytes = qMax(options.warnFreeBytes, options.minFreeBytes);
    // Индексы закрытых частей — быстрый просмотр большого архива в unimon
    m_folder->setIndexing(true, false);
    if (!m_folder->start(o, um::monoNowUs(), error))
        return false;
    m_flushTimer->start();
    return true;
}

void ArchiveRecorder::stop()
{
    if (!m_folder)
        return;
    flush();
    m_flushTimer->stop();
    m_folder->close();
}

bool ArchiveRecorder::isActive() const
{
    return m_writer && m_writer->isRecording();
}

QString ArchiveRecorder::currentPart() const
{
    return m_writer ? m_writer->path() : QString();
}

qint64 ArchiveRecorder::totalBytes() const
{
    return m_folder ? m_folder->status().totalBytes : 0;
}

void ArchiveRecorder::writeDatagram(const QByteArray &payload, quint32 srcIp,
                                    quint16 srcPort, quint16 dstPort)
{
    if (!isActive())
        return;
    um::Datagram d;
    d.pcUs = um::monoNowUs();
    d.source = QStringLiteral("udp:") + QString::number(dstPort);
    d.srcIp = srcIp;
    d.srcPort = srcPort;
    d.dstPort = dstPort;
    d.payload = payload;
    m_batch->append(std::move(d));
}

void ArchiveRecorder::flush()
{
    if (m_batch->isEmpty() || !m_folder)
        return;
    m_folder->write(*m_batch);   // смена части по времени/размеру — внутри
    m_batch->clear();
}

void ArchiveRecorder::addMark(const QString &text, const QString &signal)
{
    if (!isActive())
        return;
    flush();   // метка — после уже принятых датаграмм
    um::Mark m;
    m.interval = false;
    m.start = qMax<qint64>(0, um::monoNowUs() - m_writer->startMono());
    m.end = m.start;
    m.signal = signal;
    m.text = text;
    m.author = um::MarkAuthor::Host;
    QString err;
    if (m_writer->addMark(m, &err) == 0 && !err.isEmpty()) {
        static qint64 s_lastErr = 0;
        const qint64 now = um::monoNowUs();
        if (now - s_lastErr > 60LL * 1000 * 1000) {
            s_lastErr = now;
            emit message(QStringLiteral("Архив: метка не записана: %1").arg(err));
        }
    }
}

void ArchiveRecorder::setNote(const QString &note)
{
    if (m_folder)
        m_folder->setNote(note);
}
