#pragma once

// Запись и чтение файла захвата .umrec — ФОРМАТ UNIMON (unimon v1.0.2,
// src/io/recorder.h/.cpp, описание в README «Форматы»). Файлы полностью
// взаимно совместимы: захваты unimon открываются в АРМ-ШН, файлы АРМ-ШН —
// в unimon (Recorder/RecordReader).
//
// Формат (little-endian):
//   заголовок: 8 байт "UMREC1\r\n", i64 время начала записи (мс от 1970,
//              UTC), i64 то же по монотонным часам ПК, мкс
//   запись:    u32 длина остатка записи, i64 время приёма (монотонные
//              часы, мкс), u32 адрес отправителя, u16 порт отправителя,
//              u16 порт назначения, u16 длина имени источника, имя
//              источника (UTF-8), нагрузка
//
// В начале файла могут стоять записи с именем источника "<schema>" —
// сообщения схем, известные программе до начала записи: АРМ-ШН вписывает
// туда последнюю собранную схему каждого источника, чтобы файл
// разбирался с первой же записи, даже если прошивка за время захвата
// схему не рассылала (как knownSchemas() у конвейера приёма unimon).
//
// Отличие от собственного архива .utar (ArchiveWriter): .utar хранит
// УЖЕ РАЗОБРАННЫЕ состояния УТР (снимки), .umrec — СЫРОЙ поток
// датаграмм udiag; воспроизведение .umrec прогоняет датаграммы через
// тот же разбор, что и живой приём (см. UdpTelemetry::consumeDatagram).
//
// Рядом с файлом часа ведётся файл меток <файл>.umrec.marks.json
// (unimon v1.0.2, docs/library.md «Метки в архиве», см. UmrecMarks.h):
// host-метки событий приёма и описание файла. unimon показывает их
// на шкале и в панели меток, агент MCP читает вместе с метками
// человека (и host-метки не правит и не удаляет).

#include "TelemetryTypes.h"

#include <QByteArray>
#include <QDate>
#include <QString>

class QFile;

class UmrecWriter {
public:
    UmrecWriter() = default;
    ~UmrecWriter();

    // Открыть файл на запись; startMonoUs — начало по монотонным часам
    // ПК (от него отсчитывается время датаграмм). Существующий файл
    // обрезается.
    bool start(const QString &path, qint64 startMonoUs);
    void stop();
    bool isActive() const { return m_file != nullptr; }
    QString path() const { return m_path; }
    // Начало текущего файла по монотонным часам ПК (мкс) — ось меток
    // захвата отсчитывается от него (см. UmrecMarks.h)
    qint64 startMonoUs() const { return m_startMonoUs; }
    // Часовая ротация: переключиться на файл <корень>/ГГГГ-ММ-ДД/ЧЧh.umrec,
    // если сменились дата/час. В каждый новый файл вписываются известные
    // схемы (см. writeKnownSchema) — как в начало захвата unimon.
    bool ensureOpen(const QString &rootDir, qint64 nowMonoUs);
    // Корень (для ensureOpen), задётся вместе со start()
    void setRoot(const QString &root) { m_root = root; }

    // Записать одну UDP-датаграмму телеметрии:
    //   payload — сообщение udiag как есть,
    //   srcIp/srcPort/dstPort — адресация (у туннеля УТР — как в кадре),
    //   pcUs — время приёма по монотонным часам ПК.
    // Имя источника — "udp:<порт>" (как SourcesPanel unimon).
    void writeDatagram(const QByteArray &payload, quint32 srcIp,
                       quint16 srcPort, quint16 dstPort, qint64 pcUs);

    // Записать сообщение схемы с именем источника "<schema>" в начало
    // файла (до обычных записей — сразу после start()).
    void writeKnownSchema(const QByteArray &schemaMessage);

    quint64 records() const { return m_records; }
    quint64 bytesWritten() const { return m_bytes; }

private:
    void writeRecord(const QString &source, const QByteArray &payload,
                     quint32 srcIp, quint16 srcPort, quint16 dstPort,
                     qint64 pcUs);

    QFile *m_file = nullptr;
    QString m_path, m_root;
    QDate m_openDate;
    int m_openHour = -1;
    qint64 m_startWallMs = 0, m_startMonoUs = 0;
    quint64 m_records = 0, m_bytes = 0;
    // Источник «известные схемы» для вписывания в начало нового файла
    // (устанавливается извне перед ensureOpen/start)
    //   int — номер источника udiag, QByteArray — ПОСЛЕДНЕЕ сообщение схемы
public:
    void setKnownSchemas(const QHash<int, QByteArray> &schemas) { m_known = schemas; }
    QHash<int, QByteArray> m_known;
};

// Одна запись файла .umrec
struct UmrecDatagram {
    qint64 pcUs = 0;          // время приёма, монотонные часы ПК
    QString source;           // "udp:12345" / "<schema>" / "com:COM3"
    quint32 srcIp = 0;        // a<<24|b<<16|c<<8|d
    quint16 srcPort = 0, dstPort = 0;
    QByteArray payload;        // сообщение udiag
    bool knownSchema = false; // источник "<schema>" — время не заполено
};

// Чтение файла захвата: UMREC1 и UMREC2 (сжатый, архив АРМ-ШН с v1.1.0) —
// через библиотеку unimon (um::RecordReader)
class UmrecReader {
public:
    struct Info {
        qint64 startWallMs = 0;   // начало записи, UTC мс
        qint64 startMonoUs = 0;   // начало записи, монотонные часы мкс
    };

    UmrecReader() = default;
    ~UmrecReader();

    bool open(const QString &path, QString *error = nullptr);
    void close();
    bool isOpen() const { return m_impl != nullptr; }
    QString path() const { return m_path; }
    const Info &info() const { return m_info; }

    // Следующая запись; false — конец файла или обрыв (damaged()).
    bool next(UmrecDatagram &out);

    // Чтение остановилось не на конце файла: хвост оборван или запись
    // испорчена.
    bool damaged() const { return m_damaged; }

    quint64 datagrams() const { return m_datagrams; }
    // v1.0.4: сколько байт прочитано (для прогресса фонового скана)
    quint64 bytesRead() const;

    UmrecReader(const UmrecReader &) = delete;
    UmrecReader &operator=(const UmrecReader &) = delete;

private:
    struct Impl;                // um::RecordReader (UMREC1 и UMREC2)
    Impl *m_impl = nullptr;
    QString m_path;
    Info m_info;
    bool m_damaged = false;
    quint64 m_datagrams = 0;
};

// Имя источника для UDP-датаграмм (как SourcesPanel unimon: "udp:12345")
inline QString umrecUdpSource(quint16 port)
{
    return QStringLiteral("udp:") + QString::number(port);
}

// Имя источника «схема, известная программе» (см. knownSchemaSource())
inline QString umrecKnownSchemaSource()
{
    return QStringLiteral("<schema>");
}
