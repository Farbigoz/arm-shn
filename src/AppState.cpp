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
    m_tick.setInterval(250);
    connect(&m_tick, &QTimer::timeout, this, &AppState::onTick);
    m_tick.start();

    // Коалесценция обновлений живых данных (см. flushLiveDirty)
    m_liveFlush.setInterval(80);
    connect(&m_liveFlush, &QTimer::timeout, this, &AppState::flushLiveDirty);
    // Монотонные часы для меток времени .umrec (pcUs)
    m_monoUs.start();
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
    return QDateTime::currentMSecsSinceEpoch();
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
    const quint64 now = QDateTime::currentMSecsSinceEpoch();
    return m_liveFiberConfirm.apply(
        fiber::evaluate(ring, m_liveUtrs, now, m_settings.ttlMs,
                        m_settings.laneTtlMs,
                        fiber::armLinkIndex(ring, m_scheme.armLinkA,
                                            m_scheme.armLinkB)),
        now, kFiberConfirmMs);
}

void AppState::applyLiveBatch(const TelemetryBatch &batch)
{
    // Живые данные накапливаются и записываются в архив ВСЕГДА —
    // в том числе во время воспроизведения архива (запись непрерывна,
    // пока приложение запущено). Отображение (m_utrs) во время
    // воспроизведения управляется архивом.
    const quint64 now = QDateTime::currentMSecsSinceEpoch();
    QSet<int> touched;
    const auto schemeHasModule = [this](int m) {
        for (const SchemeObject &o : m_scheme.objects)
            for (const UtrDesc &u : o.utrs)
                if (u.module == m) return true;
        return false;
    };
    // udiag v2 (v1.0.3+): записи данных по схеме. SEQ сообщения общий для
    // схемы и данных (по разрыву видна потеря); на записи LOGIC — каждый
    // пакет, на каналы — пакеты с изменениями, поэтому считаем по пакетам.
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
        // Раунд 44 (П2): часы жизни порта ВОЛС — lane HSR-тега кадра.
        // Раунд 46 (инверсия laneid): hsr.laneid 0 — кадр пришёл в
        // порт ВОЛС 2 (LANE_B), laneid 1 — в порт ВОЛС 1 (LANE_A):
        // индекс массива = 1 - laneid.
        // Раунд 49 (П2): кадр с валидным lane — диагностика портов
        // ВОЛС известна (raw-сокет, тег туннеля УТР); без lane
        // (UDP-приём, .umrec-файлы) порты считаются живыми при живом
        // УТР, а не мёртвыми
        // lane HSR-тега = порт УТР-ОТПРАВИТЕЛЯ, из которого ушла эта
        // копия кадра (0 — A, 1 — B). Хранится как есть: обрыв кольца
        // определяется по тому, какие копии доходят (FiberDiag.h)
        if (l.hsrLane == 0 || l.hsrLane == 1)
            d.laneAliveMs[l.hsrLane] = now;
        // Контроль потерь: SEQ сообщений растёт на каждый пакет; внутри
        // одной пачки записей SEQ общий — считаем потери по смене пакета.
        const qint32 delta = qint32(quint16(l.msgSeq) - quint16(d.udiagLastSeq));
        if (l.msgSeq > 0 && delta > 1 && delta < 1000)
            d.seqLost += (delta - 1);
        if (l.msgSeq > 0)
            d.udiagLastSeq = l.msgSeq;
        // Контроль перезапуска устройства: наработка (заголовок udiag
        // time_us) скакнула НАЗАД на заметную величину — УТР перезапустился
        // (счётчик с нуля). unimon фиксирует так же. Скачок должен быть
        // больше секунды (дрожь порядка десятков мс между записями —
        // норма) и на живом потоке (не в архиве).
        if (d.devTimeMs != 0 && !m_playback.isOpen()) {
            const qint32 back = qint32(d.devTimeMs - l.devTimeMs);
            if (back > 1000) {
                emit eventMessage(QStringLiteral(
                    "УТР %1: перезапуск устройства (наработка %2 → %3, "
                    "«назад» на %4 с)")
                    .arg(l.module)
                    .arg(utr::uptimeString(d.devTimeMs),
                         utr::uptimeString(l.devTimeMs))
                    .arg(double(back) / 1000.0, 0, 'f', 1));
                // Метка host в захвате .umrec (library.md: host-программа
                // может отметить место; у unimon это deviceRestarted)
                umrecAddMark(QStringLiteral("перезапуск УТР %1")
                                 .arg(l.module),
                             QStringLiteral("УТР %1").arg(l.module));
            }
        }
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
        touched.insert(l.module);
    }
    const bool playing = m_playback.isOpen();
    for (int m : touched) {
        // Непрерывная запись живых данных в архив.
        // Раунд 54 (П5): ИСКЛЮЧЕНИЕ — прогон датаграмм .umrec
        // (open/seek): файл уже содержит эти данные, дублирование
        // в .utar (сотни тысяч синхронных дисковых записей в
        // GUI-потоке) замораживало окно на клике ползунка архива
        if (m_writer.isActive() && !m_umrecRunSuppressWrite)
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
    const quint64 realNow = QDateTime::currentMSecsSinceEpoch();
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

void AppState::setRecording(bool on)
{
    if (on == m_writer.isActive())
        return;
    if (on) {
        if (m_archiveRoot.isEmpty()) {
            emit eventMessage(QStringLiteral(
                "Запись не включена: не задан каталог архива"));
            return;
        }
        if (!m_writer.start(m_archiveRoot, m_scheme.name)) {
            emit eventMessage(QStringLiteral(
                "Не удалось создать архив в %1").arg(m_archiveRoot));
            return;
        }
        m_writer.recordNetEvent(2, 0);
        // Захват .umrec (unimon): стартует вместе с основным архивом
        m_monoUs.start();
        if (m_umrec.ensureOpen(m_archiveRoot + QStringLiteral("/umrec"),
                                m_monoUs.nsecsElapsed() / 1000)) {
            emit eventMessage(QStringLiteral(
                "Захват .umrec (unimon): %1")
                .arg(m_umrec.path()));
            // Метки/note файла часа (см. UmrecMarks.h): привязка
            // к файлу, описание (схема перегона — как setArchiveNote
            // в library.md) и метка начала захвата
            umrecSyncMarksToFile();
            umrecSetNote(QStringLiteral("АРМ-ШН: захват телеметрии УТР, "
                                        "перегон «%1»")
                             .arg(m_scheme.name));
            umrecAddMark(QStringLiteral("начало захвата"));
        }
        emit eventMessage(QStringLiteral("Начата запись архива: %1")
                         .arg(m_writer.currentFilePath()));
    } else {
        const QString f = m_writer.currentFilePath();
        m_writer.stop();
        const QString uf = m_umrec.path();
        m_umrec.stop();
        umrecCloseMarks();
        emit eventMessage(QStringLiteral("Запись архива остановлена: %1").arg(f));
        if (!uf.isEmpty())
            emit eventMessage(QStringLiteral(
                "Захват .umrec остановлен: %1").arg(uf));
    }
}

void AppState::recordRawDatagram(const QByteArray &payload, quint32 srcIp,
                                 quint16 srcPort, quint16 dstPort)
{
    // Захват .umrec пишется одновременно с основным архивом (.utar):
    // тот же переключатель записи, тот же каталог (подкаталог umrec/,
    // часовая ротация). Сырой поток — «как в unimon»: файлы взаимно
    // совместимы.
    if (!m_writer.isActive() || payload.isEmpty())
        return;
    if (m_monoUs.isValid() == false)
        m_monoUs.start();
    if (!m_umrec.ensureOpen(m_archiveRoot + QStringLiteral("/umrec"),
                            m_monoUs.nsecsElapsed() / 1000)) {
        // Ошибка создания файла часа — один раз сообщить, не спамить
        static qint64 s_lastErrMs = 0;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - s_lastErrMs > 60000) {
            s_lastErrMs = now;
            emit eventMessage(QStringLiteral(
                "Захват .umrec: не удалось открыть файл записи"));
        }
        return;
    }
    // Часовая ротация: метки ведутся для ТЕКУЩЕГО файла часа (как
    // ArchiveWriter unimon: «Рядом с файлом ведётся файл меток»)
    umrecSyncMarksToFile();
    m_umrec.writeDatagram(payload, srcIp, srcPort, dstPort,
                          m_monoUs.nsecsElapsed() / 1000);
}

