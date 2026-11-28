// v1.0.6: управление USB-реле MP709 — реализация (см. RelayController.h).
//
// Интеграция с mp709 (third_party/mp709 — vendored-копия проекта
// mp709.zip, библиотека mp709::mp709 поверх libusb-1.0):
//   * устройство открывается ЛЕНИВО на первом такте контроля (и после
//     ошибок — не чаще retryOpenMs): перечисление USB дорогое, а реле
//     может быть не подключено вовсе (контроллер молча ждёт);
//   * запись в устройство — только при ИЗМЕНЕНИИ целевого уровня
//     (антидребезг; флап порта ВОЛС не спамит HID-отчётами);
//   * «нет ошибок» тоже целевой уровень: реле явно выключается.

#include "RelayController.h"

#include <QDateTime>
#include <QTimer>

#include "AppState.h"
#include "SchemeConfig.h"
#include "TelemetryTypes.h"

// mp709: vendored в third_party/mp709 (mp709.zip задачи). Публичный
// заголовок не тянет libusb в потребителя — только mp709.hpp.
#include <mp709/mp709.hpp>

// pimpl над mp709::Relay: держит открытое устройство. В МОК-режиме
// (mock=true, тесты/демо без железа) mp709::Relay НЕ создаётся —
// конструктор бросил бы mp709::Error («реле не найдено»); состояние
// моделируется в памяти RelayController (pushState)
class RelayController::Mp709RelayHolder {
public:
    explicit Mp709RelayHolder(std::uint32_t id)
        : relay(id) {}
    mp709::Relay relay;
};

// Мок-«устройство»: объект-заглушка, relay не создаётся
struct RelayControllerMockDevice {};

RelayController::RelayController(AppState *state, QObject *parent)
    : QObject(parent)
    , m_state(state)
{
    m_timer = new QTimer(this);
    m_timer->setInterval(m_cfg.checkMs);
    connect(m_timer, &QTimer::timeout,
            this, &RelayController::onCheckTick);
}

RelayController::~RelayController() = default;

void RelayController::applyConfig(const Config &cfg)
{
    const bool wasActive = m_timer->isActive();
    m_timer->stop();
    m_cfg = cfg;
    // Настройки изменились — переоткрываем устройство (другой id и т.п.).
    // Целевой уровень и кэш записи (m_pushedOn) СОХРАНЯЕМ: повторное
    // применение конфига не дёргает реле (антидребезг; m_hasTarget
    // остаётся — первый тик просто пересчитает уровень по ошибкам)
    const bool keepPushed = m_pushedOn;
    closeRelay();
    m_pushedOn = keepPushed;
    if (m_cfg.enabled) {
        m_timer->setInterval(qMax(200, m_cfg.checkMs));
        m_timer->start();
        emit diagMessage(QStringLiteral(
            "Реле MP709: контроль включён (такт %1 мс, устройство %2)")
            .arg(m_cfg.checkMs)
            .arg(m_cfg.deviceId == 0
                 ? QStringLiteral("первое найденное")
                 : QStringLiteral("id %1").arg(m_cfg.deviceId)));
    } else {
        if (wasActive)
            emit diagMessage(QStringLiteral(
                "Реле MP709: контроль выключен конфигурацией"));
        // Реле могло остаться включённым — выключаем при остановке
        // контроля (безопасное состояние: ошибок «не видно»)
        if (m_relay) {
            setTarget(false);
            pushState();
        }
        closeRelay();
    }
}

void RelayController::setTarget(bool hasErrors)
{
    // Уровень реле: ошибки → ВКЛ (invert меняет полярность).
    // MP709 — реле с НЗ/НО контактами на плате: программно «включено»
    // = замкнуты контакты K1. Конфигурация invert позволяет подобрать
    // полярность под схему подключения внешней сигнализации.
    const bool on = m_cfg.invert ? !hasErrors : hasErrors;
    m_hasTarget = true;
    if (on == m_targetOn && m_relay)
        return;   // уровень не изменился — в USB не пишем (антидребезг)
    m_targetOn = on;
}

void RelayController::openRelay()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_relay)
        return;
    if (now - m_lastOpenAttemptMs < m_cfg.retryOpenMs)
        return;   // слишком часто: перечисление USB — дорогая операция
    m_lastOpenAttemptMs = now;
    if (m_cfg.mock) {
        // Мок: «устройство» есть всегда; USB не трогаем
        m_mockDevice = true;
        m_pushedOn = false;
        return;
    }
    m_mockDevice = false;
    try {
        m_relay = std::make_unique<Mp709RelayHolder>(m_cfg.deviceId);
        const mp709::Info info = m_relay->relay.getInfo();
        emit diagMessage(QStringLiteral(
            "Реле MP709 подключено: family %1, прошивка %2, id %3")
            .arg(info.family).arg(info.firmwareVersion).arg(info.id));
        // Реальное состояние устройства после открытия неизвестно
        // нашему кэшу — сбрасываем, первое pushState() запишет
        m_pushedOn = false;
    } catch (const mp709::Error &e) {
        m_relay.reset();
        // Не спамим в журнал каждой попыткой: сообщение о «не найдено»
        // печатаем один раз за серию (следующая — не раньше retryOpenMs)
        emit diagMessage(QStringLiteral(
            "Реле MP709 недоступно (%1) — повтор через %2 мс; "
            "проверьте подключение USB и правило udev "
            "(third_party/mp709/99-mp709.rules)")
            .arg(QString::fromUtf8(e.what())).arg(m_cfg.retryOpenMs));
    }
}

