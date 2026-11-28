#include "ArchiveWriter.h"

#include <QDataStream>
#include <QDir>
#include <QFile>

namespace {
constexpr quint16 kVersion    = 2;          // v1-файлы читаются (см. Reader)
constexpr quint16 kHeaderSize = 96;
constexpr int     kSchemeNameLen = 48;
constexpr qint64   kFullPeriodMs = 10000;

void serializeChannelImpl(QDataStream &ds, const utr::ChannelData &c)
{
    ds << quint8(c.halStatus) << quint8(c.ethStatus)
       << quint8(c.halState)  << quint8(c.ethState)
       << quint8(c.state)     << quint8(c.setup);
    quint16 flags = 0;
    if (c.up)     flags |= 1 << 0;
    if (c.ug)     flags |= 1 << 1;
    if (c.lp)     flags |= 1 << 2;
    if (c.lg)     flags |= 1 << 3;
    if (c.ld)     flags |= 1 << 4;
    if (c.pvsA)   flags |= 1 << 5;
    if (c.nvsA)   flags |= 1 << 6;
    if (c.pvsB)   flags |= 1 << 7;
    if (c.nvsB)   flags |= 1 << 8;
    if (c.rawPvs) flags |= 1 << 9;
    if (c.rawNvs) flags |= 1 << 10;
    if (c.shnt)   flags |= 1 << 11;
    if (c.blst)   flags |= 1 << 12;
    if (c.hasAdc) flags |= 1 << 13;
    ds << flags << qint16(c.adcA) << qint16(c.adcB)
       << qint32(c.seq) << quint32(c.devTime);
}

utr::ChannelData deserializeChannelImpl(QDataStream &ds)
{
    utr::ChannelData c;
    quint8 b0,b1,b2,b3,b4,b5;
    ds >> b0 >> b1 >> b2 >> b3 >> b4 >> b5;
    c.halStatus=b0; c.ethStatus=b1; c.halState=b2; c.ethState=b3; c.state=b4; c.setup=b5;
    quint16 flags;
    ds >> flags;
    c.up    = flags & (1<<0); c.ug   = flags & (1<<1);
    c.lp    = flags & (1<<2); c.lg   = flags & (1<<3);
    c.ld    = flags & (1<<4);
    c.pvsA  = flags & (1<<5); c.nvsA = flags & (1<<6);
    c.pvsB  = flags & (1<<7); c.nvsB = flags & (1<<8);
    c.rawPvs= flags & (1<<9); c.rawNvs=flags & (1<<10);
    c.shnt  = flags & (1<<11); c.blst = flags & (1<<12);
    c.hasAdc= flags & (1<<13);
    qint16 aA, aB; ds >> aA >> aB;
    c.adcA = aA; c.adcB = aB;
    qint32 seq; quint32 dt;
    ds >> seq >> dt;
    c.seq = seq; c.devTime = dt;
    return c;
}
} // namespace

void serializeChannel(QDataStream &ds, const utr::ChannelData &c)
{ serializeChannelImpl(ds, c); }

utr::ChannelData deserializeChannel(QDataStream &ds)
{ return deserializeChannelImpl(ds); }

ArchiveWriter::~ArchiveWriter()
{
    stop();
}

bool ArchiveWriter::start(const QString &rootDir, const QString &schemeName)
{
    stop();
    m_root = rootDir;
    m_schemeName = schemeName;
    m_fullPending = true;
    m_lastFullMs = 0;
    if (!QDir().mkpath(rootDir)) {
        m_root.clear();
        return false;
    }
    return true;
}

void ArchiveWriter::stop()
{
    if (m_file) {
        m_file->close();
        delete m_file;
        m_file = nullptr;
    }
    m_lastWritten.clear();
    m_openDate = QDate();
    m_openHour = -1;
}