void AppState::noteSchemaMessage(int source, const QByteArray &msg)
{
    // Последняя собранная схема источника: вписывается в начало
    // каждого нового файла часа .umrec (writeKnownSchema), чтобы файл
    // разбирался с первой записи без рассылки схемы внутри файла
    m_lastSchemaMsg[source] = msg;
    m_umrec.setKnownSchemas(m_lastSchemaMsg);
}

// Привязать хранилище меток к ТЕКУЩЕМУ файлу часа .umrec (вызывается
// после ensureOpen — в том числе при часовой ротации). Файл меток —
// рядом с файлом часа: <файл>.umrec.marks.json (как MarkStore::markFileFor
// unimon). Уже существующий файл меток (перезапуск АРМ внутри часа)
// дозагружается: нумерация меток продолжается, чужие метки не трогаем.
void AppState::umrecSyncMarksToFile()
{
    const QString path = m_umrec.path();
    if (path.isEmpty()) {
        umrecCloseMarks();
        return;
    }
    if (m_umrecMarks && m_umrecMarks->path == path)
        return;                     // файл часа не сменился

    // Новый файл часа: прежние метки уже сохранены (save при каждом add),
    // открываем контекст нового
    umrecCloseMarks();
    m_umrecMarks.reset(new UmrecMarksCtx);
    m_umrecMarks->path = path;
    m_umrecMarks->store.load(UmrecMarkStore::markFileFor(path));
}

