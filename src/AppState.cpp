#include "AppState.h"

#include <QDateTime>
#include <QVector>
#include <QDir>
#include <QSet>
#include <QThread>

// ---------------------------------------------------------------------------
AppState::AppState(QObject *parent)
    : QObject(parent)
    , m_playback(this)
{
    m_liveWall0 = quint64(QDateTime::currentMSecsSinceEpoch());
    m_liveClock.start();
    // Воспроизведение .umrec — свой парсер и своё зеркало (не живое)
    connect(&m_pbParser, &UdpTelemetry::batchReady,
            this, &AppState::applyPlaybackBatch);
    m_playback.setUdpTelemetry(&m_pbParser);
    m_tick.setInterval(250);
    connect(&m_tick, &QTimer::timeout, this, &AppState::onTick);
    m_tick.start();

    // Коалесценция обновлений живых данных (см. flushLiveDirty)
    m_liveFlush.setInterval(80);
    connect(&m_liveFlush, &QTimer::timeout, this, &AppState::flushLiveDirty);
    // Сообщения архива (часть начата/удалена, мало места) — в журнал
    connect(&m_recorder, &ArchiveRecorder::message,
            this, &AppState::eventMessage);
    connect(&m_recorder, &ArchiveRecorder::failed,
            this, &AppState::onRecorderFailed);
    m_recordRetry.setInterval(kRecordRetryMs);
    connect(&m_recordRetry, &QTimer::timeout, this, &AppState::retryRecording);
}

void AppState::setScheme(const SchemeConfig &cfg)
{
    m_scheme = cfg;
    m_settings = cfg.settings;
    // Полная перезагрузка схемы: сбрасываем накопленные состояния УТР.
    m_utrs.clear();
    m_alive.clear();
    m_liveUtrs.clear();
    m_liveAlive.clear();
    m_pbUtrs.clear();
    m_pbTouched.clear();
    emit schemeChanged();
}

void AppState::settingsChanged()
{
    // Настройки (TTL, мА/ед.) применяются немедленно при следующем tick().
}

quint64 AppState::nowMs() const
{
    if (m_playback.isOpen())
        return m_playback.position();
    return liveNowMs();
}

int AppState::ttlForMode() const
{
    quint64 ttl = quint64(qMax(100, m_settings.ttlMs));
    if (m_playback.isOpen()) {
        // Архив хранит только изменения: «молчание» модуля между
        // FULL-снимками — нормально. TTL берём с запасом от фактического
        // интервала снимков открытого файла (не более 60 с).
        const quint64 need = m_playback.fullGapMs() + 5000;
        ttl = qMax(ttl, qMin(need, quint64(60000)));
    }
    return int(ttl);
}

bool AppState::isAlive(const utr::UtrData &d) const
{
    return utr::utrAlive(d, nowMs(), ttlForMode());
}

QVector<int> AppState::ringModules() const
{
    // Порядок кольца ВОЛС — порядок УТР в схеме слева направо
    QVector<int> ring;
    for (const SchemeObject &o : m_scheme.objects)
        for (const UtrDesc &u : o.utrs)
            ring << u.module;
    return ring;
}

fiber::Result AppState::fiberHealth() const
{
    const QVector<int> ring = ringModules();
    const quint64 now = nowMs();
    // Воспроизведение архива: lane не записывается — короткий таймаут
    // копий не применяем (там свои, расширенные TTL)
    const int laneTtl = isPlaybackMode() ? ttlForMode() : m_settings.laneTtlMs;
    return m_fiberConfirm.apply(
        fiber::evaluate(ring, m_utrs, now, ttlForMode(), laneTtl,
                        fiber::armLinkIndex(ring, m_scheme.armLinkA,
                                            m_scheme.armLinkB)),
        now, kFiberConfirmMs);
}

fiber::Result AppState::liveFiberHealth() const
{
    const QVector<int> ring = ringModules();
    const quint64 now = liveNowMs();
    return m_liveFiberConfirm.apply(
        fiber::evaluate(ring, m_liveUtrs, now, m_settings.ttlMs,
                        m_settings.laneTtlMs,
                        fiber::armLinkIndex(ring, m_scheme.armLinkA,
                                            m_scheme.armLinkB)),
        now, kFiberConfirmMs);
}

