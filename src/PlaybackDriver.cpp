#include "PlaybackDriver.h"

#include "AppState.h"
#include "UdpTelemetry.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>

// ---------------------------------------------------------------------------
// Фоновый сканер .umrec (v1.0.4): определяет диапазон файла и первую
// не-схемную запись. Датаграммы НЕ применяет (парсер живёт в GUI-потоке):
// копит прочитанные полезные нагрузки в буфер — их заберёт PlaybackDriver
// пакетами (applyUmrecChunk) и прогонит через разбор телеметрии.
// Схемные записи прогоняются сразу же ПРЯМЫМ вызовом UdpTelemetry —
// НЕТ: сканер тоже в фоне. Схемы копятся в отдельный буфер и применяются
// первым пакетом (схемы идемпотентны).
// ---------------------------------------------------------------------------
class UmrecScanWorker : public QObject {
    Q_OBJECT
public:
    explicit UmrecScanWorker(const QString &path)
        : QObject(nullptr), m_path(path) {}

    // Прочитанные данные (забирает GUI-поток после done)
    struct Chunk {
        QByteArray payload;      // сообщение udiag
        quint64 wallMs = 0;      // «стенное» время записи
        bool schema = false;     // схема (применить до данных)
    };
    QList<Chunk> chunks;          // все не-схемные датаграммы файла
    QList<Chunk> schemas;         // известные схемы (применить первыми)
    quint64 minMs = 0, maxMs = 0; // границы не-схемных записей
    bool haveData = false;        // есть хоть одна не-схемная запись
    QString error;

    std::atomic_bool cancel{false};

signals:
    void done();
    void failed(const QString &error);
    void progress(double fraction);

public slots:
    void run()
    {
        UmrecReader reader;
        QString err;
        if (!reader.open(m_path, &err)) {
            emit failed(err);
            return;
        }
        const qint64 startWallMs = reader.info().startWallMs;
        const qint64 startMonoUs = reader.info().startMonoUs;
        const qint64 fileSize = QFileInfo(m_path).size();
        UmrecDatagram d;
        int sinceProgress = 0;
        while (reader.next(d)) {
            if (cancel.load(std::memory_order_relaxed))
                return;   // отмена: файл закрыт/переключён
            const qint64 dtMs = (d.pcUs - startMonoUs) / 1000;
            const quint64 wall = quint64(
                qMax<qint64>(0, startWallMs + dtMs));
            Chunk c;
            c.payload = d.payload;
            c.wallMs = wall;
            c.schema = d.knownSchema;
            if (d.knownSchema) {
                schemas.append(c);
            } else {
                chunks.append(c);
                if (!haveData) { minMs = wall; haveData = true; }
                if (wall > maxMs) maxMs = wall;
            }
            if (++sinceProgress >= 8192) {
                sinceProgress = 0;
                emit progress(fileSize > 0
                    ? double(reader.bytesRead()) / double(fileSize) : 1.0);
            }
        }
        emit progress(1.0);
        emit done();
    }

private:
    QString m_path;
};

// ---------------------------------------------------------------------------
// PlaybackDriver
// ---------------------------------------------------------------------------
PlaybackDriver::PlaybackDriver(AppState *state)
    : QObject(state), m_state(state)
{
    m_timer.setInterval(20);
    connect(&m_timer, &QTimer::timeout, this, &PlaybackDriver::tick);
    // v1.0.4: ритм пакетов прогона .umrec — 25 Гц (40 мс): окно
    // остаётся отзывчивым, ползунок «доезжает» за доли секунды даже
    // на файлах в сотни МБ
    m_chunkTimer.setInterval(40);
    connect(&m_chunkTimer, &QTimer::timeout,
            this, &PlaybackDriver::applyUmrecChunk);
    // v1.0.4: фоновая индексация .utrar — доведение открытия
    connect(&m_reader, &ArchiveReader::indexed,
            this, &PlaybackDriver::onReaderIndexed);
    connect(&m_reader, &ArchiveReader::openFailed,
            this, &PlaybackDriver::onReaderOpenFailed);
}

bool PlaybackDriver::open(const QString &path, QString *err)
{
    m_syncMode = false;   // асинхронный (боевой) путь
    // Файл захвата .umrec (формат unimon): сырой поток датаграмм —
    // отдельный путь воспроизведения (прогон через разбор телеметрии)
    if (path.endsWith(QStringLiteral(".umrec"), Qt::CaseInsensitive)
        || isUmrecFile(path)) {
        return openUmrec(path, err);
    }
    return openUtar(path, err);
}

// Синхронное открытие (автотесты, маленькие файлы): прежнее поведение.
bool PlaybackDriver::openSync(const QString &path, QString *err)
{
    m_syncMode = true;    // автотесты: блокирующее открытие, мгновенный seek
    if (path.endsWith(QStringLiteral(".umrec"), Qt::CaseInsensitive)
        || isUmrecFile(path)) {
        return openUmrecSync(path, err);
    }
    // .utrar синхронно: тот же код, что раньше (blocking open)
    const bool advancing = (m_reader.isOpen() || m_umrecMode);
    m_skipRestoreOnce = advancing;
    m_quietClose = advancing;
    close();
    m_quietClose = false;
    m_umrecMode = false;
    m_opening = false;
    if (!m_reader.open(path, err)) {
        if (advancing) {
            m_state->endPlaybackRestore();
            emit stopped();
        }
        return false;
    }
    finishUtarOpen(path, advancing);
    return true;
}

bool PlaybackDriver::isReady() const
{
    return m_ready && !m_opening;
}

