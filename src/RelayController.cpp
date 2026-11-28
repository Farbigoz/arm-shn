// Контроль ошибок телеметрии и USB-реле MP709 — реализация
// (см. RelayController.h).

#include "RelayController.h"

#include <QDateTime>
#include <QTimer>

#include "AppState.h"
#include "FiberDiag.h"
#include "SchemeConfig.h"
#include "TelemetryTypes.h"

// Публичный заголовок mp709 не тянет libusb в потребителя
#include <mp709/mp709.hpp>

// pimpl над mp709::Relay: открытое устройство. В мок-режиме не создаётся
// (конструктор бросил бы mp709::Error «реле не найдено»)
class RelayController::Mp709RelayHolder {
public:
    explicit Mp709RelayHolder(std::uint32_t id) : relay(id) {}
    mp709::Relay relay;
};

RelayController::RelayController(AppState *state, QObject *parent)
    : QObject(parent)
    , m_state(state)
    , m_startMs(qint64(state->liveNowMs()))
{
    m_checkTimer = new QTimer(this);
    m_checkTimer->setInterval(m_cfg.checkMs);
    connect(m_checkTimer, &QTimer::timeout,
            this, &RelayController::onCheckTick);
    m_checkTimer->start();   // контроль ошибок — всегда (журнал)

    m_blinkTimer = new QTimer(this);
    connect(m_blinkTimer, &QTimer::timeout,
            this, &RelayController::onBlinkTick);
}

RelayController::~RelayController()
{
    // Выход из программы: реле выключаем (тревога мигала — не оставляем
    // «залипшим» во включённом положении)
    if (m_relay) {
        try {
            m_relay->relay.setOn(false);
        } catch (const mp709::Error &) {
            // устройство уже недоступно — ничего не сделать
        }
    }
}

void RelayController::applyConfig(const Config &cfg)
{
    const bool wasEnabled = m_cfg.enabled;
    // Прежнее устройство выключаем и закрываем: могли смениться id/mock
    if (m_relay) {
        try { m_relay->relay.setOn(false); } catch (const mp709::Error &) {}
    }
    closeRelay();
    m_cfg = cfg;
    m_checkTimer->setInterval(qMax(200, m_cfg.checkMs));
    m_blinkTimer->stop();
    m_lastOpenAttemptMs = 0;      // открыть сразу на ближайшем такте
    m_openFailLogged = false;
    if (m_cfg.enabled) {
        emit diagMessage(QStringLiteral(
            "Реле MP709: управление включено (устройство %1%2, при ошибке "
            "%3)")
            .arg(m_cfg.deviceId == 0
                 ? QStringLiteral("первое найденное")
                 : QStringLiteral("id %1").arg(m_cfg.deviceId))
            .arg(m_cfg.mock ? QStringLiteral(", мок") : QString())
            .arg(m_cfg.blinkMs > 0
                 ? QStringLiteral("мигает, полупериод %1 мс")
                       .arg(m_cfg.blinkMs)
                 : QStringLiteral("включено постоянно")));
    } else if (wasEnabled) {
        emit diagMessage(QStringLiteral(
            "Реле MP709: управление выключено конфигурацией"));
    }
    setTarget(m_alarm);           // восстановить уровень/мигание
    onCheckTick();                // сразу пересчитать по текущим данным
}

void RelayController::setTarget(bool hasErrors)
{
    const bool changed = (hasErrors != m_alarm);
    m_alarm = hasErrors;
    if (m_alarm && m_cfg.enabled && m_cfg.blinkMs > 0) {
        if (changed || !m_blinkTimer->isActive()) {
            m_out = activeLevel();               // первый щелчок — сразу
            m_blinkTimer->start(m_cfg.blinkMs);
        }
    } else {
        m_blinkTimer->stop();
        m_out = m_alarm ? activeLevel() : restLevel();
    }
    applyOutput();
}

void RelayController::onBlinkTick()
{
    if (!m_alarm || !m_cfg.enabled) {
        m_blinkTimer->stop();
        return;
    }
    m_out = !m_out;
    applyOutput();
}

