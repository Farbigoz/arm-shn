#include "ArchiveReader.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QThread>

// ---------------------------------------------------------------------------
// Фоновое индексирование архива (v1.0.4). Работает со своей копией QFile:
// файл открывается заново в рабочем потоке, записи читаются последовательно
// (заголовки по 12 байт), для FULL-снимков проверяется наличие данных
// (якорь воспроизведения ищется по индексу, но «пустой» FULL определяется
// только чтением — эту проверку делает сам PlaybackDriver после indexed()).
// ---------------------------------------------------------------------------
class ArchiveReaderAsync : public QObject {
    Q_OBJECT
public:
    explicit ArchiveReaderAsync(const QString &path, int fileVersion,
                                std::atomic_bool *cancel)
        : QObject(nullptr), m_path(path), m_fileVersion(fileVersion),
          m_cancel(cancel) {}

signals:
    void done(const QString &path);
    void failed(const QString &path, const QString &error);
    void progress(const QString &path, double fraction);

public slots:
    void run()
    {
        QFile f(m_path);
        if (!f.open(QIODevice::ReadOnly)) {
            emit failed(m_path, QStringLiteral(
                "не удалось открыть %1: %2").arg(m_path, f.errorString()));
            return;
        }
        const qint64 total = f.size();
        quint64 off = 96;   // заголовок файла
        QList<ArchiveReader::Entry> index;
        quint64 minTime = 0, maxTime = 0;
        int sinceProgress = 0;
        forever {
            if (m_cancel && m_cancel->load(std::memory_order_relaxed)) {
                // Отмена: файл закрыт пользователем — результат не нужен.
                return;
            }
            if (!f.seek(qint64(off))) break;
            QByteArray rh = f.read(12);
            if (rh.size() < 12) break;
            QDataStream rs(&rh, QIODevice::ReadOnly);
            rs.setByteOrder(QDataStream::LittleEndian);
            quint8 type = 0, module = 0;
            quint16 size = 0;
            quint64 wall = 0;
            rs >> type >> module >> size >> wall;
            ArchiveReader::Entry e;
            e.offset = off;
            e.wall = wall;
            e.type = type;
            e.module = module;
            index.append(e);
            if (wall && (minTime == 0 || wall < minTime)) minTime = wall;
            if (wall > maxTime) maxTime = wall;
            const quint64 next = off + 12 + size;
            if (next <= off || next > quint64(total)) break;
            off = next;
            // Прогресс — не каждой записью (сотни тысяч записей):
            // достаточно ~100 обновлений на файл.
            if (++sinceProgress >= 4096) {
                sinceProgress = 0;
                emit progress(m_path,
                              total > 0 ? double(qint64(off)) / double(total)
                                        : 1.0);
            }
        }
        if (index.isEmpty()) {
            emit failed(m_path, QStringLiteral(
                "%1: архив пуст").arg(m_path));
            return;
        }
        emit progress(m_path, 1.0);
        // Результат переносится в объект-владелец в GUI-потоке
        // (queued-соединение по done + прямой доступ запрещён):
        // передаём индекс через специализацию ниже.
        m_resultIndex = index;
        m_resultMin = minTime;
        m_resultMax = maxTime;
        emit done(m_path);
        m_cancel->store(false, std::memory_order_relaxed);
    }

public:
    QList<ArchiveReader::Entry> m_resultIndex;
    quint64 m_resultMin = 0, m_resultMax = 0;

private:
    QString m_path;
    int m_fileVersion = 1;
    std::atomic_bool *m_cancel = nullptr;
};

// ---------------------------------------------------------------------------
ArchiveReader::ArchiveReader(QObject *parent)
    : QObject(parent)
{
}

ArchiveReader::~ArchiveReader()
{
    close();
}

namespace {
// Шаблон имени папки дня «ГГГГ-ММ-ДД» (символы «?» разделены, чтобы
// избежать триграфов в исходнике)
const char kDayPattern[] = {'?','?','?','?','-','?','?','-','?','?','\0'};

// Проверка заголовка файла: открывает и читает 96 байт. При успехе
// заполняет версию; при ошибке возвращает текст.
bool probeHeader(const QString &path, QFile *f, int *version, QString *error)
{
    QByteArray hdr = f->read(96);
    if (hdr.size() < 96 || hdr.left(4) != QByteArray("UTAR", 4)) {
        if (error) *error = QStringLiteral("%1: не файл архива АРМ-ШН")
                                .arg(path);
        return false;
    }
    QDataStream hs(&hdr, QIODevice::ReadOnly);
    hs.setByteOrder(QDataStream::LittleEndian);
    quint16 ver = 0, hsize = 0;
    hs.device()->seek(4);
    hs >> ver >> hsize;
    // v2 — текущий формат (с полями udiag); v1 — архивы до обновления
    // телеметрии, читаются тем же кодом (новые поля нулевые)
    if ((ver != 1 && ver != 2) || hsize != 96) {
        if (error) *error = QStringLiteral("%1: неподдерживаемая версия %2")
                                .arg(path).arg(ver);
        return false;
    }
    *version = int(ver);
    return true;
}
} // namespace