// Открытие .utrar: v1.0.4 — индекс строится В ФОНЕ (большие файлы,
// сотни МБ, замечание оператора: окно зависало). Файл принимается
// сразу (isOpen()==true), якорь и управление — по сигналу ready.
bool PlaybackDriver::openUtar(const QString &path, QString *err)
{
    // БЕСШОВНОЕ ПЕРЕКЛЮЧЕНИЕ: если какой-то файл архива уже открыт,
    // закрываем его «молча» — БЕЗ подстановки живых данных на
    // отображение (иначе схема «моргает» выходом в оперативный режим)
    // и БЕЗ сигнала stopped (иначе MainWindow пишет в журнал «Выход
    // в оперативный режим» и прячет журнал архива). Режим
    // воспроизведения сохраняется — меняется только файл.
    const bool advancing = (m_reader.isOpen() || m_umrecMode);
    m_skipRestoreOnce = advancing;
    m_quietClose = advancing;
    close();
    m_quietClose = false;
    m_umrecMode = false;

    // Заголовок проверяется сразу (ошибочный файл — сразу отказ);
    // индекс записей — в фоновом потоке
    if (!m_reader.openAsync(path, err)) {
        if (advancing) {
            // Новый файл не открылся, а тихое закрытие уже подавило
            // сигналы — возвращаем оперативный режим «по-настоящему»:
            // живые данные на отображение + сигнал stopped (MainWindow
            // вернёт индикацию и журнал).
            m_state->endPlaybackRestore();
            emit stopped();
        }
        return false;
    }
    m_path = path;
    m_hasNext = false;
    m_opening = true;
    m_ready = false;
    m_openingPath = path;

    // Отображение переключается на ЭТОТ архив сразу (модули из записи
    // видны по мере готовности; до якоря — «НЕТ ДАННЫХ», как прежде
    // при пустом начале): live-зеркало не подставляем.
    m_state->beginPlaybackReset();

    emit busy(QStringLiteral("индексация архива"), 0.0);

    // Индексация завершена — слот onReaderIndexed доведёт открытие
    // (якорь, FULL-интервал, ready + opened с фактической длительностью)
    return true;
}

// Хвост открытия .utrar: вызывается после готовности индекса (фон или
// синхронно). Полный файловый ввод-вывод — здесь; до переключения
// отображения медленных операций нет.
void PlaybackDriver::finishUtarOpen(const QString &path, bool advancing)
{
    // Интервал между полными снимками в этом файле — основа архивного TTL
    // (запись содержит только изменения: без дельт модуль «молчит» до
    // ближайшего снимка, и обычный TTL считал бы его потерянным).
    m_fullGapMs = 0;
    quint64 prevFull = 0;
    for (const ArchiveReader::Entry &e : m_reader.index()) {
        if (e.type != 1)
            continue;
        if (prevFull != 0 && e.wall > prevFull)
            m_fullGapMs = qMax(m_fullGapMs, e.wall - prevFull);
        prevFull = e.wall;
    }

    // ЯКОРЬ НАЧАЛА ВОСПРОИЗВЕДЕНИЯ — первая запись С ДАННЫМИ. Начало
    // файла может быть «мёртвым воздухом»: сетевые события и ПУСТЫЕ
    // полные снимки (запись включили раньше, чем заработали УТР).
    // Якорь — первый непустой FULL (полное состояние сразу); если таких
    // нет — первая дельта (данные хотя бы одного модуля); совсем ничего —
    // первая запись файла (тогда «НЕТ ДАННЫХ» честно соответствует записи).
    ArchiveReader::Entry anchor;
    anchor.offset = 0;
    for (const ArchiveReader::Entry &e : m_reader.index()) {
        if (e.type == 1) {
            ArchiveReader::Record probe;
            if (m_reader.readAt(e.offset, probe) && !probe.utrs.isEmpty()) {
                anchor = e;
                break;
            }
            continue;      // пустой FULL — дальше по индексу
        }
        if (e.type == 2 && anchor.offset == 0)
            anchor = e;     // запасной якорь — если FULL с данными не будет
    }
    if (anchor.offset == 0 && !m_reader.index().isEmpty())
        anchor = m_reader.index().first();

    // Запись-якорь читается ЗАРАНЕЕ — весь файловый ввод-вывод до
    // переключения отображения: между beginPlaybackReset и применением
    // данных не остаётся ни одной медленной операции (без «моргания»).
    ArchiveReader::Record rec;
    const bool haveAnchor = anchor.offset != 0
                            && m_reader.readAt(anchor.offset, rec);
    m_virtualNow = haveAnchor ? rec.hdr.wall : m_reader.minTime();

    // Отображение переключается на ЭТОТ архив: накопленное состояние
    // (живое зеркало или данные предыдущего файла) сбрасывается — без
    // этого у УТР, отсутствующих в архиве, оставались старые метки
    // времени, защита «данные из будущего» держала их «живыми»
    // бесконечно, и они не становились magenta (замечание оператора).
    m_state->beginPlaybackReset();

    if (haveAnchor) {
        // Снимок якоря: FULL содержит все живые на момент записи модули,
        // дельта — один модуль (хотя бы он виден сразу)
        for (const utr::UtrData &u : rec.utrs)
            m_state->applyArchived(u, rec.hdr.wall);
        // следующая за якорем запись — продолжение воспроизведения
        if (!m_reader.readNext(m_next))
            m_hasNext = false;
        else
            m_hasNext = true;
    } else if (!m_reader.index().isEmpty()
               && m_reader.readAt(m_reader.index().first().offset, rec)) {
        // данных в файле нет вовсе — начинаем с первой записи
        m_next = rec;
        m_hasNext = true;
        m_virtualNow = rec.hdr.wall;
    }

    // Кэш активности (edge-детектор сообщений журнала) — в точное
    // соответствие якорному состоянию. Без этого первый же тик TTL
    // считал бы каждый модуль записи «восстановившимся» и журнал архива
    // заполнялся бы сообщениями «связь восстановлена (архив)» на каждое
    // открытие/переключение файла (замечание оператора).
    m_state->rebaseAliveToDisplayed();

    // «Мёртвый воздух» пропущен — пояснение в журнал архива
    const quint64 skipped = m_virtualNow > m_reader.minTime()
        ? m_virtualNow - m_reader.minTime() : 0;
    if (skipped > 2000)
        emit m_state->archiveEventMessage(QStringLiteral(
            "Начало файла без данных (%1 с) — воспроизведение начато "
            "с первых данных (%2)")
            .arg(double(skipped) / 1000.0, 0, 'f', 1)
            .arg(QDir::toNativeSeparators(path)));

    m_opening = false;
    m_ready = true;
    emit opened(path, m_reader.maxTime());
    emit positionChanged(m_virtualNow);
    emit busy(QString(), 1.0);
    emit ready(path);
    // Переключение (а не первое открытие): started из play() не должен
    // писать «Воспроизведение архива начато» — режим и не прерывался.
    if (advancing)
        emit fileSwitched(path);
}