// Слияние одной записи udiag в состояние УТР (живое и воспроизведения).
// now = 0 — время не трогать (воспроизведение: время ставит перенос
// в отображение по позиции архива)
static void mergeUdiagLine(utr::UtrData &d, const TelemetryBatch::UdiagLine &l,
                           quint64 now)
{
    // lane HSR-тега = порт УТР-ОТПРАВИТЕЛЯ, из которого ушла эта копия
    // кадра (0 — A, 1 — B). Хранится как есть: обрыв кольца определяется
    // по тому, какие копии доходят (FiberDiag.h). Без тега (UDP-приём,
    // архив .umrec) — lane = -1, часы копий не заводятся
    if (now != 0 && (l.hsrLane == 0 || l.hsrLane == 1))
        d.laneAliveMs[l.hsrLane] = now;
    // Контроль потерь: SEQ сообщений растёт на каждый пакет; внутри
    // одной пачки записей SEQ общий — считаем потери по смене пакета.
    const qint32 delta = qint32(quint16(l.msgSeq) - quint16(d.udiagLastSeq));
    if (l.msgSeq > 0 && delta > 1 && delta < 1000)
        d.seqLost += (delta - 1);
    if (l.msgSeq > 0)
        d.udiagLastSeq = l.msgSeq;
    d.devTimeMs = l.devTimeMs;
    if (l.chIdx >= 0 && l.chIdx < utr::ChCount) {
        // Канальная запись udiag: SEQ и время сообщений переносятся в
        // данные канала (в записи их нет — только в заголовке/метке)
        utr::ChannelData c = l.data;
        c.devTime = l.devTimeMs;
        c.seq = l.msgSeq;
        d.ch[l.chIdx] = c;
    } else {
        // Запись LOGIC
        d.fsmId = l.fsmId; d.fsm = l.fsm; d.fsmLine = l.fsmLine;
        if (l.hasResets) {
            d.rstLocal = l.rstLocal;
            d.rstRemote = l.rstRemote;
            d.rstDone = l.rstDone;
            d.wdState = l.wdState;
            d.lockCnt = l.lockCnt;
            d.hasResets = true;
        }
        d.hasLogic = true;
    }
    d.packets++;
    if (now == 0)
        return;
    d.lastUpdateMs = qMax(d.lastUpdateMs, now);
    // Скорость приёма на модуль: окно 5 с, обновление раз в окно
    if (d.ppsMarkMs == 0) {
        d.ppsMarkMs = qint64(now);
        d.ppsMark = d.packets;
    } else if (qint64(now) - d.ppsMarkMs >= 5000) {
        d.ppsWindow = (d.packets - d.ppsMark) * 1000
                      / quint64(qMax<qint64>(1, qint64(now) - d.ppsMarkMs));
        d.ppsMarkMs = qint64(now);
        d.ppsMark = d.packets;
    }
}

void AppState::applyLiveBatch(const TelemetryBatch &batch)
{
    // Живые данные накапливаются и записываются в архив ВСЕГДА —
    // в том числе во время воспроизведения архива (запись непрерывна,
    // пока приложение запущено). Отображение (m_utrs) во время
    // воспроизведения управляется архивом.
    const quint64 now = liveNowMs();
    QSet<int> touched;
    const auto schemeHasModule = [this](int m) {
        for (const SchemeObject &o : m_scheme.objects)
            for (const UtrDesc &u : o.utrs)
                if (u.module == m) return true;
        return false;
    };
    for (const TelemetryBatch::UdiagLine &l : batch.lines) {
        utr::UtrData &d = m_liveUtrs[l.module];
        const bool fresh = (d.packets == 0);
        if (fresh) {
            d.module = l.module;
            if (!l.deviceName.isEmpty())
                d.deviceName = l.deviceName;
            const bool known = m_scheme.valid && schemeHasModule(l.module);
            if (!known)
                emit eventMessage(QStringLiteral(
                    "Получены данные от УТР (адрес %1)%2")
                    .arg(l.module)
                    .arg(m_scheme.valid ?
                         QStringLiteral(" — нет в схеме перегона, "
                                        "показан как неконфигурированный. "
                                        "Прошивка v1.0.3 нумерует УТР "
                                        "внутренне с нуля (source 0..N-1), "
                                        "АРМ показывает адрес = source+1")
                         : QString()));
        }
        // Контроль перезапуска устройства: наработка (заголовок udiag
        // time_us) скакнула НАЗАД больше чем на секунду (дрожь порядка
        // десятков мс между записями — норма) — УТР перезапустился.
        if (d.devTimeMs != 0) {
            const qint32 back = qint32(d.devTimeMs - l.devTimeMs);
            if (back > 1000) {
                emit eventMessage(QStringLiteral(
                    "УТР %1: перезапуск устройства (наработка %2 → %3, "
                    "«назад» на %4 с)")
                    .arg(l.module)
                    .arg(utr::uptimeString(d.devTimeMs),
                         utr::uptimeString(l.devTimeMs))
                    .arg(double(back) / 1000.0, 0, 'f', 1));
                umrecAddMark(QStringLiteral("перезапуск УТР %1")
                                 .arg(l.module),
                             QStringLiteral("УТР %1").arg(l.module));
            }
        }
        mergeUdiagLine(d, l, now);
        touched.insert(l.module);
    }
    const bool playing = m_playback.isOpen();
    for (int m : touched) {
        // Непрерывная запись живых данных в прежний архив .utrar
        if (m_writer.isActive())
            m_writer.recordUtr(m_liveUtrs[m]);
        // Отображение — только в оперативном режиме. Сигнал отложен
        // (коалесценция): данные применяются сразу, а перерисовка схемы
        // и панелей — пачкой, не чаще ~12 раз в секунду.
        if (!playing) {
            m_utrs[m] = m_liveUtrs[m];
            markLiveDirty(m);
        }
    }
}