QStringList RelayController::collectErrors()
{
    QStringList reasons;
    m_missing.clear();
    m_fiber = fiber::Result();
    const SchemeConfig &scheme = m_state->scheme();
    m_noScheme = !scheme.valid || scheme.objects.isEmpty();
    if (m_noScheme) {
        // Без схемы перегона контролировать нечего — это само ошибка
        reasons << QStringLiteral("схема перегона не загружена — контроль "
                                  "УТР и ВОЛС невозможен");
        return reasons;
    }
    // 1. Обрыв кольца ВОЛС (участки между УТР и подключение АРМ)
    m_fiber = m_state->liveFiberHealth();
    reasons << m_fiber.brokenReasons();
    // 2. УТР из схемы не даёт данных дольше TTL (часы — монотонные)
    const quint64 now = m_state->liveNowMs();
    const int ttl = m_state->settings().ttlMs;
    // Сразу после запуска данные ещё не успели прийти — не тревога
    const bool warmup = inWarmup();
    for (const SchemeObject &o : scheme.objects) {
        if (warmup)
            break;
        for (const UtrDesc &u : o.utrs) {
            const auto it = m_state->liveUtrs().constFind(u.module);
            if (it == m_state->liveUtrs().constEnd()
                || !utr::utrAlive(it.value(), now, ttl)) {
                m_missing << u.module;
                reasons << QStringLiteral("УТР %1 (%2, %3): нет данных")
                               .arg(u.module).arg(o.name, u.label);
            }
        }
    }
    return reasons;
}

bool RelayController::inWarmup() const
{
    return qint64(m_state->liveNowMs()) - m_startMs
           < qint64(m_state->settings().ttlMs);
}

void RelayController::onCheckTick()
{
    const QStringList reasons = collectErrors();
    const bool hasErrors = !reasons.isEmpty();

    // Журнал: только при смене набора ошибок
    if (reasons != m_reasons) {
        if (hasErrors)
            emit diagMessage(QStringLiteral("Ошибки телеметрии: %1")
                             .arg(reasons.join(QStringLiteral("; "))));
        else if (!m_reasons.isEmpty())
            emit diagMessage(QStringLiteral("Ошибок телеметрии нет"));
    }
    const bool wasAlarm = m_alarm;
    m_reasons = reasons;

    if (m_cfg.enabled)
        openRelay();
    setTarget(hasErrors);

    if (m_cfg.enabled && hasErrors != wasAlarm)
        emit stateChanged(hasErrors,
                          hasErrors
                              ? (m_cfg.blinkMs > 0
                                     ? QStringLiteral("ошибки телеметрии — реле мигает")
                                     : QStringLiteral("ошибки телеметрии — реле включено"))
                              : QStringLiteral("ошибок нет — реле выключено"));
}

void RelayController::openRelay()
{
    if (m_relay || m_mockDevice)
        return;
    const qint64 now = qint64(m_state->liveNowMs());
    if (m_lastOpenAttemptMs != 0 && now - m_lastOpenAttemptMs < m_cfg.retryOpenMs)
        return;   // перечисление USB — не чаще retryOpenMs
    m_lastOpenAttemptMs = now;
    m_pushedValid = false;    // состояние нового устройства неизвестно
    if (m_cfg.mock) {
        m_mockDevice = true;
        return;
    }
    try {
        m_relay = std::make_unique<Mp709RelayHolder>(m_cfg.deviceId);
        const mp709::Info info = m_relay->relay.getInfo();
        m_openFailLogged = false;
        emit diagMessage(QStringLiteral(
            "Реле MP709 подключено: family %1, прошивка %2, id %3")
            .arg(info.family).arg(info.firmwareVersion).arg(info.id));
    } catch (const mp709::Error &e) {
        m_relay.reset();
        if (!m_openFailLogged) {   // один раз за серию неудач
            m_openFailLogged = true;
            emit diagMessage(QStringLiteral(
                "Реле MP709 недоступно (%1) — повтор каждые %2 мс; "
                "проверьте подключение USB и правило udev "
                "(third_party/mp709/99-mp709.rules)")
                .arg(QString::fromUtf8(e.what())).arg(m_cfg.retryOpenMs));
        }
    }
}

void RelayController::closeRelay()
{
    m_relay.reset();
    m_mockDevice = false;
    m_pushedValid = false;
}

void RelayController::applyOutput()
{
    if (!m_cfg.enabled)
        return;
    if (m_mockDevice) {
        m_pushed = m_out;
        m_pushedValid = true;
        return;
    }
    if (!m_relay)
        return;   // устройства нет — запишем после открытия
    if (m_pushedValid && m_pushed == m_out)
        return;   // уже в нужном уровне
    try {
        m_relay->relay.setOn(m_out);
        m_pushed = m_out;
        m_pushedValid = true;
    } catch (const mp709::Error &e) {
        emit diagMessage(QStringLiteral(
            "Реле MP709: ошибка записи (%1) — устройство будет "
            "переоткрыто").arg(QString::fromUtf8(e.what())));
        closeRelay();
        m_lastOpenAttemptMs = 0;   // переоткрыть на ближайшем такте
    }
}
