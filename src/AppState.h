#pragma once

// Центральное состояние АРМ-ШН: слияние телеметрии, TTL-контроль и запись
// архива. Схема и UDP-мониторы подключаются сигналами. Воспроизведение
// архива — PlaybackDriver (PlaybackDriver.h, v1.0.4).

#include "ArchiveReader.h"
#include "ArchiveRecorder.h"
#include "FiberDiag.h"
#include "ArchiveWriter.h"
#include "Umrec.h"
#include "UmrecMarks.h"
#include "SchemeConfig.h"
#include "TelemetryTypes.h"
#include "UdpTelemetry.h"

#include <QElapsedTimer>
#include <QMap>
#include <QObject>
#include <QScopedPointer>
#include <QSet>
#include <QThread>
#include <QTimer>

class AppState;

#include "PlaybackDriver.h"

class AppState : public QObject {
    Q_OBJECT
public:
    explicit AppState(QObject *parent = nullptr);

    void setScheme(const SchemeConfig &cfg);
    const SchemeConfig &scheme() const { return m_scheme; }
    SchemeSettings &settings() { return m_settings; }

    // v1.0.6: живое зеркало телеметрии (приём НЕ останавливается при
    // воспроизведении архива — запись идёт всегда). Использует
    // RelayController для контроля ошибок: реле MP709 управляется по
    // ЖИВОМУ состоянию сети, а не по отображаемому архиву
    const QMap<int, utr::UtrData> &liveUtrs() const { return m_liveUtrs; }
    const SchemeSettings &settings() const { return m_settings; }
    void settingsChanged(); // вызвать после ручного изменения настроек

    // --- данные УТР ---------------------------------------------------------
    // Отображаемое состояние: в оперативном режиме — живые данные,
    // при воспроизведении архива — данные из архива.
    QMap<int, utr::UtrData> utrs() const { return m_utrs; }
    bool hasUtr(int module) const { return m_utrs.contains(module); }
    utr::UtrData utr(int module) const { return m_utrs.value(module); }
    QList<int> modules() const { return m_utrs.keys(); }
    bool isAlive(const utr::UtrData &d) const;
    // Диагностика обрыва кольца ВОЛС (FiberDiag.h): по отображаемому
    // состоянию (мнемосхема, в т.ч. архив) и по живому приёму (реле)
    QVector<int> ringModules() const;
    fiber::Result fiberHealth() const;
    fiber::Result liveFiberHealth() const;

    // --- сетевые события (от UDP/Fsfb2 мониторов MainWindow) ----------------
    void applyLiveBatch(const TelemetryBatch &batch);
    // Воспроизведение .umrec: датаграммы файла разбираются ОТДЕЛЬНЫМ
    // парсером в ОТДЕЛЬНОЕ зеркало (m_pbUtrs). Живое состояние, реле и
    // строка состояния архивных данных не видят
    void applyPlaybackBatch(const TelemetryBatch &batch);
    void networkStateChanged(bool up);

    // --- текущее время приложения (TTL-часы) --------------------------------
    // Отображаемое «сейчас»: позиция архива или живые часы
    quint64 nowMs() const;
    // Живые часы контроля: монотонные (QElapsedTimer), привязаны к стенному
    // времени запуска. Перевод системных часов (NTP, ручной) на сроки
    // «УТР на связи» / «копия HSR жива» не влияет
    quint64 liveNowMs() const
    { return m_liveWall0 + quint64(m_liveClock.elapsed()); }
    bool isPlaybackMode() const { return m_playback.isOpen(); }

    // TTL для проверки «данные приходят»: в оперативном режиме — из настроек,
    // при воспроизведении архива — расширенный (запись содержит только
    // изменения, поэтому модуль «молчит» до ближайшего FULL-снимка).
    int ttlForMode() const;
    // Наибольший интервал FULL-снимков открытого файла архива
    quint64 playbackFullGapMs() const { return m_playback.fullGapMs(); }

    // Возврат к живым данным после закрытия архива: восстановить
    // отображаемое состояние из накопленных живых данных.
    void endPlaybackRestore();
    // Переключение отображения на архив (вызывается PlaybackDriver при
    // открытии файла): накопленное отображаемое состояние (живое зеркало
    // или данные предыдущего файла) сбрасывается — УТР, которых нет
    // в этом архиве, показывают «НЕТ ДАННЫХ», а не зависшие живые
    // данные с метками реального времени (замечание оператора:
    // при воспроизведении места, где в сети было только 2 УТР,
    // остальные не стали magenta).
    void beginPlaybackReset();

