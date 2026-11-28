#pragma once

// Драйвер воспроизведения архива (выделен из AppState в v1.0.4 —
// AppState.cpp вырос до 1700+ строк, половина — воспроизведение).
//
// Два формата:
//   .utrar — архив АРМ-ШН (FULL-снимки + дельты). Индекс записей
//            строится при открытии; seek — мгновенный (последний FULL
//            до позиции + дельты);
//   .umrec — захват unimon (сырой поток udiag-датаграмм). Датаграммы
//            прогоняются через ТОТ ЖЕ разбор телеметрии, что и живой
//            приём (UdpTelemetry::feedMessage), собранное зеркало
//            переносится в отображение с файловым временем
//            (AppState::applyLiveAsArchived).
//
// v1.0.4 — отзывчивость на больших файлах (замечание оператора:
// «когда файл открывается (например 300мб) окно АРМ зависает…
// при воспроизведении *.umrec и при переходе к определенному времени
// через ползунок — тоже»):
//   * открытие НЕ БЛОКИРУЕТ GUI-поток: .utrar индексируется в фоне
//     (ArchiveReader::openAsync), .umrec сканируется фоном
//     (UmrecScanWorker); фактическая готовность — сигнал ready();
//   * прогон .umrec до позиции (открытие/seek) идёт ПАКЕТАМИ по ~30 мс
//     в очереди событий GUI-потока (applyUmrecChunk) — окно живое,
//     панель показывает «прогон к позиции… N%»;
//   * seek .utrar и seek-вперёд .umrec — мгновенно; seek-назад
//     .umrec — тихий rewind по очереди датаграмм (файл не
//     переоткрывается).
// Для автотестов и маленьких файлов — блокирующий openSync():
// прежняя семантика «открыл — сразу готов», seek без пакетов.
//
// Бесшовное переключение файлов (дерево, «предыдущий/следующий»,
// «Перейти», автопереход): прежний файл закрывается «молча» — без
// подстановки живых данных на отображение и без сигнала stopped,
// вместо started излучается fileSwitched. Приложение не выходит в
// оперативный режим и не «моргает» индикацией/журналом.

#include "ArchiveReader.h"
#include "Umrec.h"

#include <QList>
#include <QObject>
#include <QPair>
#include <QThread>
#include <QTimer>

class AppState;
class UdpTelemetry;
class UmrecScanWorker;

class PlaybackDriver : public QObject {
    Q_OBJECT
public:
    explicit PlaybackDriver(AppState *state);

    // Асинхронное открытие (боевой путь, v1.0.4): возвращается сразу;
    // готовность — сигнал ready(), ошибка — openFailed(). Пока идёт
    // подготовка, isBusy() истинен, панель ждёт.
    bool open(const QString &path, QString *err);
    // Синхронное открытие (автотесты, маленькие файлы): блокирует до
    // полной готовности — прежнее поведение. seek после openSync тоже
    // без пакетов (мгновенный прогон).
    bool openSync(const QString &path, QString *err);
    void close();

    bool isOpen() const { return m_reader.isOpen() || m_umrecMode; }
    // Открыт и ГОТОВ к работе (индекс/скан завершены). До готовности
    // панель показывает «чтение файла…», управление выключено.
    bool isReady() const;
    // Фоновая подготовка/прогон идёт (панель ждёт готовности)
    bool isBusy() const { return m_opening || m_umrecRunActive; }
    bool isPlaying() const { return m_playing; }
    bool isUmrecMode() const { return m_umrecMode; }
    QString path() const { return m_path; }

    quint64 duration() const { return maxTime() - minTime(); }
    quint64 minTime() const
    { return m_umrecMode ? m_umrecMinMs : m_reader.minTime(); }
    quint64 maxTime() const
    { return m_umrecMode ? m_umrecMaxMs : m_reader.maxTime(); }
    // Парсер телеметрии для воспроизведения .umrec (прогон датаграмм
    // через тот же разбор, что живой приём)
    void setUdpTelemetry(UdpTelemetry *udp) { m_udpParser = udp; }
    quint64 position() const { return m_virtualNow; }
    double speed() const { return m_speed; }
    // Наибольший интервал между полными снимками в открытом файле (мс):
    // основа архивного TTL (запись содержит только изменения)
    quint64 fullGapMs() const { return m_fullGapMs; }

    // Диагностика фоновой индексации .utrar (автотесты v104_bench)
    bool isIndexing() const { return m_reader.isIndexing(); }
    int indexedEntries() const { return int(m_reader.index().size()); }

