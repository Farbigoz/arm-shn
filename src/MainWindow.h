#pragma once

// Главное окно АРМ-ШН: панель управления сетью (подключение, выбор
// адаптера через меню), схема перегона, панель диагностики, окно графиков
// АЦП, панель воспроизведения архива, журнал событий и часы (онлайн/архив).
//
// Настройки TTL, пересчёта АЦП, параметров архива и IP-адресов УТР
// задаются конфигурационным файлом arm-shn.json (см. AppConfig).
// Запись архива ведётся всегда, пока приложение запущено.

#include "AppConfig.h"
#include "AppState.h"
#include "SchemeView.h"
#include "JournalLog.h"
#include "UdpTelemetry.h"

#include <QImage>
#include <QMainWindow>
#include <QMap>
#include <QPair>

class ChannelGraphWindow;
class DetailsPanel;
class PlaybackPanel;
class SchemeLegendWindow;
class QDateEdit;
class QLabel;
class QPlainTextEdit;
class QPushButton;
#include <QToolButton>
class QDockWidget;
class QAction;
class QTimer;
class QToolBar;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    // configPath — путь из --config (пустой — автопоиск стандартных мест).
    explicit MainWindow(const QString &configPath = QString(),
                        QWidget *parent = nullptr);

    // Загрузка схемы перегона из файла JSON (аргумент командной строки).
    void loadSchemeFromArg(const QString &path);
    // Догрузка/замена конфигурационного файла во время работы.
    void loadConfigFromArg(const QString &path);
    // Доступ к состоянию (для инъекции демо-данных в режиме --render).
    AppState *appState() { return m_state; }
    // Доступ к мнемосхеме (автотесты вида схемы)
    SchemeView *view() { return m_view; }
    // Кнопка тулбара «полная/упрощенная мнемосхема» (автотест:
    // имитация щелчка переключает вид)
    QToolButton *viewKindButton() { return m_btnViewKind; }
    // Щелчок по кнопке переключения видов (визуальная проверка)
    void switchViewKindButton() { if (m_btnViewKind) m_btnViewKind->click(); }
    AppState *state() { return m_state; }
    // Режим --record: подключение ко всем интерфейсам и запуск записи.
    void startAutoRecord();
    // «Скрыть подключение» (для ключа --hide-blocks и автотестов)
    void setHideBlocks(bool on);
    // Снимок мнемосхемы в изображение (для документации и проверки).
    QImage renderSchemeToImage(const QSize &size = QSize(2800, 1900));
    // v1.0.5 (П3): вид схемы для снимка --render-* (без настроек)
    void setViewKindForRender(SchemeView::ViewKind kind);
    void setCompactForRender(bool on);
    void setRowsForRender(int rows);
    // Подача одного Ethernet-кадра «в сеть» приложения (автотесты,
    // --replay-pcap): кадр проходит тот же путь, что живой приём из
    // сырого сокета — туннель УТР (0x892F) → телеметрия и монитор FSFB/2,
    // обычный IPv4 → только монитор FSFB/2 (телеметрия по обычному UDP
    // приходит через QUdpSocket).
    bool injectRawFrame(const QByteArray &frame);

    // --- Ряды мнемосхемы (горячие клавиши Ctrl+ / Ctrl- / Ctrl+0) --------
    // Текущее число рядов с учётом приоритетов: выбор оператора
    // (QSettings scheme/rows) → конфигурационный файл ui.rows → файл схемы.
    int effectiveRows() const;
    // Применить эффективное число рядов к виду (после загрузки схемы).
    void applyRowsToView();
    // Изменить число рядов на лету (+1/−1); сохраняется при перезапуске.
    void changeRows(int delta);
    // Явно задать число рядов (0 — авто) и запомнить выбор.
    void setRowsOverride(int rows);

    // --- Вид мнемосхемы (Раунд 37: «полная»/«упрощенная») ------------------
    // Переключение из меню «Вид» и кнопки тулбара; кнопка «Скрыть
    // подключение» доступна только в полной схеме.
    void setViewKind(SchemeView::ViewKind kind);

protected:
    void closeEvent(QCloseEvent *ev) override;

private slots:
    void onConnectToggle();
    void onChooseAdapter();
    void onOpenConfig();    // «Файл → Загрузить конфигурацию…» (единый файл)
    void onOpenScheme();
    void onUtrSelected(int module);
    void onUtrActivated(int module);
    void onChannelActivated(int module, int channel);
    void onLegendActivated();   // окно легенды обозначений
    void onUtrChanged(int module);
    void onStatsChanged();
    void onEventMessage(const QString &msg);
    void onArchiveEventMessage(const QString &msg);
    void onClockTick();
    void onPlaybackStarted();
    void onPlaybackEnded();
    // Переключение на другой файл архива БЕЗ выхода в оперативный режим
    void onPlaybackFileSwitched(const QString &path);
    void onArchiveCleanup();
    // --- навигация по журналу -----------------------------------------
    // «Общий» — последние 1000 записей (продолжает принимать новые);
    // «За сегодня» — записи текущего дня (+ новые);
    // «Перейти» — записи выбранной даты (просмотр, без новых строк).
    void onJournalGeneral();
    void onJournalToday();
    void onJournalGo();