void PlaybackDriver::onReaderIndexed(const QString &path)
{
    if (!m_opening || path != m_path || m_umrecMode)
        return;
    const bool advancing = !m_openingPath.isEmpty()
                           && m_openingPath != path;
    finishUtarOpen(path, advancing);
}

void PlaybackDriver::onReaderOpenFailed(const QString &path, const QString &error)
{
    if (path != m_path || m_umrecMode)
        return;
    // Фоновой индексации не удалось — файл закрывается; если до этого
    // был другой файл, оперативный режим возвращается по-настоящему
    const bool advancing = m_skipRestoreOnce;
    m_opening = false;
    m_ready = false;
    m_reader.close();
    m_path.clear();
    m_state->endPlaybackRestore();
    emit openFailed(path, error);
    if (advancing || true)
        emit stopped();
}

void PlaybackDriver::close()
{
    const bool wasOpen = m_reader.isOpen() || m_umrecMode;
    pause();
    // v1.0.4: прервать фоновую подготовку (индексацию/скан/прогон) —
    // потоки проверяют флаг отмены, остановка быстрая; очередь прогона
    // очищается (новый файл начнёт свою)
    m_opening = false;
    m_ready = false;
    m_umrecRunActive = false;
    m_chunkTimer.stop();
    m_umrecScan = UmrecScanResult();
    m_umrecRunPos = 0;
    if (m_scanThread) {
        if (m_scanWorker)
            m_scanWorker->cancel.store(true, std::memory_order_relaxed);
        m_scanThread->quit();
        m_scanThread->wait(3000);
        m_scanThread->deleteLater();
        m_scanThread = nullptr;
        m_scanWorker = nullptr;   // удалён deleteLater
    }
    m_reader.close();
    m_umrecReader.close();
    m_umrecMode = false;
    m_umrecHasNext = false;
    m_hasNext = false;
    m_virtualNow = 0;
    if (wasOpen) {
        // Вернуть живые данные на отображение (запись не прерывалась).
        // При переключении на другой файл (дерево, кнопки «предыдущий/
        // следующий», «Перейти», автопереход) — НЕ возвращаем: новое
        // открытие тут же переключит отображение на новый архив, а
        // мгновенная подстановка живых данных — видимое «моргание».
        if (!m_skipRestoreOnce)
            m_state->endPlaybackRestore();
        m_skipRestoreOnce = false;
        if (!m_quietClose)
            emit stopped();
    }
}

// Магия файла .umrec («UMREC1\r\n») — без полного открытия
bool PlaybackDriver::isUmrecFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    char magic[8];
    return f.read(magic, 8) == 8
           && (memcmp(magic, "UMREC1\r\n", 8) == 0
               || memcmp(magic, "UMREC2\r\n", 8) == 0);
}

// Открытие захвата .umrec (формат unimon): сырой поток датаграмм.
// Воспроизведение — прогон датаграмм через ТОТ ЖЕ разбор, что и живой
// приём (UdpTelemetry::feedMessage), состояние переносится в отображение
// с временем файла (applyPlaybackMirror). Захваты unimon открываются
// в АРМ-ШН напрямую, файлы АРМ-ШН — в unimon (Recorder/RecordReader).
//
// v1.0.4 (замечание оператора: большие .umrec висят окно при открытии
// и при переходе ползунком): прежде openUmrec делал ДВА ПОЛНЫХ ПРОХОДА
// файла в GUI-потоке (диапазон + повторное чтение до первой записи),
// а seekTo назад — ещё один полный проход с прогоном КАЖДОЙ датаграммы
// через парсер. Для файлов в сотни МБ это секунды «замороженного» окна.
// Теперь файл сканируется ОДИН раз в фоновом потоке (UmrecScanWorker):
// датаграммы копятся в буфер пакета; применение (парсер — QObject
// GUI-потока) идёт пакетами по ~40 мс через applyUmrecChunk — окно
// остаётся отзывчивым, панель показывает прогресс «прогон…».
bool PlaybackDriver::openUmrec(const QString &path, QString *err)
{
    const bool advancing = (m_reader.isOpen() || m_umrecMode);
    const QString prevPath = m_path;   // для fileSwitched
    m_skipRestoreOnce = advancing;
    m_quietClose = advancing;
    close();                       // прежний файл (любого формата) — тихо
    m_quietClose = false;
    m_umrecMode = false;

    // Заголовок файла проверяется сразу (ошибка — немедленный отказ)
    {
        UmrecReader probe;
        QString perr;
        if (!probe.open(path, &perr)) {
            if (err) *err = perr;
            if (advancing) {
                m_state->endPlaybackRestore();
                emit stopped();
            }
            return false;
        }
        m_umrecWall0 = quint64(qMax<qint64>(0, probe.info().startWallMs));
        m_umrecMono0 = probe.info().startMonoUs;
    }

    m_path = path;
    m_umrecMode = true;
    m_hasNext = false;
    m_opening = true;
    m_ready = false;
    m_openingPath = path;
    m_umrecMinMs = m_umrecWall0;
    m_umrecMaxMs = m_umrecWall0;
    m_umrecHasNext = false;
    m_fullGapMs = 2000;             // .umrec: поток плотный, TTL — 2 c
    m_virtualNow = m_umrecWall0;    // до готовности скана
    m_umrecRunPos = 0;
    m_umrecRunActive = false;

    m_state->beginPlaybackReset();

    emit busy(QStringLiteral("чтение захвата"), 0.0);

    // Фоновый скан: границы файла + буфер датаграмм; по готовности
    // (onReady/finishUmrecRun) — opened() с фактической длительностью
    startUmrecScan();

    logCaptureMarks(path);

    // fileSwitched — сразу (режим не прерывался), как раньше
    if (advancing && path != prevPath)
        emit fileSwitched(path);
    return true;
}