void AppState::applyPlaybackBatch(const TelemetryBatch &batch)
{
    // Воспроизведение .umrec: только зеркало воспроизведения — без
    // журнала, меток, записи архива и без живых часов
    for (const TelemetryBatch::UdiagLine &l : batch.lines) {
        utr::UtrData &d = m_pbUtrs[l.module];
        if (d.packets == 0) {
            d.module = l.module;
            if (!l.deviceName.isEmpty())
                d.deviceName = l.deviceName;
        }
        mergeUdiagLine(d, l, 0);
        m_pbTouched.insert(l.module);
    }
}

// Модуль получил свежие живые данные — отложенная отрисовка.
void AppState::markLiveDirty(int module)
{
    const bool wasEmpty = m_liveDirty.isEmpty();
    m_liveDirty.insert(module);
    if (wasEmpty && !m_liveFlush.isActive())
        m_liveFlush.start();
}

// Пачка сигналов utrChanged для модулей с новыми данными (раз в 80 мс).
void AppState::flushLiveDirty()
{
    if (m_liveDirty.isEmpty()) {
        m_liveFlush.stop();
        return;
    }
    if (m_playback.isOpen()) {
        // Отображение управляется архивом — живые обновления не нужны
        m_liveDirty.clear();
        m_liveFlush.stop();
        return;
    }
    for (int m : m_liveDirty)
        emit utrChanged(m);
    m_liveDirty.clear();
    m_liveFlush.stop();
}

void AppState::networkStateChanged(bool up)
{
    if (m_writer.isActive())
        m_writer.recordNetEvent(up ? 0 : 1, 0);
}

void AppState::applyArchived(const utr::UtrData &d, quint64 wallMs)
{
    utr::UtrData &dst = m_utrs[d.module];
    dst = d;                       // полная замена состояния УТР
    dst.module = d.module;
    dst.lastUpdateMs = wallMs;     // TTL-часы — архивное время
    // Раунд 44 (П2): lane-часы портов ВОЛС — по архивному времени.
    // Раунд 49 (П2): переносится ЗАПИСАННОЕ значение часов, не
    // «сейчас записи»: часы могли просрочиться ДО записи (порт
    // умер раньше) — «омоложение» прятало мёртвый порт. Значение
    // «последний кадр lane» не моложе времени записи: клампим
    // сверху wallMs (запись из «прошлого» при перезапуске часа)
    for (int lane = 0; lane < 2; ++lane)
        if (d.laneAliveMs[lane] != 0)
            dst.laneAliveMs[lane] = qMin(d.laneAliveMs[lane], wallMs);
    // Раунд 49 (П1): во время перемотки (seek) записи применяются
    // тихо — лавина utrChanged по всем записям прогона замораживала
    // окно; перерисовка идёт одним сигналом после прогона
    if (!m_playbackQuiet)
        emit utrChanged(d.module);
}

