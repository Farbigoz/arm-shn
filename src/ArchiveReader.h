#pragma once

// Чтение двоичного архива АРМ-ШН (формат — см. ArchiveWriter.h).
//
// v1.0.4: БОЛЬШИЕ файлы (сотни МБ) — построение индекса записей
// занимало секунды и ВИСИЛО GUI-поток при открытии файла (замечание
// оператора: «когда файл открывается (например 300мб) окно АРМ
// зависает»). Индексирование вынесено в отдельный поток:
//   openAsync() — открывает файл и строит индекс в фоне, результаты
//   приходят сигналами indexed() (успех) / openFailed() (ошибка);
//   индекс строится по файлу, открытым в памяти как QFile целиком
//   (никаких общих мутабельных структур с GUI-потоком).
//   cancelAsync() прерывает фоновое индексирование (например, при
//   закрытии архива или переключении на другой файл).

#include "ArchiveWriter.h"
#include "TelemetryTypes.h"

#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>

class QDataStream;
class QFile;
class QThread;

class ArchiveReaderAsync;   // фоновый индексатор (в .cpp)

class ArchiveReader : public QObject {
    Q_OBJECT
public:
    struct Entry {
        quint64 offset  = 0;   // позиция заголовка записи в файле
        quint64 wall    = 0;   // время записи (мс от эпохи)
        quint8  type    = 0;   // 1 полный снимок, 2 УТР, 3 событие
        quint8  module  = 0;
    };

    // Прочитанная запись архива
    struct Record {
        Entry hdr;
        QList<utr::UtrData> utrs;  // одна для type=2, все — для type=1
        quint8  netEvent  = 0xFF;  // для type=3: 0 подключение, 1 отключение,
        quint16 netParam  = 0;     // 2 смена адаптера
    };

    explicit ArchiveReader(QObject *parent = nullptr);
    ~ArchiveReader();

    // Синхронное открытие (маленькие файлы, автотесты): открывает файл
    // и строит индекс в текущем потоке — как в прежних версиях.
    bool open(const QString &path, QString *error = nullptr);
    // Асинхронное открытие (v1.0.4): файл открывается мгновенно, индекс
    // строится в фоновом потоке; по готовности — indexed(), при ошибке —
    // openFailed(). Пока индексация идёт, index()/minTime()/maxTime()
    // отражают частичный индекс; чтение записей возможно только после
    // indexed() (readAt проверяет готовность).
    bool openAsync(const QString &path, QString *error = nullptr);
    // Прервать фоновое индексирование и закрыть файл. Синхронное
    // закрытие фонового потока — быстрое (поток проверяет атомарный
    // флаг отмены на каждой записи).
    void close();
    bool isOpen() const { return m_file != nullptr; }
    bool isIndexing() const { return m_indexing; }
    QString path() const { return m_path; }
    QString schemeName() const { return m_schemeName; }

    const QList<Entry> &index() const { return m_index; }
    quint64 minTime() const { return m_minTime; }
    quint64 maxTime() const { return m_maxTime; }

    // Чтение записи по смещению заголовка; false — конец файла/ошибка.
    bool readAt(quint64 offset, Record &rec);
    // Последовательное чтение (позиция сохраняется после readAt/seek).
    bool readNext(Record &rec);
    bool seek(quint64 offset);

    // Навигация по дереву архива: <корень>/ГГГГ-ММ-ДД/ЧЧh.utrar
    static QStringList listDayFolders(const QString &root);
    static QStringList listHourFiles(const QString &dayDir);

signals:
    // Фоновое индексирование завершено (успех): индекс/границы готовы.
    void indexed(const QString &path);
    // Фоновое индексирование не удалось (не тот формат, пусто, I/O).
    void openFailed(const QString &path, const QString &error);
    // Прогресс индексирования (для больших файлов): доля 0..1.
    void indexProgress(const QString &path, double fraction);

private:
    friend class ArchiveReaderAsync;
    bool readRecord(Record &rec);

    QFile *m_file = nullptr;
    QString m_path, m_schemeName;
    int m_fileVersion = 1;   // версия формата файла (1 или 2)
    QList<Entry> m_index;
    quint64 m_minTime = 0, m_maxTime = 0;

    // Фоновое индексирование (v1.0.4)
    QThread *m_indexThread = nullptr;
    ArchiveReaderAsync *m_indexWorker = nullptr;
    std::atomic_bool m_indexing{false};   // статус: индексация идёт
    std::atomic_bool m_cancelIdx{false};  // команда отмены (close)
};