    // Бесшовное переключение файла архива: после применения якоря нового
    // файла привести кэш активности (edge-детектор сообщений журнала)
    // в ТОЧНОЕ соответствие отображаемому состоянию — открытие и
    // переключение файла НЕ порождают дюжину сообщений «связь
    // восстановлена (архив)». Сообщения остаются для реальных переходов
    // ВО ВРЕМЯ воспроизведения: потеря данных по TTL и возврат данных.
    void rebaseAliveToDisplayed();

    // --- архив ---------------------------------------------------------------
    void setArchiveRoot(const QString &root) { m_archiveRoot = root; }
    QString archiveRoot() const { return m_archiveRoot; }
    // Параметры архива (секция "archive" конфига): кольцо по объёму и
    // сроку, свободное место; legacyUtrar — дополнительно писать прежний
    // архив .utrar (по умолчанию нет: всё восстанавливается из сырого потока)
    void setArchiveOptions(qint64 maxBytes, int maxDays, qint64 minFreeBytes,
                           bool legacyUtrar)
    { m_archiveMaxBytes = maxBytes; m_archiveMaxDays = maxDays;
      m_archiveMinFree = minFreeBytes; m_legacyUtrar = legacyUtrar; }
    // Папка частей архива unimon (<корень>/unimon)
    QString unimonArchiveFolder() const;
    void setRecording(bool on);
    // Запись сырой udiag-датаграммы в архив (формат unimon, UMREC2) —
    // по сигналу UdpTelemetry::rawDatagram; пишет, когда включена запись
    void recordRawDatagram(const QByteArray &payload, quint32 srcIp,
                            quint16 srcPort, quint16 dstPort);
    // Воспроизведение .umrec: перенос зеркала воспроизведения в
    // отображение с файловым временем (вызывает PlaybackDriver). Модулям,
    // получившим датаграммы с прошлого переноса, время = wallMs
    void applyPlaybackMirror(quint64 wallMs, bool quiet = false);
    // Перемотка .umrec назад: зеркало воспроизведения — с нуля
    // (отображение остаётся до конца прогона)
    void resetPlaybackMirror();
    // Конец прогона: из отображения убрать модули, которых нет в зеркале
    // воспроизведения (не было в файле до этой позиции)
    void pruneDisplayToPlayback();
    // Зеркало воспроизведения (для автотестов)
    const QMap<int, utr::UtrData> &playbackUtrs() const { return m_pbUtrs; }
    // Раунд 49 (П1): подавление utrChanged на время перемотки (прогон
    // без перерисовки на каждую запись; пачка — после прогона)
    void setPlaybackQuiet(bool on) { m_playbackQuiet = on; }
    // Последнее сообщение схемы источника (для вписывания в начало
    // файлов .umrec — как knownSchemas() unimon); вызывается парсером
    // при каждой собранной схеме
    void noteSchemaMessage(int source, const QByteArray &msg);
    // Архив (unimon) пишется
    bool umrecActive() const { return m_recorder.isActive(); }
    // Метки захвата .umrec (unimon v1.0.2, library.md «Метки в архиве»):
    // файл <архив>.umrec.marks.json рядом с файлом часа. АРМ-ШН как
    // host-программа ставит метки «host» на события приёма и пишет
    // описание файла; unimon показывает их на шкале и в панели меток,
    // агент MCP читает вместе с метками человека (и не правит host-метки).
    // — контекст текущего файла часа (пуст path — захват не пишется):
    struct UmrecMarksCtx {
        QString path;              // файл часа .umrec
        UmrecMarkStore store;       // метки и note этого файла
        bool noteWritten = false;  // описание вписано при открытии
    };
    void umrecAddMark(const QString &text, const QString &signal = QString());
    void umrecSetNote(const QString &note);
    // Для автотестов: метки текущей части архива — читаются из её файла
    // меток (<часть>.umrec.marks.json, пишет um::ArchiveWriter);
    // nullptr — запись не идёт
    const UmrecMarkStore *umrecMarksForTest() const
    {
        if (!m_recorder.isActive())
            return nullptr;
        m_marksForTest = UmrecMarkStore();
        m_marksForTest.load(UmrecMarkStore::markFileFor(m_recorder.currentPart()));
        return &m_marksForTest;
    }
    // Запись идёт на самом деле (включена и библиотека пишет)
    bool isRecording() const { return m_recording && m_recorder.isActive(); }
    // Запись включена, но не идёт: причина (пусто — всё в порядке).
    // АРМ повторяет запуск записи раз в kRecordRetryMs
    QString recordingFault() const { return m_recordFault; }
    static constexpr int kRecordRetryMs = 60000;
    QString currentArchiveFile() const
    { return m_recorder.isActive() ? m_recorder.currentPart()
                                   : m_writer.currentFilePath(); }
    void recordNetEvent(quint8 event, quint16 param);