void AppState::onTick()
{
    const quint64 realNow = liveNowMs();
    bool statsDirty = false;

    // --- Живые данные: TTL по реальным часам; события — в основной журнал.
    // Проверка выполняется всегда, в том числе во время воспроизведения —
    // журнал событий фиксирует их непрерывно.
    for (auto it = m_liveUtrs.begin(); it != m_liveUtrs.end(); ++it) {
        const int m = it.key();
        const bool alive = utr::utrAlive(it.value(), realNow, m_settings.ttlMs);
        const bool was = m_liveAlive.value(m, false);
        if (alive != was) {
            m_liveAlive[m] = alive;
            if (alive) {
                emit utrRestored(m);
                emit eventMessage(QStringLiteral(
                    "УТР %1: связь восстановлена").arg(m));
                umrecAddMark(QStringLiteral("связь восстановлена (УТР %1)")
                                 .arg(m),
                             QStringLiteral("УТР %1").arg(m));
            } else if (was) {
                emit utrLost(m);
                emit eventMessage(QStringLiteral(
                    "УТР %1: данные не приходят дольше TTL (%2 мс) — "
                    "проверьте питание, ВОЛС или медиаконвертер")
                    .arg(m).arg(m_settings.ttlMs));
                umrecAddMark(QStringLiteral(
                                 "нет данных дольше TTL (УТР %1)").arg(m),
                             QStringLiteral("УТР %1").arg(m));
            }
            if (!m_playback.isOpen())
                emit utrChanged(m);
            statsDirty = true;
        }
    }

    // --- Отображаемое состояние -------------------------------------------
    if (m_playback.isOpen()) {
        // АРХИВ: TTL по виртуальным часам архива, события — в журнал архива.
        // TTL расширен относительно оперативного: в записи хранятся только
        // изменения, модуль «молчит» до ближайшего FULL-снимка.
        const quint64 vnow = m_playback.position();
        const int archTtl = ttlForMode();
        for (auto it = m_utrs.begin(); it != m_utrs.end(); ++it) {
            const int m = it.key();
            const bool alive = utr::utrAlive(it.value(), vnow, archTtl);
            const bool was = m_alive.value(m, false);
            if (alive != was) {
                m_alive[m] = alive;
                emit archiveEventMessage(alive
                    ? QStringLiteral("УТР %1: связь восстановлена (архив)")
                      .arg(m)
                    : QStringLiteral("УТР %1: данные не приходят дольше TTL "
                                     "(%2 мс) — по записям архива")
                      .arg(m).arg(m_settings.ttlMs));
                emit utrChanged(m);
            }
        }
    } else {
        // ОНЛАЙН: отображение зеркалит живые данные
        for (auto it = m_utrs.begin(); it != m_utrs.end(); ++it) {
            const int m = it.key();
            const bool alive = utr::utrAlive(it.value(), realNow,
                                            m_settings.ttlMs);
            const bool was = m_alive.value(m, false);
            if (alive != was) {
                m_alive[m] = alive;
                emit utrChanged(m);
                statsDirty = true;
            }
        }
    }

    // Периодический полный снимок в архив — только по ЖИВЫМ УТР:
    // молчащий модуль не попадает в снимок, и при воспроизведении
    // корректно гаснет по TTL (запись не прерывается при воспроизведении)
    if (m_writer.isActive()) {
        QMap<int, utr::UtrData> aliveNow;
        for (auto it = m_liveUtrs.begin(); it != m_liveUtrs.end(); ++it)
            if (utr::utrAlive(it.value(), realNow, m_settings.ttlMs))
                aliveNow.insert(it.key(), it.value());
        m_writer.recordFullIfDue(aliveNow);
    }
    // Подсчёт активных УТР — по живым данным
    int active = 0;
    for (auto it = m_liveUtrs.begin(); it != m_liveUtrs.end(); ++it)
        if (utr::utrAlive(it.value(), realNow, m_settings.ttlMs)) ++active;
    if (active != m_stats.activeUtrs) {
        m_stats.activeUtrs = active;
        statsDirty = true;
    }
    if (statsDirty)
        emit statsChanged();
}

void AppState::endPlaybackRestore()
{
    // Закрытие архива: отображение возвращается к живым данным,
    // накопленным за время воспроизведения (запись не прерывалась).
    m_utrs = m_liveUtrs;
    m_alive = m_liveAlive;
    m_pbUtrs.clear();
    m_pbTouched.clear();
    m_liveDirty.clear();
    m_liveFlush.stop();
    for (auto it = m_utrs.begin(); it != m_utrs.end(); ++it)
        emit utrChanged(it.key());
    // Слоты схемы, которых нет в живых данных (например, они были только
    // в архиве), сигнал не получили — перечитываем состояние целиком,
    // чтобы и они показали «НЕТ ДАННЫХ».
    emit displayReset();
    emit statsChanged();
}