QStringList ArchiveReader::listDayFolders(const QString &root)
{
    QStringList out;
    QDir d(root);
    if (!d.exists()) return out;
    const auto entries = d.entryList(
        QStringList() << QString::fromLatin1(kDayPattern),
        QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &e : entries) {
        const QDate dt = QDate::fromString(e, QStringLiteral("yyyy-MM-dd"));
        if (dt.isValid()) out << e;
    }
    return out;
}

QStringList ArchiveReader::listHourFiles(const QString &dayDir)
{
    QStringList out;
    QDir d(dayDir);
    if (!d.exists()) return out;
    const auto entries = d.entryList(QStringList() << QStringLiteral("??h.utrar"),
                                      QDir::Files, QDir::Name);
    for (const QString &e : entries)
        if (QFileInfo(dayDir, e).size() > 64) out << e;
    return out;
}

bool ArchiveReader::open(const QString &path, QString *error)
{
    close();
    QFile *f = new QFile(path);
    if (!f->open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("не удалось открыть %1: %2")
                            .arg(path, f->errorString());
        delete f;
        return false;
    }
    int version = 1;
    if (!probeHeader(path, f, &version, error)) {
        delete f;
        return false;
    }
    // Имя схемы — в заголовке (позиция 32, 48 байт UTF-8)
    f->seek(32);
    m_schemeName = QString::fromUtf8(f->read(48));

    // Построение индекса записей (позиция + время + тип + адрес)
    m_file = f;
    m_path = path;
    m_fileVersion = version;
    quint64 off = 96;
    m_minTime = 0; m_maxTime = 0;
    forever {
        f->seek(qint64(off));
        QByteArray rh = f->read(12);
        if (rh.size() < 12) break;
        QDataStream rs(&rh, QIODevice::ReadOnly);
        rs.setByteOrder(QDataStream::LittleEndian);
        quint8 type = 0, module = 0;
        quint16 size = 0;
        Entry e;
        rs >> type >> module >> size >> e.wall;
        e.offset = off;
        e.type = type;
        e.module = module;
        m_index.append(e);
        if (e.wall && (m_minTime == 0 || e.wall < m_minTime)) m_minTime = e.wall;
        if (e.wall > m_maxTime) m_maxTime = e.wall;
        const quint64 next = off + 12 + size;
        if (next <= off || next > quint64(f->size())) break;
        off = next;
    }
    if (m_index.isEmpty()) {
        if (error) *error = QStringLiteral("%1: архив пуст").arg(path);
        close();
        return false;
    }
    // Позиция файла — на первой записи: после построения индекса курсор
    // стоит в конце файла, и readNext() ничего бы не прочитал (данные
    // «не идут» до первого seek)
    f->seek(qint64(m_index.first().offset));
    return true;
}

bool ArchiveReader::openAsync(const QString &path, QString *error)
{
    close();
    QFile *f = new QFile(path);
    if (!f->open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("не удалось открыть %1: %2")
                            .arg(path, f->errorString());
        delete f;
        return false;
    }
    int version = 1;
    if (!probeHeader(path, f, &version, error)) {
        delete f;
        return false;
    }
    // Имя схемы — в заголовке, читается сразу (для журнала открытия).
    // Дескриптор ОСТАВЛЯЕМ открытым: isOpen() истинен сразу (панель,
    // кнопки), чтение записей пойдёт по нему после индексации; фоновый
    // индексатор работает со СВОИМ дескриптором (не трогает этот)
    f->seek(32);
    m_schemeName = QString::fromUtf8(f->read(48).constData());
    f->seek(qint64(96));
    m_file = f;

    m_path = path;
    m_fileVersion = version;
    m_minTime = m_maxTime = 0;

    // Файловый ввод-вывод для чтения записей (после индексации) —
    // лениво: открывается при первом readAt/readNext. Индексация идёт
    // со своим дескриптором в рабочем потоке.
    m_indexing.store(true, std::memory_order_relaxed);
    m_cancelIdx.store(false, std::memory_order_relaxed);
    m_indexWorker = new ArchiveReaderAsync(path, version, &m_cancelIdx);
    m_indexThread = new QThread(this);
    m_indexWorker->moveToThread(m_indexThread);
    connect(m_indexThread, &QThread::started,
            m_indexWorker, &ArchiveReaderAsync::run);
    connect(m_indexWorker, &ArchiveReaderAsync::done, this, [this](const QString &p) {
        // Результат — только если это ещё тот файл (не переключились)
        if (p == m_path && m_indexWorker) {
            m_index = m_indexWorker->m_resultIndex;
            m_minTime = m_indexWorker->m_resultMin;
            m_maxTime = m_indexWorker->m_resultMax;
            m_indexing.store(false, std::memory_order_relaxed);
            emit indexed(p);
        }
    }, Qt::QueuedConnection);
    connect(m_indexWorker, &ArchiveReaderAsync::failed, this,
            [this](const QString &p, const QString &err) {
        if (p == m_path) {
            m_indexing.store(false, std::memory_order_relaxed);
            emit openFailed(p, err);
        }
    }, Qt::QueuedConnection);
    connect(m_indexWorker, &ArchiveReaderAsync::progress, this,
            &ArchiveReader::indexProgress, Qt::QueuedConnection);
    // Поток завершается сам после run(); воркер удаляется через
    // deleteLater при остановке потока
    connect(m_indexThread, &QThread::finished,
            m_indexWorker, &QObject::deleteLater);
    m_indexThread->start(QThread::LowPriority);
    return true;
}