    // --- воспроизведение -----------------------------------------------------
    PlaybackDriver *playback() { return &m_playback; }
    void applyArchived(const utr::UtrData &d, quint64 wallMs);

    // Сводная статистика
    struct Stats {
        quint64 datagrams = 0, badLines = 0;
        double  dgPerSec = 0, linesPerSec = 0;
        int     activeUtrs = 0;
    };
    Stats stats() const { return m_stats; }
    void setNetStats(quint64 datagrams, quint64 badLines, double dgPerSec, double linesPerSec);

signals:
    void utrChanged(int module);
    void utrLost(int module);        // данные перестали приходить (TTL)
    void utrRestored(int module);    // данные возобновились
    void schemeChanged();
    // Отображаемое состояние сброшено (открыт файл архива): все УТР,
    // которых нет в архиве, обязаны показывать «НЕТ ДАННЫХ» (magenta).
    // Представления (мнемосхема, панели) перечитывают состояние целиком.
    void displayReset();
    void statsChanged();
    void eventMessage(const QString &msg);        // живой журнал (всегда)
    void archiveEventMessage(const QString &msg); // журнал архива (воспроизведение)

private slots:
    void onTick();
    // Отложенная отрисовка живых данных: сигнал utrChanged для модулей,
    // получивших данные с последней отсылки. Реальные УТР шлют КАЖДУЮ строку
    // телеметрии отдельным дейтаграммом (при изменениях — до сотни в
    // секунду на модуль); перерисовывать мнемосхему и панель диагностики
    // на каждый дейтаграмм — перегруз GUI-потока и «фризы» при
    // перемещении по схеме. Коалесценция ограничивает частоту обновлений
    // ≈12 Гц на модуль (для глаза мгновенно). Архивный путь (applyArchived,
    // перемотки) сигналит напрямую — на нём завязаны автотесты.
    void flushLiveDirty();

private:
    void markLiveDirty(int module);
    SchemeConfig m_scheme;
    SchemeSettings m_settings;
    QMap<int, utr::UtrData> m_utrs;       // отображаемое состояние
    QMap<int, bool> m_alive;
    bool m_playbackQuiet = false;  // Раунд 49 (П1): тихий прогон (seek)
    // Живое состояние — накапливается всегда, даже во время
    // воспроизведения архива: из него ведётся непрерывная запись,
    // основной журнал событий, реле и строка состояния. Архивные
    // данные сюда НЕ попадают (см. m_pbUtrs)
    QMap<int, utr::UtrData> m_liveUtrs;
    // Зеркало воспроизведения .umrec и его парсер (без сокетов)
    QMap<int, utr::UtrData> m_pbUtrs;
    QSet<int> m_pbTouched;         // получили датаграммы с прошлого переноса
    UdpTelemetry m_pbParser;
    // Монотонные живые часы (liveNowMs)
    QElapsedTimer m_liveClock;
    quint64 m_liveWall0 = 0;
    // Подтверждение обрыва ВОЛС по времени (FiberDiag.h): отображение и
    // живой контроль (реле) — раздельно
    static constexpr int kFiberConfirmMs = 1000;
    mutable fiber::Confirm m_fiberConfirm;
    mutable fiber::Confirm m_liveFiberConfirm;
    QMap<int, bool> m_liveAlive;
    QTimer m_tick;
    // Коалесценция обновлений живых данных (см. flushLiveDirty)
    QTimer m_liveFlush;
    QSet<int> m_liveDirty;
    QString m_archiveRoot;
    ArchiveWriter m_writer;              // прежний архив .utrar (legacyUtrar)
    ArchiveRecorder m_recorder;          // архив unimon (UMREC2, папка частей)
    mutable UmrecMarkStore m_marksForTest;
    bool   m_recording = false;      // запись ВКЛЮЧЕНА (намерение)
    QString m_recordFault;           // включена, но не идёт — почему
    QTimer m_recordRetry;            // повтор запуска записи
    bool startRecorder(QString *error);
    void onRecorderFailed(const QString &error);
    void retryRecording();
    bool   m_legacyUtrar = false;
    qint64 m_archiveMaxBytes = 15LL << 30;
    int    m_archiveMaxDays = 0;
    qint64 m_archiveMinFree = 2LL << 30;
    QHash<int, QByteArray> m_lastSchemaMsg; // последняя собранная схема источника
    PlaybackDriver m_playback;
    Stats m_stats;
    friend class PlaybackDriver;
};