void AppState::beginPlaybackReset()
{
    // Открыт файл архива: отображаемое состояние теперь принадлежит
    // ТОЛЬКО архиву. Сбрасываем живое зеркало (m_liveUtrs не трогаем —
    // живой приём и запись архива продолжаются) и кэш активности.
    // displayReset заставляет представления перечитать состояние: УТР
    // без данных в этом файле сразу показывают «НЕТ ДАННЫХ» (magenta).
    m_utrs.clear();
    m_alive.clear();
    m_pbUtrs.clear();
    m_pbTouched.clear();
    m_liveDirty.clear();
    m_liveFlush.stop();
    emit displayReset();
}

void AppState::rebaseAliveToDisplayed()
{
    // Вызывается PlaybackDriver::open() СРАЗУ после применения якорного
    // снимка нового файла. Кэш m_alive — edge-детектор для сообщений
    // журнала («связь восстановлена / данные не приходят»): после
    // beginPlaybackReset он пуст, и первый же тик посчитал бы ВСЕ модули
    // записи «восстановившимися» — по дюжине сообщений на каждое
    // открытие и переключение файла. Приводим кэш в точное соответствие
    // отображению: якорные модули «живы» (данные только что применены),
    // остальных в отображении нет (magenta «НЕТ ДАННЫХ»). Дальнейшие
    // переходы — потеря по TTL и возврат данных — журналируются
    // как обычно.
    m_alive.clear();
    if (!m_playback.isOpen())
        return;
    const quint64 vnow = m_playback.position();
    const int ttl = ttlForMode();
    for (auto it = m_utrs.begin(); it != m_utrs.end(); ++it)
        m_alive[it.key()] = utr::utrAlive(it.value(), vnow, ttl);
}

QString AppState::unimonArchiveFolder() const
{
    return m_archiveRoot.isEmpty() ? QString()
                                   : m_archiveRoot + QStringLiteral("/unimon");
}

bool AppState::startRecorder(QString *error)
{
    ArchiveRecorder::Options o;
    o.folder = unimonArchiveFolder();
    o.maxBytes = m_archiveMaxBytes;
    o.maxDays = m_archiveMaxDays;
    o.minFreeBytes = m_archiveMinFree;
    o.warnFreeBytes = m_archiveMinFree + (3LL << 30);
    if (!m_recorder.start(o, error))
        return false;
    m_recorder.setNote(QStringLiteral("АРМ-ШН: захват телеметрии УТР, "
                                      "перегон «%1»").arg(m_scheme.name));
    m_recorder.addMark(QStringLiteral("начало захвата"));
    emit eventMessage(QStringLiteral(
        "Начата запись архива (формат unimon): %1 — предел %2 ГБ%3")
        .arg(o.folder)
        .arg(double(o.maxBytes) / double(1LL << 30), 0, 'f', 1)
        .arg(o.maxDays > 0
             ? QStringLiteral(", хранение %1 сут.").arg(o.maxDays)
             : QString()));
    return true;
}

void AppState::setRecording(bool on)
{
    if (on == m_recording)
        return;
    if (on) {
        if (m_archiveRoot.isEmpty()) {
            emit eventMessage(QStringLiteral(
                "Запись не включена: не задан каталог архива"));
            return;
        }
        m_recording = true;
        QString err;
        if (!startRecorder(&err)) {
            // Включена, но не идёт: видно в строке состояния, повтор
            onRecorderFailed(QStringLiteral("не удалось начать запись в %1: %2")
                                 .arg(unimonArchiveFolder(), err));
        }
        // Прежний архив .utrar — только по настройке (archive.legacy_utrar)
        if (m_legacyUtrar) {
            if (m_writer.start(m_archiveRoot, m_scheme.name)) {
                m_writer.recordNetEvent(2, 0);
                emit eventMessage(QStringLiteral(
                    "Запись прежнего архива .utrar: %1")
                    .arg(m_writer.currentFilePath()));
            } else {
                emit eventMessage(QStringLiteral(
                    "Не удалось создать архив .utrar в %1").arg(m_archiveRoot));
            }
        }
    } else {
        const QString part = m_recorder.currentPart();
        m_recording = false;
        m_recordRetry.stop();
        m_recordFault.clear();
        m_recorder.stop();
        if (m_writer.isActive())
            m_writer.stop();
        emit eventMessage(QStringLiteral("Запись архива остановлена: %1")
                          .arg(part));
    }
}

