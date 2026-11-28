#pragma once

// v1.0.6: управление USB-реле MP709 (third_party/mp709, VID 16c0:05DF).
// Реле включается, когда есть ошибки телеметрии (УТР пропал из сети,
// нет связи в порту ВОЛС), и выключается, когда ошибок нет.
//
// Слой над mp709::Relay (libusb, HID feature reports):
//   * открытие устройства с ПОВТОРАМИ (реле могут подключать после
//     старта АРМ; перечисление USB — дорогая операция, повтор не
//     чаще retryOpenMs);
//   * состояние реле кэшируется: в USB пишем ТОЛЬКО при изменении
//     целевого уровня (антидребезг: флап диагностики не долбит в
//     устройство);
//   * любая ошибка USB — НЕ фатальна: журнал, повторное открытие на
//     следующем такте контроля (реле выдернули/вставили);
//   * тестовый режим (mockEnabled): без железа — состояние
//     моделируется в памяти (автотесты, запуск без реле);
//   * контроль НЕ останавливается воспроизведением архива: ошибки
//     живого приёма мониторятся всегда.
//
// Потоковая модель: один QTimer (такт контроля), всё в GUI-потоке.
// Вызовы libusb блокирующие (таймаут 1 с внутри mp709), но такт
// редкий (по умолчанию раз в 2 с) и пишет только при изменении.

#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

class AppState;

class RelayController : public QObject {
    Q_OBJECT
public:
    // Параметры из секции "relay" конфигурационного файла
    struct Config {
        bool     enabled      = false;  // секция relay.enable
        quint32  deviceId     = 0;      // hardware id реле (0 — первое найденное)
        bool     invert       = false;  // false: ошибки → реле ВКЛ;
                                        // true:  ошибки → реле ВЫКЛ
        int      checkMs      = 2000;   // такт контроля ошибок, мс
        int      retryOpenMs  = 10000;  // повтор открытия устройства, мс
        bool     mock         = false;  // без железа (тесты/демо)
    };

    explicit RelayController(AppState *state, QObject *parent = nullptr);
    ~RelayController() override;

    // Применить конфигурацию (вызывается при загрузке конфига).
    // Идентично повторному вызову: контроллер перезапускается.
    void applyConfig(const Config &cfg);

    // Задать целевое состояние реле по наличию ошибок:
    // hasErrors=true → реле ВКЛ (при invert — ВЫКЛ). Запись в USB —
    // только если цель изменилась. Возвращает фактическую цель.
    // Публично для теста; рабочий вызов — из такта контроля.
    void setTarget(bool hasErrors);

    // Состояние (для журнала/тестов)
    bool targetOn() const { return m_targetOn; }        // целевое состояние
    // устройство открыто (реальное ИЛИ мок)
    bool relayOpen() const { return m_relay != nullptr || m_mockDevice; }
    bool mockMode() const { return m_cfg.mock; }
    Config config() const { return m_cfg; }

signals:
    // Изменение состояния реле (после успешной записи в USB или в моке)
    void stateChanged(bool on, const QString &reason);
    // Диагностика (ошибки открытия/записи — в журнал)
    void diagMessage(const QString &msg);

private slots:
    void onCheckTick();

private:
    void openRelay();        // попытка открыть (с учётом retryOpenMs)
    void closeRelay();
    void pushState();        // записать целевое состояние в устройство

    AppState *m_state = nullptr;
    Config    m_cfg;
    class Mp709RelayHolder;                     // pimpl над mp709::Relay
    std::unique_ptr<Mp709RelayHolder> m_relay;  // открытое устройство
    bool     m_mockDevice = false;              // мок-«устройство» (без USB)
    bool     m_targetOn   = false;   // текущая целевая уровень реле
    bool     m_hasTarget  = false;   // setTarget уже вызывался
    bool     m_pushedOn   = false;   // что реально записано в USB
    bool     m_lastReasonsShared = false;  // список причин уже в журнале
    qint64   m_lastOpenAttemptMs = 0;
    class QTimer *m_timer = nullptr;
};