// Запуск фонового скана .umrec: читает файл в рабочем потоке, по
// готовности — onUmrecScanDone (GUI-поток) начинает пакетный прогон.
void PlaybackDriver::startUmrecScan()
{
    Q_ASSERT(!m_scanThread && !m_scanWorker);
    m_scanWorker = new UmrecScanWorker(m_path);
    m_scanThread = new QThread(this);
    m_scanWorker->moveToThread(m_scanThread);
    connect(m_scanThread, &QThread::started,
            m_scanWorker, &UmrecScanWorker::run);
    connect(m_scanWorker, &UmrecScanWorker::done, this,
            &PlaybackDriver::onUmrecScanDone, Qt::QueuedConnection);
    connect(m_scanWorker, &UmrecScanWorker::failed, this,
            &PlaybackDriver::onUmrecScanFailed, Qt::QueuedConnection);
    connect(m_scanWorker, &UmrecScanWorker::progress, this,
            [this](double f) {
        emit busy(QStringLiteral("чтение захвата"), f);
    }, Qt::QueuedConnection);
    connect(m_scanThread, &QThread::finished,
            m_scanWorker, &QObject::deleteLater);
    m_scanThread->start(QThread::LowPriority);
}

void PlaybackDriver::onUmrecScanDone()
{
    if (!m_opening || !m_scanWorker || !m_umrecMode)
        return;
    // Результаты скана: диапазон и буферы датаграмм переносятся в
    // очередь прогона (копия в GUI-потоке; воркер потом удаляется)
    m_umrecMinMs = m_scanWorker->haveData ? m_scanWorker->minMs
                                          : m_umrecWall0;
    m_umrecMaxMs = qMax(m_scanWorker->maxMs, m_umrecMinMs);
    m_umrecScan.chunks.clear();
    m_umrecScan.chunks.reserve(m_scanWorker->chunks.size());
    for (const UmrecScanWorker::Chunk &c : m_scanWorker->chunks)
        m_umrecScan.chunks.append(qMakePair(c.wallMs, c.payload));
    m_umrecScan.schemas.clear();
    for (const UmrecScanWorker::Chunk &c : m_scanWorker->schemas)
        m_umrecScan.schemas.append(c.payload);
    m_umrecScan.minMs = m_scanWorker->minMs;
    m_umrecScan.maxMs = m_scanWorker->maxMs;
    m_umrecScan.haveData = m_scanWorker->haveData;
    m_umrecScan.schemasApplied = false;

    // Первая позиция — первое данное файла (прежний якорь openUmrec):
    // прогон до неё идёт пакетами; пустое начало файла пропускается
    // с пояснением в журнал (как у .utrar)
    m_virtualNow = m_umrecMinMs;
    const quint64 skipped = m_umrecScan.haveData && m_umrecMinMs > m_umrecWall0
        ? m_umrecMinMs - m_umrecWall0 : 0;
    if (skipped > 2000)
        emit m_state->archiveEventMessage(QStringLiteral(
            "Начало файла без данных (%1 с) — воспроизведение начато "
            "с первых данных")
            .arg(double(skipped) / 1000.0, 0, 'f', 1));

    // Прогон: схемы — первым пакетом, затем данные до стартовой позиции
    // (нулевая = пусто). Позиция в очереди — m_umrecRunPos.
    m_umrecRunTarget = m_virtualNow;
    m_umrecRunPos = 0;
    m_umrecRunActive = true;
    m_wasPlayingBeforeRun = false;
    emit busy(QStringLiteral("прогон к позиции"), 0.0);
    if (!m_chunkTimer.isActive())
        m_chunkTimer.start();
}

void PlaybackDriver::onUmrecScanFailed(const QString &error)
{
    if (!m_opening || !m_umrecMode)
        return;
    const QString failedPath = m_path;   // до close(): путь для openFailed
    m_opening = false;
    m_ready = false;
    m_umrecMode = false;
    m_reader.close();
    m_umrecReader.close();
    m_path.clear();
    m_state->endPlaybackRestore();
    emit openFailed(failedPath, error);
    emit stopped();
}

// Метки/note файла захвата (.umrec.marks.json) — в журнал архива: при
// фоновом (openUmrec) и синхронном (openUmrecSync) открытии
void PlaybackDriver::logCaptureMarks(const QString &path)
{
    // Метки/note файла захвата (unimon v1.0.2, .umrec.marks.json):
    // АРМ-ШН метки показывает в журнале архива (на шкалу своего
    // воспроизведения они не наносятся). Уведомление о метках host
    // подтверждает владельцу файла (АРМ-ШН), что его метки прочитаны
    // из файла, который мог писаться и предыдущим запуском.
    {
        UmrecMarkStore marks;
        if (marks.load(UmrecMarkStore::markFileFor(path))) {
            int hostMarks = 0, userMarks = 0, agentMarks = 0;
            for (const UmrecMark &mk : marks.marks()) {
                switch (mk.author) {
                case UmrecMarkAuthor::Host: ++hostMarks; break;
                case UmrecMarkAuthor::Agent: ++agentMarks; break;
                case UmrecMarkAuthor::User:  ++userMarks;  break;
                }
            }
            if (!marks.isEmpty()) {
                QStringList parts;
                if (userMarks) parts << QStringLiteral("метки человека: %1")
                                         .arg(userMarks);
                if (hostMarks) parts << QStringLiteral("метки программы: %1")
                                         .arg(hostMarks);
                if (agentMarks) parts << QStringLiteral("метки агента: %1")
                                         .arg(agentMarks);
                emit m_state->archiveEventMessage(QStringLiteral(
                    "Файл захвата: метки — %1")
                    .arg(parts.join(QStringLiteral(", "))));
                if (!marks.note().isEmpty())
                    emit m_state->archiveEventMessage(QStringLiteral(
                        "Описание захвата: %1").arg(marks.note()));
            }
        }
    }

}