void AppState::onRecorderFailed(const QString &error)
{
    if (!m_recording)
        return;
    m_recordFault = error;
    emit eventMessage(QStringLiteral(
        "ЗАПИСЬ АРХИВА НЕ ИДЁТ: %1 — повтор каждые %2 с")
        .arg(error).arg(kRecordRetryMs / 1000));
    if (!m_recordRetry.isActive())
        m_recordRetry.start();
}

void AppState::retryRecording()
{
    if (!m_recording || m_recorder.isActive()) {
        m_recordRetry.stop();
        if (m_recorder.isActive())
            m_recordFault.clear();
        return;
    }
    QString err;
    if (startRecorder(&err)) {
        m_recordRetry.stop();
        m_recordFault.clear();
        emit eventMessage(QStringLiteral("Запись архива возобновлена"));
    } else if (!err.isEmpty()) {
        m_recordFault = err;
    }
}

void AppState::recordRawDatagram(const QByteArray &payload, quint32 srcIp,
                                 quint16 srcPort, quint16 dstPort)
{
    // Сырой поток в архив unimon (дубли HSR уже отсеяны UdpTelemetry)
    if (!m_recording || payload.isEmpty())
        return;
    m_recorder.writeDatagram(payload, srcIp, srcPort, dstPort);
}

void AppState::noteSchemaMessage(int source, const QByteArray &msg)
{
    // Схемы в начало каждой части архива вписывает um::ArchiveWriter сам
    // (запоминает их из проходящего потока); здесь — только учёт
    m_lastSchemaMsg[source] = msg;
}

void AppState::umrecAddMark(const QString &text, const QString &signal)
{
    // Метка события приёма (перезапуск УТР, связь) в текущей части
    // архива: unimon показывает её на шкале и в панели меток
    m_recorder.addMark(text, signal);
}

void AppState::umrecSetNote(const QString &note)
{
    if (!note.isEmpty())
        m_recorder.setNote(note);
}

void AppState::applyPlaybackMirror(quint64 wallMs, bool quiet)
{
    // Воспроизведение .umrec: пакеты файла разобраны в зеркало
    // воспроизведения (applyPlaybackBatch); здесь оно переносится в
    // ОТОБРАЖЕНИЕ с архивным временем — тот же контракт, что у
    // applyArchived (TTL по файловым часам, перерисовка через utrChanged).
    // Время получают только модули с датаграммами после прошлого переноса:
    // модуль, замолчавший в записи, гаснет по TTL архива.
    // Раунд 49 (П1): quiet=true при перемотке — состояние применяется
    // полностью, перерисовка — ОДНИМ сигналом после прогона.
    for (int m : qAsConst(m_pbTouched))
        m_pbUtrs[m].lastUpdateMs = wallMs;
    m_pbTouched.clear();
    for (auto it = m_pbUtrs.begin(); it != m_pbUtrs.end(); ++it) {
        m_utrs[it.key()] = it.value();
        if (!quiet)
            emit utrChanged(it.key());
    }
}

void AppState::resetPlaybackMirror()
{
    m_pbUtrs.clear();
    m_pbTouched.clear();
}

void AppState::pruneDisplayToPlayback()
{
    QList<int> gone;
    for (auto it = m_utrs.begin(); it != m_utrs.end(); ++it)
        if (!m_pbUtrs.contains(it.key()))
            gone << it.key();
    for (int m : gone) {
        m_utrs.remove(m);
        m_alive.remove(m);
        emit utrChanged(m);
    }
}

void AppState::recordNetEvent(quint8 event, quint16 param)
{
    if (m_writer.isActive())
        m_writer.recordNetEvent(event, param);
}

void AppState::setNetStats(quint64 datagrams, quint64 badLines,
                            double dgPerSec, double linesPerSec)
{
    m_stats.datagrams = datagrams;
    m_stats.badLines = badLines;
    m_stats.dgPerSec = dgPerSec;
    m_stats.linesPerSec = linesPerSec;
    emit statsChanged();
}

