#pragma once

// Архив АРМ-ШН в формате unimon: сырой поток датаграмм udiag в папку
// частей UMREC2 (сжатие zlib, часовые части, кольцо по объёму и сроку,
// сторож свободного места, индексы частей). Библиотека — third_party/unimon
// (um::ArchiveFolder + um::ArchiveWriter, docs/library.md «Архив в папку»).
//
// Папка архива: <корень архива>/unimon, части arm-shn_ГГГГ-ММ-ДД_чч-мм-сс.umrec.
// Её открывают:
//   * АРМ-ШН — панель воспроизведения (список частей по дням);
//   * unimon — «Захват → Открыть папку архива…» (или часть файлом);
//   * unimon_mcp — агентом.
// Каждая часть самодостаточна: схемы устройств пишутся в её начало.
//
// Дубли HSR (две копии каждого кадра — по обоим направлениям кольца)
// отсеиваются ДО записи (UdpTelemetry): в архив идёт одна копия.
//
// Пачки датаграмм копятся и пишутся раз в 100 мс (как пачки потока
// ввода-вывода unimon). Всё в GUI-потоке; сжатие блока (~1 с потока) —
// единицы миллисекунд.

#include <QObject>
#include <QString>
#include <QVector>

#include <memory>

namespace um {
class ArchiveFolder;
class ArchiveWriter;
struct Datagram;
}
class QTimer;

class ArchiveRecorder : public QObject {
    Q_OBJECT
public:
    struct Options {
        QString folder;                 // папка частей (<корень>/unimon)
        qint64  maxBytes  = 15LL << 30; // кольцо: все части не больше
        int     maxDays   = 0;          // кольцо: не старше (0 — без предела)
        qint64  minFreeBytes  = 2LL << 30;  // свободного места не меньше
        qint64  warnFreeBytes = 5LL << 30;  // меньше — предупреждение
        int     partSeconds = 3600;     // часовые части
    };

    explicit ArchiveRecorder(QObject *parent = nullptr);
    ~ArchiveRecorder() override;

    // Начать запись в папку (старые части этого архива учитываются кольцом)
    bool start(const Options &options, QString *error = nullptr);
    void stop();
    bool isActive() const;
    QString currentPart() const;
    QString folder() const { return m_options.folder; }

    // Одна датаграмма udiag (время приёма — сейчас)
    void writeDatagram(const QByteArray &payload, quint32 srcIp,
                       quint16 srcPort, quint16 dstPort);

    // Метка «сейчас» в текущей части (видна в unimon на шкале и в панели
    // меток с пометкой «программа»)
    void addMark(const QString &text, const QString &signal = QString());
    // Описание архива: пишется в текущую и каждую следующую часть
    void setNote(const QString &note);

    // Для прогресса/строки состояния
    qint64 totalBytes() const;

    static QString prefix() { return QStringLiteral("arm-shn"); }

signals:
    // Сообщения для журнала событий (часть начата/удалена, мало места,
    // запись остановлена)
    void message(const QString &text);
    // Библиотека сама остановила запись (мало места и удалять нечего,
    // ошибка записи, не открылась новая часть)
    void failed(const QString &error);

private:
    void flush();

    Options m_options;
    std::unique_ptr<um::ArchiveWriter> m_writer;
    std::unique_ptr<um::ArchiveFolder> m_folder;
    QVector<um::Datagram> *m_batch = nullptr;   // pimpl-вектор (неполный тип)
    QTimer *m_flushTimer = nullptr;
    qint64 m_lastTotal = 0;
};