// Синхронное открытие .umrec (автотесты, маленькие файлы): прежний
// блокирующий путь — один проход файла, прогон до первой позиции.
bool PlaybackDriver::openUmrecSync(const QString &path, QString *err)
{
    const bool advancing = (m_reader.isOpen() || m_umrecMode);
    const QString prevPath = m_path;
    m_skipRestoreOnce = advancing;
    m_quietClose = advancing;
    close();
    m_quietClose = false;
    m_umrecMode = false;

    QString umErr;
    if (!m_umrecReader.open(path, &umErr)) {
        if (err)
            *err = umErr;
        if (advancing) {
            m_state->endPlaybackRestore();
            emit stopped();
        }
        return false;
    }

    m_umrecWall0 = quint64(qMax<qint64>(0, m_umrecReader.info().startWallMs));
    m_umrecMono0 = m_umrecReader.info().startMonoUs;
    m_umrecMinMs = m_umrecWall0;
    m_umrecMaxMs = m_umrecWall0;
    m_umrecHasNext = false;
    // ОДИН проход: границы + известные схемы (прогон сразу) + буфер
    // всех датаграмм (v1.0.4: тики воспроизведения читают из этой
    // очереди, как и в асинхронном режиме)
    UmrecDatagram d;
    m_umrecMaxMs = 0;
    m_umrecScan.chunks.clear();
    m_umrecScan.schemas.clear();
    m_umrecScan.schemasApplied = true;   // прогнаны ниже
    while (m_umrecReader.next(d)) {
        const quint8 *pd = reinterpret_cast<const quint8 *>(
            d.payload.constData());
        const bool isSchema = d.payload.size() >= 4
            && pd[0] == 0xD5 && pd[1] == 0xB7 && pd[3] == 0;
        if (d.knownSchema || isSchema) {
            if (m_udpParser)
                m_udpParser->feedMessage(d.payload);
            continue;
        }
        const quint64 wall = umrecWallOf(d);
        m_umrecScan.chunks.append(qMakePair(wall, d.payload));
        m_umrecMaxMs = qMax(m_umrecMaxMs, wall);
    }
    // Первая не-схемная запись — стартовая позиция (якорь). Файл с
    // единственной записью: m_umrecNext остаётся пустым (hasNext
    // false) — обращение к chunks[1] при size==1 было выходом за
    // границы (краш на маленьких файлах, v1.0.4)
    if (!m_umrecScan.chunks.isEmpty()) {
        m_umrecMinMs = m_umrecScan.chunks.first().first;
        if (m_umrecScan.chunks.size() > 1) {
            m_umrecNext = UmrecItem{ m_umrecScan.chunks.at(1).first,
                                     m_umrecScan.chunks.at(1).second };
            m_umrecHasNext = true;
        } else {
            m_umrecHasNext = false;
        }
        m_umrecRunPos = 2;   // chunks[0] применён ниже, chunks[1] — в m_umrecNext
    } else {
        m_umrecMinMs = m_umrecMaxMs = m_umrecWall0;
        m_umrecHasNext = false;
        m_umrecRunPos = 0;
    }

    m_path = path;
    m_umrecMode = true;
    m_hasNext = false;
    m_fullGapMs = 2000;
    m_opening = false;
    m_ready = true;

    m_virtualNow = m_umrecMinMs;
    m_state->beginPlaybackReset();
    // Первое применение: первая запись файла — прямо из очереди chunks
    // (файл прочитан одним проходом, m_umrecReader стоит в конце)
    if (!m_umrecScan.chunks.isEmpty() && m_udpParser)
        m_udpParser->feedMessage(m_umrecScan.chunks.first().second);
    m_state->applyPlaybackMirror(m_virtualNow, false);
    m_state->rebaseAliveToDisplayed();

    logCaptureMarks(path);
    emit opened(path, m_umrecMaxMs);
    emit positionChanged(m_virtualNow);
    if (advancing && path != prevPath)
        emit fileSwitched(path);
    return true;
}

// Время датаграммы .umrec в «стенных» мс файла
quint64 PlaybackDriver::umrecWallOf(const UmrecDatagram &d) const
{
    const qint64 dtMs = (d.pcUs - m_umrecMono0) / 1000;
    return quint64(qMax<qint64>(0, qint64(m_umrecWall0) + dtMs));
}

void PlaybackDriver::play()
{
    if ((!m_reader.isOpen() && !m_umrecMode) || m_playing)
        return;
    // v1.0.4: идёт пакетный прогон (открытие/seek) — запомнить, что
    // оператор хочет воспроизведение: finishUmrecRun запустит таймер
    // сам, когда прогон дойдёт до цели
    if (m_umrecRunActive) {
        m_wasPlayingBeforeRun = true;
        return;
    }
    m_playing = true;
    m_anchorRealMs = QDateTime::currentMSecsSinceEpoch();
    m_anchorVirtualMs = m_virtualNow;
    m_timer.start();
    emit started();
}

