#pragma once

// Контроль ошибок телеметрии и USB-реле MP709 сигнализации
// (third_party/mp709, VID 16c0:05DF).
//
// Ошибки (по ЖИВОМУ приёму — воспроизведение архива контроль не
// останавливает и в живое состояние не попадает; часы — монотонные):
//   * схема перегона не загружена (контроль невозможен);
//   * обрыв кольца ВОЛС — участок между УТР или линия подключения АРМ
//     (FiberDiag.h);
//   * УТР из схемы не даёт данных дольше TTL.
//
// Контроль идёт ВСЕГДА: смена набора ошибок пишется в журнал событий,
// даже если реле выключено конфигурацией. Реле (relay.enable):
//   * ошибки есть — реле МИГАЕТ: чередует рабочий уровень и покой с
//     полупериодом blinkMs (blinkMs = 0 — держит рабочий уровень);
//   * ошибок нет — реле в покое;
//   * рабочий уровень: ВКЛ (invert=false) или ВЫКЛ (invert=true);
//   * при выходе из программы и выключении контроля реле выключается.
//
// Устройство открывается лениво и повторно (реле можно подключить после
// старта; перечисление USB — не чаще retryOpenMs). Любая ошибка USB не
// фатальна: журнал, переоткрытие. В USB пишем только при смене уровня.
// Мок-режим (mock) — без железа, уровень моделируется в памяти.
//
// Всё в GUI-потоке (QTimer). Вызовы libusb блокирующие (таймаут внутри
// mp709), но короткие: запись одного HID feature report.

#include <QObject>
#include <QVector>

#include "FiberDiag.h"
#include <QString>
#include <QStringList>

#include <memory>

class AppState;
class QTimer;

class RelayController : public QObject {
    Q_OBJECT
public:
    // Параметры из секции "relay" конфигурационного файла
    struct Config {
        bool     enabled      = false;  // relay.enable
        quint32  deviceId     = 0;      // hardware id реле (0 — первое найденное)
        bool     invert       = false;  // false: рабочий уровень = ВКЛ
        int      checkMs      = 2000;   // такт контроля ошибок, мс
        int      retryOpenMs  = 10000;  // повтор открытия устройства, мс
        bool     mock         = false;  // без железа (тесты/демо)
        int      blinkMs      = 500;    // полупериод мигания при ошибке (0 — постоянно)
    };

    explicit RelayController(AppState *state, QObject *parent = nullptr);
    ~RelayController() override;

    // Применить конфигурацию (при каждой загрузке конфига)
    void applyConfig(const Config &cfg);

    // Задать наличие ошибок (рабочий вызов — из такта контроля;
    // публично для тестов)
    void setTarget(bool hasErrors);

    // Состояние (для журнала/тестов)
    bool alarm() const { return m_alarm; }               // ошибки есть
    // рабочий уровень реле при тревоге с учётом invert (для тестов:
    // true — «ошибки и реле не инвертировано» или «ошибок нет и
    // инвертировано»)
    bool targetOn() const { return m_cfg.invert ? !m_alarm : m_alarm; }
    bool outputOn() const { return m_out; }              // уровень сейчас (с миганием)
    bool relayOpen() const { return m_relay != nullptr || m_mockDevice; }
    bool mockMode() const { return m_cfg.mock; }
    Config config() const { return m_cfg; }
    QStringList errors() const { return m_reasons; }
    // Первые TTL мс после запуска: «нет данных» ещё не ошибка
    bool inWarmup() const;
    // Реле включено конфигурацией, но устройство не открыто (нет USB,
    // нет прав) — сигнализация физически не работает
    bool deviceMissing() const { return m_cfg.enabled && !relayOpen(); }
    // Разбор последнего такта контроля (строка состояния показывает то
    // же, что включает реле): схемы нет / УТР без данных / участки ВОЛС
    bool noScheme() const { return m_noScheme; }
    QVector<int> missingUtrs() const { return m_missing; }
    fiber::Result lastFiber() const { return m_fiber; }

signals:
    // Начало/конец тревоги (не каждый щелчок мигания)
    void stateChanged(bool alarm, const QString &reason);
    // Диагностика (журнал событий)
    void diagMessage(const QString &msg);

private slots:
    void onCheckTick();
    void onBlinkTick();

private:
    QStringList collectErrors();
    void openRelay();          // попытка открыть (не чаще retryOpenMs)
    void closeRelay();
    void applyOutput();        // записать m_out в устройство (если изменился)
    bool restLevel() const { return false ^ m_cfg.invert; }
    bool activeLevel() const { return !restLevel(); }

    AppState *m_state = nullptr;
    Config    m_cfg;
    class Mp709RelayHolder;                     // pimpl над mp709::Relay
    std::unique_ptr<Mp709RelayHolder> m_relay;  // открытое устройство
    bool     m_mockDevice = false;
    bool     m_alarm = false;        // ошибки есть
    bool     m_out = false;          // требуемый уровень реле сейчас
    bool     m_pushedValid = false;  // m_pushed соответствует устройству
    bool     m_pushed = false;       // что записано в устройство
    bool     m_openFailLogged = false;
    qint64   m_lastOpenAttemptMs = 0;
    qint64   m_startMs = 0;          // старт контроля: первые TTL мс
                                     // «нет данных» не считается ошибкой
    QStringList m_reasons;           // текущие ошибки (для журнала)
    bool m_noScheme = false;
    QVector<int> m_missing;
    fiber::Result m_fiber;
    QTimer  *m_checkTimer = nullptr;
    QTimer  *m_blinkTimer = nullptr;
};
