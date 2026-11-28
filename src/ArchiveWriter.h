#pragma once

// Двоичный архив телеметрии АРМ-ШН.
//
// Каталог архива:  <корень>/ГГГГ-ММ-ДД/ЧЧh.utrar  — часовые файлы в отдельных
// папках с датой. Формат двоичный, little-endian, без выравнивания:
//
//   Заголовок файла (96 байт):
//     0  "UTAR"          u8[4]      магия
//     4  version         u16 = 2 (v1 — архивы до udiag, читаются)
//     6  headerSize      u16 = 96
//     8  flags           u32
//     12 reserved        u32
//     16 startUnixMs     u64        время открытия файла (UTC, мс)
//     24 reserved        u64
//     32 schemeName[48]  u8[48]     имя схемы (UTF-8, с нулями)
//     80 reserved        u16[8]
//
//   Записи подряд, заголовок 12 байт:
//     0  type   u8   1 = полный снимок, 2 = УТР, 3 = сетевое событие
//     1  module u8   адрес УТР (для type=3 — 0)
//     2  size   u16  размер поля данных
//     4  wall   u64  время записи (UTC с начала эпохи, мс) — основа
//                    воспроизведения
//     8  ...    payload[size]
//
//   payload type=2 (УТР, 161 байт, версия 2):
//     devTime u32, lastSeq i32, packets u64, seqLost i64,
//     fsmId i32, fsm i32, fsmLine i32, резерв i32×4 (бывш. fsfb2/ipc),
//     hasLogic u8,
//     rstLocal u32, rstRemote u32, rstDone u32, wdState i32, lockCnt i32,
//     hasResets u8, udiagSeq i32, reserved u32,
//     4 канала по 16 байт: halStatus,ethStatus,halState,ethState,state,setup u8,
//     flags u16 (up,ug,lp,lg,ld,pvsA,nvsA,pvsB,nvsB,rawPvs,rawNvs,shnt,blst,
//     hasAdc), adcA i16, adcB i16, seq i32, devTime u32
//   (v1 = 117 байт: блок логики без поля rst*/wd/lock/hasResets/udiagSeq)
//
//   payload type=1 (полный снимок): u32 count, далее count × (module u8,
//     блок УТР как выше).
//
//   payload type=3: event u8 (0=подключение, 1=отключение, 2=смена адаптера),
//     reserved u8, param u16.

#include "TelemetryTypes.h"

#include <QDateTime>
#include <QMap>
#include <QString>

class QDataStream;
class QFile;

class ArchiveWriter {
public:
    ArchiveWriter() = default;
    ~ArchiveWriter();

    bool start(const QString &rootDir, const QString &schemeName);
    void stop();
    bool isActive() const { return m_file != nullptr; }
    QString currentFilePath() const { return m_path; }
    QString currentDir() const { return m_dirPath; }

    // Принудительный сброс буфера записи на диск (стоп, ротация часа,
    // автотесты). Данные пишутся в буфер QFile — сброс не чаще, чем раз
    // в 8 записей: при живых УТР (каждая строка телеметрии — отдельный
    // дейтаграмм, до сотни в секунду) syscall на каждой записи подвешивал
    // GUI-поток.
    void flushIfNeeded(bool force = false);

    // Записывает УТР, если его состояние изменилось (кроме счётчиков).
    void recordUtr(const utr::UtrData &d);
    // Полный снимок всех известных УТР — при старте и далее каждые 10 с.
    void recordFullIfDue(const QMap<int, utr::UtrData> &all);
    void recordNetEvent(quint8 event, quint16 param);

    quint64 records() const { return m_records; }
    quint64 bytesWritten() const { return m_bytes; }

    // Сериализация блока УТР (161 байт, версия 2) — общий код с читателем.
    // hasV2Block=true при чтении файла версии 2 (новые поля на месте).
    static void serializeUtr(QDataStream &ds, const utr::UtrData &d);
    static utr::UtrData deserializeUtr(QDataStream &ds, bool hasV2Block = true);

private:
    bool ensureOpen(const QDateTime &now);
    void writeRecord(quint8 type, quint8 module, const QByteArray &payload);

    QString m_root, m_schemeName;
    QFile  *m_file  = nullptr;
    QString m_path, m_dirPath;
    QDate   m_openDate;
    int     m_openHour = -1;
    quint64 m_records = 0, m_bytes = 0;
    int     m_sinceFlush = 0;   // записей с последнего сброса буфера на диск
    qint64  m_lastFullMs = 0;
    QMap<int, utr::UtrData> m_lastWritten; // для детекта изменений
    bool m_fullPending = true;
};

// Сериализация/десериализация одного канала (16 байт)
void serializeChannel(QDataStream &ds, const utr::ChannelData &c);
utr::ChannelData deserializeChannel(QDataStream &ds);