bool ArchiveWriter::ensureOpen(const QDateTime &now)
{
    if (m_file && m_openDate == now.date() && m_openHour == now.time().hour())
        return true;

    if (m_file) {
        m_file->flush();
        m_file->close();
        delete m_file;
        m_file = nullptr;
    }
    m_dirPath = m_root + QLatin1Char('/') + now.date().toString(QStringLiteral("yyyy-MM-dd"));
    if (!QDir().mkpath(m_dirPath))
        return false;
    m_path = m_dirPath + QLatin1Char('/')
           + QString::asprintf("%02dh", now.time().hour())
           + QStringLiteral(".utrar");

    m_file = new QFile(m_path);
    const bool fresh = !QFile::exists(m_path);
    if (!m_file->open(QIODevice::WriteOnly | QIODevice::Append))
        return false;

    if (fresh) {
        // Заголовок файла
        QByteArray hdr(96, 0);
        hdr.replace(0, 4, "UTAR");
        QDataStream ds(&hdr, QIODevice::WriteOnly);
        ds.setByteOrder(QDataStream::LittleEndian);
        ds.device()->seek(4);
        ds << kVersion << kHeaderSize;
        ds.device()->seek(8);
        ds << quint32(0) << quint32(0)
           << quint64(QDateTime::currentMSecsSinceEpoch()) << quint64(0);
        QByteArray name = m_schemeName.toUtf8();
        if (name.size() > kSchemeNameLen) name = name.left(kSchemeNameLen);
        ds.writeRawData(name.constData(), name.size());
        m_file->write(hdr);
        m_bytes += 96;
    }
    m_openDate = now.date();
    m_openHour = now.time().hour();
    // в новом файле — полный снимок
    m_fullPending = true;
    m_lastWritten.clear();
    return true;
}

void ArchiveWriter::writeRecord(quint8 type, quint8 module, const QByteArray &payload)
{
    if (!ensureOpen(QDateTime::currentDateTime()))
        return;
    QByteArray hdr(12, 0);
    QDataStream ds(&hdr, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::LittleEndian);
    ds << type << module << quint16(payload.size())
       << quint64(QDateTime::currentMSecsSinceEpoch());
    m_file->write(hdr);
    if (!payload.isEmpty())
        m_file->write(payload);
    // Сброс на диск — не каждой записью (см. flushIfNeeded): syscall на
    // каждой записи телеметрии живых УТР тормозил GUI-поток. QFile::close
    // при ротации часа и stop() сбрасывают буфер принудительно.
    flushIfNeeded();
    m_records++;
    m_bytes += quint64(12 + payload.size());
}

// Сброс буфера записи на диск: каждые 8 записей или принудительно
// (стоп/ротация/автотесты — читатель должен увидеть данные в файле).
void ArchiveWriter::flushIfNeeded(bool force)
{
    if (!m_file)
        return;
    if (!force && ++m_sinceFlush < 8)
        return;
    m_file->flush();
    m_sinceFlush = 0;
}

void ArchiveWriter::serializeUtr(QDataStream &ds, const utr::UtrData &d)
{
    ds << quint32(d.devTimeMs ? d.devTimeMs : d.maxDevTime())
       << qint32(d.lastSeq)
       << quint64(d.packets) << qint64(d.seqLost);
    ds << qint32(d.fsmId) << qint32(d.fsm) << qint32(d.fsmLine)
       << qint32(0) << qint32(0)        // резерв (бывш. FSFB2_ID/FSFB2)
       << qint32(0) << qint32(0)        // резерв (бывш. IPC_RX/IPC_ER)
       << quint8(d.hasLogic ? 1 : 0);
    // Версия 2: поля диагностики udiag v1.0.3
    ds << quint32(d.rstLocal) << quint32(d.rstRemote) << quint32(d.rstDone)
       << qint32(d.wdState) << qint32(d.lockCnt)
       << quint8(d.hasResets ? 1 : 0)
       << qint32(d.udiagLastSeq) << quint32(0);
    for (int i = 0; i < utr::ChCount; ++i)
        serializeChannelImpl(ds, d.ch[i]);
}