void PlaybackDriver::pause()
{
    if (!m_playing)
        return;
    m_playing = false;
    m_timer.stop();
}

void PlaybackDriver::setSpeed(double s)
{
    if (s <= 0) s = 1.0;
    if (m_playing) {
        // пересчитать якорь, чтобы смена скорости не скакнула
        const qint64 real = QDateTime::currentMSecsSinceEpoch();
        m_virtualNow = m_anchorVirtualMs
                     + quint64(qreal(real - m_anchorRealMs) * m_speed);
        m_anchorRealMs = real;
        m_anchorVirtualMs = m_virtualNow;
    }
    m_speed = s;
}

void PlaybackDriver::seekTo(quint64 wallMs)
{
    if (!m_reader.isOpen() && !m_umrecMode)
        return;
    if (wallMs < minTime()) wallMs = minTime();
    if (wallMs > maxTime()) wallMs = maxTime();
    if (m_umrecMode && m_syncMode) {
        // Синхронный режим (автотесты): прежний блокирующий путь —
        // прогон файла до позиции сразу, без пакетов
        const bool wasPlaying = m_playing;
        m_playing = false;
        m_timer.stop();
        m_state->beginPlaybackReset();
        m_umrecHasNext = false;
        m_state->rebaseAliveToDisplayed();
        // Прогон из очереди (файл прочитан одним проходом при openSync)
        for (int i = 0; i < m_umrecScan.chunks.size(); ++i) {
            if (m_umrecScan.chunks.at(i).first > wallMs) {
                m_umrecNext = UmrecItem{ m_umrecScan.chunks.at(i).first,
                                         m_umrecScan.chunks.at(i).second };
                m_umrecHasNext = true;
                m_umrecRunPos = i + 1;
                break;
            }
            if (m_udpParser)
                m_udpParser->feedMessage(m_umrecScan.chunks.at(i).second);
            m_umrecRunPos = i + 1;
        }
        m_state->applyPlaybackMirror(wallMs, true);
        m_virtualNow = wallMs;
        m_anchorVirtualMs = wallMs;
        m_anchorRealMs = QDateTime::currentMSecsSinceEpoch();
        for (auto it = m_state->m_pbUtrs.begin();
             it != m_state->m_pbUtrs.end(); ++it)
            emit m_state->utrChanged(it.key());
        if (wasPlaying) {
            m_playing = true;
            m_timer.start();
        }
        emit positionChanged(m_virtualNow);
        return;
    }
    if (m_umrecMode) {
        // v1.0.5 (П2): перемотка .umrec — два пути.
        //  * ВПЕРЁД (цель не позади текущей позиции прогона) —
        //    ИНКРЕМЕНТАЛЬНО от достигнутой позиции очереди: прогоня-
        //    ются только датаграммы между старой и новой позицией,
        //    файл с начала НЕ перечитывается (v1.0.4 всегда начинал
        //    заново — переход вперёд на соседний % ползунка стоил
        //    столько же, сколько переход к концу файла).
        //  * НАЗАД — тихий rewind с начала (зеркало прогонов не
        //    хранится); отображение НЕ сбрасывается в «НЕТ ДАННЫХ»:
        //    прежние данные остаются на схеме, пока прогон не дойдёт
        //    до цели (v1.0.4 звал beginPlaybackReset — модули
        //    «промаргивали» фиолетовым на каждом переходе назад).
        // Пауза/возобновление — БЕЗ сигналов (started/stopped не
        // излучаются: перемотка не «начинает» и не «заканчивает»
        // воспроизведение — панель и журнал не дёргаются).
        // Новый seek во время прогона меняет цель: ушедшие дальше
        // пакеты перегоняются rewind-ом.
        const bool wasPlaying = m_playing;
        m_playing = false;
        m_timer.stop();
        const bool forward = wallMs >= m_virtualNow && m_umrecRunPos > 0;
        if (!forward) {
            // назад (или первый прогон после скана): с начала очереди,
            // зеркало воспроизведения — с нуля
            m_umrecRunPos = 0;
            m_state->resetPlaybackMirror();
            m_umrecScan.schemasApplied = false;
            m_umrecHasNext = false;
        }
        m_umrecRunTarget = wallMs;
        m_umrecRunActive = true;
        m_wasPlayingBeforeRun = wasPlaying;
        emit busy(QStringLiteral("прогон к позиции"),
                  m_umrecScan.chunks.isEmpty() ? 0.0
                  : double(m_umrecRunPos)
                    / double(m_umrecScan.chunks.size()));
        if (!m_chunkTimer.isActive())
            m_chunkTimer.start();
        return;
    }
    // .utrar: индекс готов — переход мгновенный (СНАЧАЛА переводим
    // виртуальные часы, потом применяем записи: во время применения
    // каждой записью излучается utrChanged, и его обработчики проверяют
    // TTL через nowMs() == m_virtualNow. Если часы ещё стоят на старой
    // позиции, свежие записи выглядят «из будущего», беззнаковая
    // разность времени переполняется и живые модули на миг считаются
    // потерянными (фиолетовые) — и остаются такими, пока для них не
    // придёт следующая запись).
    m_virtualNow = wallMs;
    applyUpTo(wallMs, false);
    m_anchorVirtualMs = wallMs;
    m_anchorRealMs = QDateTime::currentMSecsSinceEpoch();
    emit positionChanged(m_virtualNow);
}