    void play();
    void pause();
    void setSpeed(double s);
    // Переход к позиции (ползунок, «Перейти»). На .utrar — мгновенно
    // (готовый индекс); на .umrec — пакетный прогон (см. класс-комментарий).
    void seekTo(quint64 wallMs);

signals:
    void started();
    void stopped();
    void reachedEnd();               // конец файла при воспроизведении
    void positionChanged(quint64 wallMs);
    void opened(const QString &path, quint64 durationMs);
    // Переключение на другой файл архива БЕЗ выхода в оперативный режим
    // (прежний файл закрыт «молча», режим воспроизведения сохраняется).
    void fileSwitched(const QString &path);
    // v1.0.4: файл готов к воспроизведению (индекс .utrar построен /
    // диапазон .umrec просканирован, прогон до стартовой позиции
    // завершён). Панель включает управление.
    void ready(const QString &path);
    // v1.0.4: ошибка отложенного открытия (индексация/скан упали).
    void openFailed(const QString &path, const QString &error);
    // v1.0.4: прогресс фоновой подготовки файла: стадия («индексация
    // архива», «чтение захвата», «прогон к позиции») и доля 0..1 —
    // панель пишет это под ползунком. Пустая стадия — работа завершена.
    void busy(const QString &stage, double fraction);

private slots:
    void tick();
    // Фоновое индексирование .utrar завершено/упало — довести открытие
    void onReaderIndexed(const QString &path);
    void onReaderOpenFailed(const QString &path, const QString &error);
    // Фоновый скан .umrec завершён/упал — начать пакетный прогон
    void onUmrecScanDone();
    void onUmrecScanFailed(const QString &error);
    // ОДИН пакет прогона .umrec (seek/открытие): применяет порцию
    // датаграмм через парсер; пока цель не достигнута — перезапускает
    // себя по таймеру и рапортует busy()
    void applyUmrecChunk();

private:
    // --- .utrar --------------------------------------------------------------
    bool openUtar(const QString &path, QString *err);   // фоновая индексация
    void finishUtarOpen(const QString &path, bool advancing);  // хвост
    void applyUpTo(quint64 wallMs, bool emitEach);      // дельты до позиции
    ArchiveReader::Entry entryAfter(quint64 wallMs) const;

    // --- .umrec --------------------------------------------------------------
    bool isUmrecFile(const QString &path);       // магия «UMREC1\r\n»
    bool openUmrec(const QString &path, QString *err);   // фоновый скан
    bool openUmrecSync(const QString &path, QString *err);
    void logCaptureMarks(const QString &path);   // метки/note файла — в журнал архива
    void startUmrecScan();                       // фоновый поток скана
    void finishUmrecRun();                       // прогон дошёл до цели
    quint64 umrecWallOf(const UmrecDatagram &d) const;
    struct UmrecItem {          // датаграмма из очереди прогона
        quint64 wallMs = 0;     // время записи (старт + pcUs-старт)
        QByteArray payload;     // сообщение udiag
    };
    // Результаты фонового скана .umrec (переносятся в GUI-поток):
    // очередь всех датаграмм файла с их файловым временем. Прогон
    // (открытие/seek/воспроизведение) читает только эту очередь —
    // файл больше не перечитывается.
    struct UmrecScanResult {
        QList<QPair<quint64, QByteArray>> chunks;  // (wallMs, payload)
        QList<QByteArray> schemas;                 // известные схемы
        quint64 minMs = 0, maxMs = 0;              // границы файла
        bool haveData = false;                     // есть не-схемные записи
        bool schemasApplied = false;               // прогнаны первым пакетом
    };

    // --- общее состояние --------------------------------------------------
    AppState *m_state = nullptr;
    UdpTelemetry *m_udpParser = nullptr;  // парсер для прогона .umrec

    ArchiveReader m_reader;               // .utrar
    ArchiveReader::Record m_next;         // следующая неприменённая запись
    bool m_hasNext = false;

    UmrecReader m_umrecReader;            // .umrec (скан, openSync)
    bool m_umrecMode = false;
    quint64 m_umrecWall0 = 0;             // startWallMs файла
    qint64 m_umrecMono0 = 0;              // startMonoUs файла
    quint64 m_umrecMaxMs = 0, m_umrecMinMs = 0;   // диапазон файла
    UmrecItem m_umrecNext;                // следующая к применению
    bool m_umrecHasNext = false;
    UmrecScanResult m_umrecScan;          // очередь прогона

    QThread *m_scanThread = nullptr;      // фоновый скан .umrec
    UmrecScanWorker *m_scanWorker = nullptr;

    bool m_opening = false;               // фоновая подготовка идёт
    QString m_openingPath;                // файл, который готовится
    bool m_ready = false;                 // файл готов (индекс/скан)
    bool m_syncMode = false;              // синхронный режим (openSync)

    // Пакетный прогон .umrec до цели (открытие/seek)
    bool m_umrecRunActive = false;
    quint64 m_umrecRunTarget = 0;
    int m_umrecRunPos = 0;                // позиция в очереди прогона
    bool m_wasPlayingBeforeRun = false;

    QTimer m_timer;                       // тики воспроизведения (20 мс)
    QTimer m_chunkTimer;                  // ритм пакетов прогона (40 мс)
    bool m_playing = false;
    double m_speed = 1.0;
    quint64 m_virtualNow = 0;             // позиция (архивное время)
    qint64  m_anchorRealMs = 0;           // реальное время якоря
    quint64 m_anchorVirtualMs = 0;
    quint64 m_fullGapMs = 0;              // интервал FULL-снимков файла
    QString m_path;
    bool m_quietClose = false;            // не излучать stopped при close()
    // Переключение на другой файл: между закрытием старого и открытием
    // нового НЕ подставлять живые данные на отображение (без «моргания»)
    bool m_skipRestoreOnce = false;
};