utr::UtrData ArchiveWriter::deserializeUtr(QDataStream &ds, bool hasV2Block)
{
    utr::UtrData d;
    quint32 devT; qint32 lastSeq; quint64 packets; qint64 seqLost;
    ds >> devT >> lastSeq >> packets >> seqLost;
    qint32 fsmId, fsm, fsmLine, r1, r2, r3, r4;
    ds >> fsmId >> fsm >> fsmLine >> r1 >> r2 >> r3 >> r4;   // резерв
    quint8 hasLogic;
    ds >> hasLogic;
    d.fsmId=fsmId; d.fsm=fsm; d.fsmLine=fsmLine;
    d.hasLogic = hasLogic != 0;
    // Версия 2: блок новых полей (в v1-записи его нет — по hasV2Block)
    if (hasV2Block) {
        quint32 rL, rR, rD; qint32 wd, lock; quint8 hasR; qint32 useq; quint32 rsrv;
        ds >> rL >> rR >> rD >> wd >> lock >> hasR >> useq >> rsrv;
        d.rstLocal = rL; d.rstRemote = rR; d.rstDone = rD;
        d.wdState = wd; d.lockCnt = lock; d.hasResets = hasR != 0;
        d.udiagLastSeq = useq;
    }
    for (int i = 0; i < utr::ChCount; ++i)
        d.ch[i] = deserializeChannelImpl(ds);
    // Значения полей времени/счётчиков — из заголовков записей:
    d.lastSeq = lastSeq; d.packets = packets; d.seqLost = seqLost;
    Q_UNUSED(devT);
    return d;
}

void ArchiveWriter::recordUtr(const utr::UtrData &d)
{
    // Сравнение «содержательных» полей (без lastUpdateMs/packets/seqLost):
    const utr::UtrData &prev = m_lastWritten[d.module];
    bool changed = d.hasLogic != prev.hasLogic
        || d.fsmId != prev.fsmId || d.fsm != prev.fsm || d.fsmLine != prev.fsmLine

        || d.hasResets != prev.hasResets
        || d.rstLocal != prev.rstLocal || d.rstRemote != prev.rstRemote
        || d.rstDone != prev.rstDone || d.wdState != prev.wdState
        || d.lockCnt != prev.lockCnt
        || d.lastSeq != prev.lastSeq || d.udiagLastSeq != prev.udiagLastSeq;
    for (int i = 0; i < utr::ChCount && !changed; ++i)
        if (d.ch[i] != prev.ch[i]) changed = true;
    if (!changed)
        return;

    QByteArray payload;
    QDataStream ds(&payload, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::LittleEndian);
    serializeUtr(ds, d);
    writeRecord(2, quint8(d.module), payload);
    m_lastWritten[d.module] = d;
}

void ArchiveWriter::recordFullIfDue(const QMap<int, utr::UtrData> &all)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!m_fullPending && now - m_lastFullMs < kFullPeriodMs)
        return;
    if (!ensureOpen(QDateTime::currentDateTime()))
        return;

    QByteArray payload;
    QDataStream ds(&payload, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::LittleEndian);
    ds << quint32(all.size());
    for (auto it = all.constBegin(); it != all.constEnd(); ++it) {
        ds << quint8(it.key());
        serializeUtr(ds, it.value());
    }
    writeRecord(1, 0, payload);
    for (auto it = all.constBegin(); it != all.constEnd(); ++it)
        m_lastWritten[it.key()] = it.value();
    m_fullPending = false;
    m_lastFullMs = now;
}

void ArchiveWriter::recordNetEvent(quint8 event, quint16 param)
{
    QByteArray payload;
    QDataStream ds(&payload, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::LittleEndian);
    ds << event << quint8(0) << param;
    writeRecord(3, 0, payload);
}