// v1.0.4: ОДИН пакет прогона .umrec. Применяет до kChunkBudget
// датаграмм (схемы — первыми, один раз), затем переносит собранное
// состояние в отображение. Если цель достигнута — finishUmrecRun
// (перевод часов, якорь, ОДНА пачка перерисовки, позиция). Ритм —
// m_chunkTimer (40 мс): между пакетами GUI-поток обслуживает события,
// окно не виснет.
void PlaybackDriver::applyUmrecChunk()
{
    if (!m_umrecMode || !m_umrecRunActive)
        return;
    // Бюджет пакета — по ВРЕМЕНИ (~30 мс на пакет): производительность
    // машины разная, а фиксированный счётчик на слабой машине занимал
    // больше 40 мс (рывки), на быстрой — недоиспользовал время (прогон
    // 3.7 млн дгр тянулся бы минуты). Теперь каждый пакет работает
    // ровно 30 мс, между пакетами GUI-поток обслуживает события.
    QElapsedTimer budget;
    budget.start();
    const int kMaxChunk = 200000;   // страховка от бесконечного пакета
    // Схемы — первым пакетом (идемпотентны)
    if (!m_umrecScan.schemasApplied) {
        if (m_udpParser)
            for (const QByteArray &s : m_umrecScan.schemas)
                m_udpParser->feedMessage(s);
        m_umrecScan.schemasApplied = true;
    }
    const int total = m_umrecScan.chunks.size();
    int done = 0;
    // v1.0.5 (П2): виртуальные часы двигаются ВМЕСТЕ с прогоном —
    // по времени последней применённой датаграммы (не «сразу в цель»):
    // applyPlaybackMirror ставит lastUpdateMs = wall, и если часы
    // стоят на старой позиции, TTL-тик onTick между пакетами видит
    // lastUpdate - now > TTL (беззнаковый underflow) — модуль мигает
    // фиолетовым, а по завершении прогона журнал пишет «связь
    // восстановлена (архив)». Часы на позиции прогона дают TTL-тик
    // корректное «сейчас»
    quint64 reached = m_virtualNow;
    while (m_umrecRunPos < total) {
        const auto &c = m_umrecScan.chunks.at(m_umrecRunPos);
        if (c.first > m_umrecRunTarget)
            break;               // дальше цели — стоп
        if (m_udpParser)
            m_udpParser->feedMessage(c.second);
        reached = c.first;
        ++m_umrecRunPos;
        if (++done >= kMaxChunk || budget.elapsed() >= 30)
            break;               // время пакета вышло — продолжим в следующем
    }
    m_virtualNow = qMax(m_virtualNow, qMin(reached, m_umrecRunTarget));
    // Промежуточный перенос в отображение (тихо) — модули «оживают»
    // по мере прогона, без лавины utrChanged. Кламп времени — не в
    // будущее относительно часов (v1.0.5 (П2): lastUpdate из будущего
    // = тот же underflow TTL)
    m_state->applyPlaybackMirror(m_virtualNow, true);
    if (m_umrecRunPos >= total
        || (m_umrecRunPos < total
            && m_umrecScan.chunks.at(m_umrecRunPos).first > m_umrecRunTarget)) {
        // Цель достигнута (или файл кончился)
        finishUmrecRun();
        return;
    }
    // Прогресс: доля очереди
    emit busy(QStringLiteral("прогон к позиции"),
              total > 0 ? double(m_umrecRunPos) / double(total) : 1.0);
}

// v1.0.4: прогон .umrec до цели завершён — перевод часов, якорь,
// ОДНА пачка перерисовки по всем модулям зеркала (как прежний seek).
void PlaybackDriver::finishUmrecRun()
{
    m_umrecRunActive = false;
    m_chunkTimer.stop();
    m_virtualNow = m_umrecRunTarget;
    m_anchorVirtualMs = m_umrecRunTarget;
    m_anchorRealMs = QDateTime::currentMSecsSinceEpoch();
    // Хвост очереди (после цели) — «следующая к применению» для
    // дальнейшего воспроизведения
    if (m_umrecRunPos < m_umrecScan.chunks.size()) {
        m_umrecNext = UmrecItem{ m_umrecScan.chunks.at(m_umrecRunPos).first,
                                 m_umrecScan.chunks.at(m_umrecRunPos).second };
        m_umrecHasNext = true;
    } else {
        m_umrecHasNext = false;
    }
    // v1.0.5 (П2): финальный перенос зеркала — СНАЧАЛА данные и
    // часы, ПОТОМ кэш активности. Прежний порядок (rebase до
    // применения последних датаграмм пакета) на перемотке НАЗАД
    // оставал кэш «живы по старой позиции» — первый тик после
    // seek видел «ожили» и писал «связь восстановлена (архив)»
    m_state->applyPlaybackMirror(m_virtualNow, true);
    // После перемотки назад: модули, которых в файле до цели не было
    m_state->pruneDisplayToPlayback();
    m_state->rebaseAliveToDisplayed();
    // ОДНА пачка перерисовки по всем модулям зеркала
    for (auto it = m_state->m_pbUtrs.begin();
         it != m_state->m_pbUtrs.end(); ++it)
        emit m_state->utrChanged(it.key());
    emit busy(QString(), 1.0);
    if (m_opening) {
        // Открытие файла завершено прогоном до стартовой позиции
        m_opening = false;
        m_ready = true;
        emit opened(m_path, m_umrecMaxMs);
        emit ready(m_path);
    }
    if (m_wasPlayingBeforeRun) {
        m_playing = true;
        m_timer.start();
    }
    emit positionChanged(m_virtualNow);
}

ArchiveReader::Entry PlaybackDriver::entryAfter(quint64 wallMs) const
{
    ArchiveReader::Entry best;
    // Индекс просматривается полностью: часовой файл может содержать
    // записи нескольких запусков приложения, и время не обязано быть
    // строго монотонным по порядку в файле.
    for (const ArchiveReader::Entry &e : m_reader.index()) {
        if (e.wall <= wallMs && (best.offset == 0 || e.wall >= best.wall))
            best = e;
    }
    return best;
}