void ArchiveReader::close()
{
    // Прерываем фоновое индексирование (если идёт) и ждём поток:
    // рабочая петля проверяет флаг отмены на каждой записи, поэтому
    // остановка быстрая.
    m_cancelIdx.store(true, std::memory_order_relaxed);
    if (m_indexThread) {
        m_indexThread->quit();
        m_indexThread->wait(3000);
        m_indexThread->deleteLater();
        m_indexThread = nullptr;
        m_indexWorker = nullptr;   // удалён deleteLater
    }
    if (m_file) {
        m_file->close();
        delete m_file;
        m_file = nullptr;
    }
    m_index.clear();
    m_path.clear();
    m_schemeName.clear();
    m_fileVersion = 1;
    m_minTime = m_maxTime = 0;
}

bool ArchiveReader::seek(quint64 offset)
{
    if (!m_file) return false;
    return m_file->seek(qint64(offset));
}

bool ArchiveReader::readRecord(ArchiveReader::Record &rec)
{
    if (!m_file) return false;
    QByteArray rh = m_file->read(12);
    if (rh.size() < 12) return false;
    QDataStream rs(&rh, QIODevice::ReadOnly);
    rs.setByteOrder(QDataStream::LittleEndian);
    quint8 type = 0, module = 0;
    quint16 size = 0;
    rs >> type >> module >> size >> rec.hdr.wall;
    rec.hdr.offset = quint64(m_file->pos()) - 12;
    rec.hdr.type = type;
    rec.hdr.module = module;
    rec.utrs.clear();
    rec.netEvent = 0xFF;
    rec.netParam = 0;

    QByteArray payload = m_file->read(size);
    if (payload.size() < int(size)) return false;
    QDataStream ds(&payload, QIODevice::ReadOnly);
    ds.setByteOrder(QDataStream::LittleEndian);

    // Версия файла решает, есть ли в блоке УТР поля udiag (v2)
    const bool v2 = (m_fileVersion == 2);

    if (type == 1) {
        quint32 n = 0;
        ds >> n;
        for (quint32 i = 0; i < n && !ds.atEnd(); ++i) {
            quint8 m = 0;
            ds >> m;
            utr::UtrData u = ArchiveWriter::deserializeUtr(ds, v2);
            u.module = int(m);
            rec.utrs.append(u);
        }
    } else if (type == 2) {
        utr::UtrData u = ArchiveWriter::deserializeUtr(ds, v2);
        u.module = module;
        rec.utrs.append(u);
    } else if (type == 3) {
        quint8 ev, res; quint16 p;
        ds >> ev >> res >> p;
        rec.netEvent = ev;
        rec.netParam = p;
    }
    return true;
}

bool ArchiveReader::readAt(quint64 offset, Record &rec)
{
    if (!m_file) {
        // Ленивое открытие файла чтения (после фоновой индексации
        // файл для чтения записей ещё не открыт)
        if (m_path.isEmpty())
            return false;
        m_file = new QFile(m_path);
        if (!m_file->open(QIODevice::ReadOnly)) {
            delete m_file;
            m_file = nullptr;
            return false;
        }
    }
    if (!m_file->seek(qint64(offset))) return false;
    return readRecord(rec);
}

bool ArchiveReader::readNext(Record &rec)
{
    if (!m_file) return false;
    return readRecord(rec);
}

#include "ArchiveReader.moc"