// Закрыть контекст меток (остановка записи, смена корня архива):
// хранилище уже сохранено на диск каждым add/setNote.
void AppState::umrecCloseMarks()
{
    m_umrecMarks.reset();
}

// Момент на оси файла захвата (мкс от начала записи файла): как в
// unimon, время метки — от НАЧАЛА файла (см. marks.h «Время метки — на
// оси захвата, микросекунды от начала захвата»). Время события — по
// часам ПК: события приёма (перезапуск, связь) в wall-времени, ось
// файла — startWallMs + (pcUs - startMonoUs).
qint64 AppState::umrecMarkAxisUs()
{
    if (!m_umrec.isActive())
        return -1;
    if (!m_monoUs.isValid())
        m_monoUs.start();
    return m_monoUs.nsecsElapsed() / 1000 - m_umrec.startMonoUs();
}

void AppState::umrecAddMark(const QString &text, const QString &signal)
{
    if (!m_umrecMarks)
        return;                     // захват не пишется — метке некуда
    UmrecMark mark;
    mark.interval = false;
    mark.startUs = qMax<qint64>(0, umrecMarkAxisUs());
    mark.signal = signal;
    mark.text = text;
    mark.author = UmrecMarkAuthor::Host;   // метка host-программы
    mark.visible = true;
    m_umrecMarks->store.add(mark);
    // Как ArchiveWriter unimon: метки пишутся в файл меток «сразу при
    // добавлении» — сброс на диск, не в памяти до конца часа
    QString err;
    if (!m_umrecMarks->store.save(
            UmrecMarkStore::markFileFor(m_umrecMarks->path), &err)) {
        static qint64 s_lastErrMs = 0;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - s_lastErrMs > 60000) {
            s_lastErrMs = now;
            emit eventMessage(QStringLiteral(
                "Метки захвата .umrec: не удалось записать файл меток"));
        }
    }
}

void AppState::umrecSetNote(const QString &note)
{
    if (!m_umrecMarks || note.isEmpty())
        return;
    // Описание файла пишется один раз при открытии (как setArchiveNote
    // library.md — «описание файла: стенд, версия прошивки»)
    if (m_umrecMarks->noteWritten)
        return;
    m_umrecMarks->store.setNote(note);
    m_umrecMarks->noteWritten = true;
    m_umrecMarks->store.save(
        UmrecMarkStore::markFileFor(m_umrecMarks->path));
}

void AppState::applyLiveAsArchived(quint64 wallMs, bool quiet)
{
    // Воспроизведение .umrec: пакеты файла прогнали через разбор как
    // живой приём (applyLiveBatch копит m_liveUtrs); здесь собранное
    // состояние переносится в ОТОБРАЖЕНИЕ с архивным временем файла —
    // тот же контракт, что у applyArchived (TTL по файловым часам,
    // перерисовка через utrChanged).
    // Раунд 49 (П1): quiet=true при перемотке (seek) — тысячи записей
    // прогона × utrChanged × 4 подписчика (схема, графики, панели)
    // замораживали окно на клике ползунка. Состояние применяется
    // полностью, перерисовка — ОДНИМ сигналом после прогона
    // (см. PlaybackDriver::seekTo).
    if (quiet) {
        m_playbackQuiet = true;      // подавить utrChanged в applyArchived
        for (auto it = m_liveUtrs.begin(); it != m_liveUtrs.end(); ++it) {
            utr::UtrData &dst = m_utrs[it.key()];
            dst = it.value();
            dst.lastUpdateMs = wallMs;
        }
        m_playbackQuiet = false;
        return;
    }
    for (auto it = m_liveUtrs.begin(); it != m_liveUtrs.end(); ++it) {
        utr::UtrData &dst = m_utrs[it.key()];
        dst = it.value();
        dst.lastUpdateMs = wallMs;
        emit utrChanged(it.key());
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