void PlaybackDriver::applyUpTo(quint64 wallMs, bool emitEach)
{
    // Быстрое применение всех записей до wallMs:
    // 1) находим последний полный снимок (type=1) не позже wallMs;
    // 2) применяем его, затем все записи до wallMs подряд.
    // Поиск — полным просмотром индекса (время в файле может «прыгать»
    // после перезапусков приложения внутри часа).
    ArchiveReader::Entry anchor = entryAfter(m_reader.minTime());
    ArchiveReader::Entry fullAnchor;
    for (const ArchiveReader::Entry &e : m_reader.index()) {
        if (e.wall <= wallMs && e.type == 1
            && (fullAnchor.offset == 0 || e.wall >= fullAnchor.wall))
            fullAnchor = e;
    }
    quint64 startOffset;
    if (fullAnchor.offset != 0) {
        startOffset = fullAnchor.offset;
        // Сброс состояния перед применением полного снимка не требуется:
        // FULL содержит все УТР, отсутствующие в нём считаются молчащими
        // и будут погашены TTL-механизмом.
    } else {
        startOffset = anchor.offset;
    }
    if (startOffset == 0)
        startOffset = m_reader.index().isEmpty() ? 0 : m_reader.index().first().offset;

    ArchiveReader::Record rec;
    if (!m_reader.readAt(startOffset, rec))
        return;
    // Раунд 49 (П1): прогон (seek/открытие) — тихий: записи применяются
    // без utrChanged на каждую (замораживание окна на клике ползунка),
    // после прогона — ОДНА пачка перерисовки по затронутым модулям
    const bool quiet = !emitEach;
    QSet<int> touched;
    if (quiet)
        m_state->setPlaybackQuiet(true);
    forever {
        if (rec.hdr.wall > wallMs) {
            // запись за границей — она будет следующей при воспроизведении
            m_next = rec;
            m_hasNext = true;
            break;
        }
        // записи «из прошлого» (раньше снимка — перезапуск приложения
        // внутри часа) не перезаписывают более свежее состояние
        if (rec.hdr.type != 3 && rec.hdr.wall >= fullAnchor.wall) {
            // сетевые события архива на ход воспроизведения не влияют
            for (const utr::UtrData &u : rec.utrs) {
                m_state->applyArchived(u, rec.hdr.wall);
                touched.insert(u.module);
            }
        }
        if (!m_reader.readNext(rec)) {
            // конец файла: следующей записи нет
            m_hasNext = false;
            break;
        }
    }
    // Раунд 49 (П1): снятие тихого режима + ОДНА пачка перерисовки
    // по затронутым модулям (вместо тысяч utrChanged во время прогона).
    // v1.0.5 (П2): rebase здесь УБРАН (вносился для гашения журнала,
    // но гасил и ПРАВДИВЫЕ события: переход в «пустоту» архива обязан
    // журналировать потерю по TTL — регресс pb_switch D). Для .utrar
    // ложных событий нет: часы переводятся ДО применения записей
    // (seekTo), TTL каждой применённой записи корректен сразу;
    // edge-детектор onTick видит только реальные изменения состояния
    if (quiet) {
        m_state->setPlaybackQuiet(false);
        for (int m : touched)
            emit m_state->utrChanged(m);
    }
    Q_UNUSED(emitEach);
}

void PlaybackDriver::tick()
{
    if (!m_playing || (!m_reader.isOpen() && !m_umrecMode))
        return;
    // v1.0.4: пока идёт пакетный прогон (seek/открытие), тики
    // воспроизведения не двигают позицию — иначе часы обогнали бы цель
    if (m_umrecRunActive)
        return;
    const qint64 real = QDateTime::currentMSecsSinceEpoch();
    m_virtualNow = m_anchorVirtualMs
                 + quint64(qreal(real - m_anchorRealMs) * m_speed);
    if (m_virtualNow > maxTime())
        m_virtualNow = maxTime();

    if (m_umrecMode) {
        // Захват .umrec (v1.0.4): датаграммы читаются из очереди скана
        // (файл уже прочитан фоном); применение — напрямую, как раньше
        const int total = m_umrecScan.chunks.size();
        bool touched = false;
        while (m_umrecHasNext && m_umrecNext.wallMs <= m_virtualNow) {
            if (m_udpParser)
                m_udpParser->feedMessage(m_umrecNext.payload);
            touched = true;
            if (m_umrecRunPos < total) {
                m_umrecNext = UmrecItem{
                    m_umrecScan.chunks.at(m_umrecRunPos).first,
                    m_umrecScan.chunks.at(m_umrecRunPos).second };
                ++m_umrecRunPos;
            } else {
                m_umrecHasNext = false;
            }
        }
        // Перенос собранного зеркала в отображение с файловым временем.
        // v1.0.5 (П4): если датаграммы применялись — НЕ тихо: графики
        // каналов и АЦП строят точки по utrChanged (тот же контракт,
        // что у .utrar — applyArchived излучает на каждую запись);
        // при quiet точки .umrec вообще не попадали в графики
        if (touched) {
            m_state->applyPlaybackMirror(m_virtualNow, false);
        } else {
            m_state->applyPlaybackMirror(m_virtualNow, true);
        }
    } else {
        while (m_hasNext && m_next.hdr.wall <= m_virtualNow) {
            if (m_next.hdr.type != 3)
                for (const utr::UtrData &u : m_next.utrs)
                    m_state->applyArchived(u, m_next.hdr.wall);
            if (!m_reader.readNext(m_next)) {
                m_hasNext = false;
                break;
            }
        }
    }

    if (m_virtualNow >= maxTime() && !(m_umrecMode ? m_umrecHasNext : m_hasNext)) {
        // Достигнут конец файла — пауза; дальнейшие действия (автопереход
        // на следующий файл или выход в оперативный режим) решает панель
        // воспроизведения по сигналу reachedEnd().
        pause();
        emit positionChanged(m_virtualNow);
        emit reachedEnd();
        return;
    }
    emit positionChanged(m_virtualNow);
}

// ---------------------------------------------------------------------------
// AppState

#include "PlaybackDriver.moc"