void RelayController::closeRelay()
{
    m_relay.reset();
    m_mockDevice = false;
}

void RelayController::pushState()
{
    if (!m_hasTarget)
        return;
    if (m_cfg.mock) {
        // Мок: «запись» всегда успешна, состояние отслеживаем сами
        if (m_pushedOn != m_targetOn) {
            m_pushedOn = m_targetOn;
            emit stateChanged(m_pushedOn,
                              QStringLiteral("мок: уровень реле"));
        }
        return;
    }
    if (!m_relay)
        return;   // устройства нет — запишем при открытии
    if (m_pushedOn == m_targetOn)
        return;   // уже в нужном уровне
    try {
        m_relay->relay.setOn(m_targetOn);
        m_pushedOn = m_targetOn;
        emit stateChanged(m_pushedOn,
                          m_targetOn
                              ? QStringLiteral("ошибки телеметрии")
                              : QStringLiteral("ошибок нет"));
    } catch (const mp709::Error &e) {
        // Устройство выдернули/сбой USB: закрываем, откроем заново
        emit diagMessage(QStringLiteral(
            "Реле MP709: ошибка записи (%1) — устройство будет "
            "переоткрыто").arg(QString::fromUtf8(e.what())));
        closeRelay();
    }
}

void RelayController::onCheckTick()
{
    if (!m_cfg.enabled)
        return;

    // --- Мониторинг ошибок: ВСЕГДА, включая воспроизведение архива ---
    // Живой приём (m_liveUtrs) не останавливается во время
    // воспроизведения (запись архива продолжается) — контроль идёт по
    // нему, а не по отображаемому состоянию: оператор, смотрящий
    // архив, не пропустит аварию на перегоне.
    //   ошибка 1: УТР из схемы не даёт данных дольше TTL («пропал»);
    //   ошибка 2: порт ВОЛС УТР мёртв (кадры этого lane были и
    //              прекратились) — обрыв ВОЛС.
    // УТР вне схемы не контролируем (неконфигурированные источники
    // могут появляться и исчезать легально).
    bool hasErrors = false;
    QStringList reasons;
    const SchemeConfig &scheme = m_state->scheme();
    if (scheme.valid) {
        const quint64 now = QDateTime::currentMSecsSinceEpoch();
        const int ttl = m_state->settings().ttlMs;
        for (const SchemeObject &o : scheme.objects) {
            for (const UtrDesc &u : o.utrs) {
                // Ошибка 1: нет данных от УТР дольше TTL
                const auto it = m_state->liveUtrs().constFind(u.module);
                if (it == m_state->liveUtrs().constEnd()
                    || !utr::utrAlive(it.value(), now, ttl)) {
                    hasErrors = true;
                    reasons << QStringLiteral("УТР %1 (%2): нет данных")
                                   .arg(u.module).arg(u.label);
                    continue;   // мёртвый УТР — порты уже не важно
                }
                // Ошибка 2: порт ВОЛС мёртв (данные по lane были и
                // прекратились). Семантика isLaneAlive: laneAliveMs=0 —
                // «данных о порте нет» (UDP-приём/.umrec) — не ошибка
                for (int lane = 0; lane < 2 && !hasErrors; ++lane) {
                    if (it.value().laneAliveMs[lane] != 0
                        && !utr::laneAlive(it.value(), lane, now, ttl)) {
                        hasErrors = true;
                        reasons << QStringLiteral(
                            "УТР %1 (%2): нет связи в порте ВОЛС %3")
                            .arg(u.module).arg(u.label).arg(lane + 1);
                    }
                }
                if (hasErrors)
                    break;
            }
            if (hasErrors)
                break;
        }
    }

    setTarget(hasErrors);
    openRelay();
    pushState();

    // Причины ошибок — диагностикой при смене уровня (stateChanged
    // несёт reason); здесь только факт. Полный список причин в журнал
    // даёт MainWindow по diagMessage от stateChanged.
    if (hasErrors && !m_lastReasonsShared) {
        m_lastReasonsShared = true;
        emit diagMessage(QStringLiteral(
            "Реле MP709: ошибки телеметрии — %1")
            .arg(reasons.join(QStringLiteral("; "))));
    } else if (!hasErrors && m_lastReasonsShared) {
        m_lastReasonsShared = false;
        emit diagMessage(QStringLiteral(
            "Реле MP709: ошибок телеметрии нет"));
    }
}