private:
    void buildUi();
    void loadScheme(const QString &path, bool remember);
    // Перенос значений конфигурационного файла в настройки состояния.
    void applyConfigToSettings();
    bool startNetwork();
    void stopNetwork();
    void appendLog(const QString &msg);
    void appendArchiveLog(const QString &msg);   // журнал архива
    void updateStatusBar();
    // Строка состояния перегона над схемой: «в норме» / обрывы ВОЛС и
    // УТР без данных — по ЖИВОМУ приёму (то же, что включает реле)
    void updateStatusBanner();
    // Ошибки конфигурации для строки состояния: конфиг, файл схемы, arm_link
    QStringList configErrors() const;
    void startRecordingIfConfigured();
    void cleanupArchiveNow();
    // Синхронизация кнопок тулбара с видимостью панелей
    void syncToolbarToggles();
    // Показать журнал архива (автоматически при начале воспроизведения)
    void showArchiveJournal(bool show);
    // --- журнал: файлы по дням и навигация ---------------------------
    // Каталог файлов журнала: конфиг ("journal": { "folder": ... }),
    // по умолчанию — <корень архива>/journal
    QString journalFolderDefault() const;
    // Показать записи одного дня; live — продолжать принимать новые
    void journalShowDay(const QDate &day, bool live);
    // Тема оформления (меню «Вид → Тема»)
    void setLightTheme(bool light);
    void restyleUi();
    void setModeBadge(bool online);

    AppState *m_state = nullptr;
    UdpTelemetry *m_udp = nullptr;
    SchemeView *m_view = nullptr;
    // v1.0.6: USB-реле MP709 — сигнализация ошибок телеметрии
    class RelayController *m_relay = nullptr;
    DetailsPanel *m_details = nullptr;
    PlaybackPanel *m_playback = nullptr;
    SchemeLegendWindow *m_legendWin = nullptr;   // окно легенды (по требованию)

    AppConfig m_appCfg;
    QString m_configArgPath;  // путь из --config (пустой — автопоиск)
    QString m_currentAdapter;   // имя выбранного адаптера (QNetworkInterface)

    QAction *m_actConnect = nullptr;
    QAction *m_actAutoconnect = nullptr;
    QAction *m_actViewFull = nullptr;     // «Мнемосхема полная»
    QAction *m_actViewSimple = nullptr;   // «Мнемосхема упрощенная»
    QAction *m_actThemeDark = nullptr;
    QAction *m_actThemeLight = nullptr;
    QToolBar *m_toolbar = nullptr;
    // Однотипные кнопки тулбара: масштаб, диагностика, журнал, архив.
    // Кнопки панелей — переключатели: открывают/закрывают
    // соответствующую панель, их состояние видно по нажатости.
    QToolButton *m_btnZoomIn = nullptr;
    QToolButton *m_btnZoomFit = nullptr;
    QToolButton *m_btnZoomOut = nullptr;
    QToolButton *m_btnHideBlocks = nullptr; // скрыть подключение (блоки схем)
    QToolButton *m_btnViewKind = nullptr;   // полная/упрощенная мнемосхема
    QToolButton *m_btnDiag = nullptr;
    QToolButton *m_btnJournal = nullptr;
    QToolButton *m_btnArchive = nullptr;
    QDockWidget *m_logDock = nullptr;
    // Второй экземпляр журнала — события воспроизведения архива
    QDockWidget *m_archLogDock = nullptr;
    QPlainTextEdit *m_archLog = nullptr;
    QLabel *m_clock = nullptr;
    QLabel *m_modeBadge = nullptr;
    QPlainTextEdit *m_log = nullptr;
    // Журнал в файлах «день — файл» + навигация по нему
    JournalLog m_journal;
    QPushButton *m_btnJournalGeneral = nullptr;
    QPushButton *m_btnJournalToday = nullptr;
    QDateEdit *m_journalDate = nullptr;
    QPushButton *m_btnJournalGo = nullptr;
    QLabel *m_journalMode = nullptr;
    bool m_journalLive = true;    // в просмотр добавляются новые строки
    QLabel *m_statLbl = nullptr;
    QLabel *m_recLbl = nullptr;
    QWidget *m_recLamp = nullptr;   // моргающая красная лампа «запись»

    // Открытые окна графиков каналов (по одному на пару УТР+канал)
    QMap<QPair<int, int>, ChannelGraphWindow *> m_channelGraphs;

    QTimer *m_clockTimer = nullptr;
    QLabel *m_statusBanner = nullptr;
    QTimer *m_bannerTimer = nullptr;
    // Ошибка загрузки файла схемы (пусто — загружен или не загружался)
    QString m_schemeLoadError;
    QTimer *m_cleanupTimer = nullptr;
    bool m_networkUp = false;
    // Очередной started (от play()) — продолжение уже идущего
    // воспроизведения после переключения файла архива: не писать
    // «Воспроизведение архива начато» повторно (режим не прерывался).
    bool m_pbSwitchPending = false;
};
