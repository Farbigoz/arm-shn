#include "MainWindow.h"
#include "ArchiveCopyDialog.h"
#include "ChannelGraph.h"
#include "DetailsPanel.h"
#include "JournalLog.h"
#include "LegendWindow.h"
#include "PlaybackPanel.h"
#include "Version.h"
#include "FiberDiag.h"
#include "RelayController.h"   // v1.0.6: USB-реле MP709 (сигнализация ошибок)
#include "SchemeView.h"
#include "Theme.h"
#include "ToolbarIcons.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QUdpSocket>

namespace {

// Диалог выбора сетевого адаптера (меню «Сеть → Выбрать адаптер…»).
class AdapterDialog : public QDialog {
public:
    AdapterDialog(QWidget *parent, const QString &current)
        : QDialog(parent)
    {
        setWindowTitle(QStringLiteral("Выбор сетевого адаптера"));
        setMinimumWidth(430);
        auto *lay = new QVBoxLayout(this);

        lay->addWidget(new QLabel(
            QStringLiteral("Адаптер, к которому подключён медиаконвертор "
                           "кольца ВОЛС:"), this));
        m_combo = new QComboBox(this);
        m_combo->addItem(QStringLiteral("Все интерфейсы (0.0.0.0)"),
                         QString());
        int prefer = 0;
        const auto ifs = QNetworkInterface::allInterfaces();
        for (const QNetworkInterface &ni : ifs) {
            if (!(ni.flags() & QNetworkInterface::IsUp)
                || (ni.flags() & QNetworkInterface::IsLoopBack))
                continue;
            QString ip;
            for (const QNetworkAddressEntry &e : ni.addressEntries())
                if (e.ip().protocol() == QAbstractSocket::IPv4Protocol) {
                    ip = e.ip().toString();
                    break;
                }
            if (ip.isEmpty()) continue;
            m_combo->addItem(QStringLiteral("%1 (%2)")
                                 .arg(ni.humanReadableName(), ip),
                             ni.name());
            if (ni.name() == current)
                prefer = m_combo->count() - 1;
        }
        m_combo->setCurrentIndex(prefer);
        lay->addWidget(m_combo);

        auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok
                                        | QDialogButtonBox::Cancel, this);
        connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
        lay->addWidget(bb);
    }
    QString selectedName() const
    { return m_combo->currentData().toString(); }

private:
    QComboBox *m_combo = nullptr;
};

// Моргающая лампа «запись»: красная пульсация при активной записи,
// серая точка — когда записи нет.
class RecLamp : public QWidget {
public:
    explicit RecLamp(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setFixedSize(16, 16);
        m_timer.setInterval(500);
        m_timer.callOnTimeout([this]() {
            m_blink = !m_blink;
            update();
        });
    }

    void setActive(bool on)
    {
        if (on == m_active)
            return;
        m_active = on;
        m_blink = false;
        if (m_active)
            m_timer.start();
        else
            m_timer.stop();
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        QColor c;
        if (!m_active)
            c = QColor(0x70, 0x7a, 0x86);                       // погашена
        else if (m_blink)
            c = QColor(0xff, 0x3b, 0x30);                       // яркая
        else
            c = QColor(0x7a, 0x1e, 0x1a);                       // тусклая
        p.setPen(QPen(QColor(0x33, 0x38, 0x40), 1));
        p.setBrush(c);
        p.drawEllipse(rect().adjusted(1, 1, -1, -1));
    }

private:
    QTimer m_timer;
    bool m_active = false;
    bool m_blink = false;
};

// Удаление устаревших дневных папок архива (формат ГГГГ-ММ-ДД).
int cleanupArchiveFolders(const QString &root, int retentionDays,
                          QStringList *removed)
{
    if (root.isEmpty() || retentionDays <= 0)
        return 0;
    QDir dir(root);
    if (!dir.exists())
        return 0;
    const QDate cutoff = QDate::currentDate().addDays(-qMax(1, retentionDays));
    int n = 0;
    const QStringList entries = dir.entryList(
        QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &e : entries) {
        const QDate d = QDate::fromString(e, QStringLiteral("yyyy-MM-dd"));
        if (!d.isValid() || d >= cutoff)
            continue;
        if (QDir(root + QLatin1Char('/') + e).removeRecursively()) {
            ++n;
            if (removed) removed->append(e);
        }
    }
    return n;
}

} // namespace

MainWindow::MainWindow(const QString &configPath, QWidget *parent)
    : QMainWindow(parent)
{
    m_configArgPath = configPath;
    m_state = new AppState(this);
    // v1.0.6: контроллер USB-реле MP709. Создаётся ВСЕГДА (контроль
    // ошибок дешевле таймера), активируется секцией "relay" конфига
    m_relay = new RelayController(m_state, this);
    connect(m_relay, &RelayController::stateChanged,
            this, [this](bool on, const QString &reason) {
        appendLog(QStringLiteral("Реле MP709: %1 (%2)")
                  .arg(on ? QStringLiteral("ТРЕВОГА")
                          : QStringLiteral("норма"))
                  .arg(reason));
    });
    connect(m_relay, &RelayController::diagMessage,
            this, &MainWindow::appendLog);
    m_udp = new UdpTelemetry(this);

    connect(m_udp, &UdpTelemetry::batchReady,
            m_state, &AppState::applyLiveBatch);
    // Сырой поток для захвата .umrec (формат unimon, совместимые файлы)
    connect(m_udp, &UdpTelemetry::rawDatagram,
            m_state, &AppState::recordRawDatagram);
    // .umrec-воспроизведение: у AppState свой парсер и своё зеркало —
    // живой парсер (m_udp) архивных датаграмм не видит
    // Схема источника собрана: пересобрать сообщение схемы и отдать
    // AppState — оно вписывается в начало файлов .umrec (knownSchemas)
    connect(m_udp, &UdpTelemetry::schemaArrived, this, [this](int source) {
        const udiag::Schema &s = m_udp->schemaOf(source);
        if (s.records.isEmpty() || s.body.isEmpty())
            return;
        m_state->noteSchemaMessage(
            source, udiag::buildSchemaMessage(source, s.deviceName,
                                              s.body, s.hash));
    });
    connect(m_udp, &UdpTelemetry::warning,
            this, &MainWindow::onEventMessage);
    connect(m_state, &AppState::utrChanged, this, &MainWindow::onUtrChanged);
    connect(m_state, &AppState::schemeChanged, this, [this]() {
        m_view->rebuild(m_state->scheme(), m_state);
        // сохранённое число рядов действует и после смены схемы
        applyRowsToView();
    });
    // Сброс отображаемого состояния (открыт файл архива / закрыт архив):
    // схема перечитывает состояние ЦЕЛИКОМ — УТР, которых нет в архиве
    // (или в живых данных после закрытия), показывают «НЕТ ДАННЫХ» (magenta),
    // а не зависшие показания (замечание оператора о воспроизведении
    // места, где в сети было только 2 УТР).
    connect(m_state, &AppState::displayReset, this, [this]() {
        m_view->refreshAll();
        updateStatusBar();
    });
    connect(m_state, &AppState::statsChanged, this, &MainWindow::onStatsChanged);
    connect(m_state, &AppState::eventMessage, this, &MainWindow::onEventMessage);
    connect(m_state->playback(), &PlaybackDriver::started,
            this, &MainWindow::onPlaybackStarted);
    connect(m_state->playback(), &PlaybackDriver::stopped,
            this, &MainWindow::onPlaybackEnded);
    // Бесшовное переключение файла архива (без выхода в оперативный режим)
    connect(m_state->playback(), &PlaybackDriver::fileSwitched,
            this, &MainWindow::onPlaybackFileSwitched);

    buildUi();

    // --- Конфигурационный файл -------------------------------------------------
    m_appCfg = AppConfig::load(m_configArgPath);
    // Каталог файлов журнала — до первых записей (чтобы и строки старта
    // попали в файл дня)
    m_journal.setFolder(journalFolderDefault());
    appendLog(QStringLiteral("АРМ-ШН версия %1").arg(armShnVersionFull()));
    for (const QString &e : m_appCfg.errors)
        appendLog(QStringLiteral("ОШИБКА КОНФИГУРАЦИИ: ") + e);
    for (const QString &w : m_appCfg.warnings)
        appendLog(w);
    appendLog(m_appCfg.summary());
    // --- Схема ------------------------------------------------------------------
    // Один конфигурационный файл: секция «scheme» может содержать схему
    // перегона целиком. Приоритет источника схемы:
    //   аргумент командной строки (--scheme) > «scheme.path» из конфига >
    //   схема, встроенная в конфиг (scheme.objects) > последняя открытая
    //   в меню «Файл» > встроенная в программу схема по умолчанию.
    QSettings s;
    const QString cfgScheme = m_appCfg.schemePath;
    if (!cfgScheme.isEmpty()) {
        loadScheme(cfgScheme, false);
    } else if (m_appCfg.hasEmbeddedScheme) {
        m_state->setScheme(m_appCfg.embeddedScheme);
        appendLog(QStringLiteral("Схема из конфигурационного файла: %1 "
                                 "(%2 объектов)")
                  .arg(m_appCfg.embeddedScheme.name)
                  .arg(m_appCfg.embeddedScheme.objects.size()));
    } else {
        const QString lastScheme = s.value(QStringLiteral("scheme/last")).toString();
        if (!lastScheme.isEmpty())
            loadScheme(lastScheme, true);
        else
            m_state->setScheme(SchemeConfig::defaultScheme());
    }
    applyConfigToSettings();
    m_view->rebuild(m_state->scheme(), m_state);
    // Сохранённый вид мнемосхемы (полная/упрощенная) применяется
    // после отрисовки — вместе с состоянием кнопки тулбара и пунктов
    {
        QSettings st;
        if (st.value(QStringLiteral("view/kind"), QVariant(false)).toBool())
            setViewKind(SchemeView::ViewKind::Connections);
    }
    // Число рядов мнемосхемы: выбор оператора (Ctrl+/Ctrl-) →
    // конфигурационный файл → файл схемы
    applyRowsToView();
    // Вид схемы (масштаб и центр) — как при прошлом закрытии приложения
    m_view->restoreViewState();

    // --- Архив -------------------------------------------------------------------
    QString root = m_appCfg.archiveFolder;
    if (root.isEmpty())
        root = s.value(QStringLiteral("archive/root")).toString();
    if (root.isEmpty())
        root = QCoreApplication::applicationDirPath()
               + QStringLiteral("/archive");
    m_state->setArchiveRoot(root);
    m_playback->refreshTree();

    // Запись ведётся всегда, пока приложение запущено
    startRecordingIfConfigured();

    // Очистка устаревшего архива: при старте и далее каждые 12 часов
    onArchiveCleanup();
    m_cleanupTimer = new QTimer(this);
    m_cleanupTimer->setInterval(12 * 3600 * 1000);
    connect(m_cleanupTimer, &QTimer::timeout, this, &MainWindow::onArchiveCleanup);
    m_cleanupTimer->start();

    // --- Сеть ----------------------------------------------------------------------
    // Сетевой адаптер: конфигурационный файл (если задан) имеет приоритет
    // над последним выбранным в меню «Сеть»
    m_currentAdapter = m_appCfg.hasAdapter
        ? m_appCfg.adapter
        : s.value(QStringLiteral("network/adapter")).toString();
    if (m_appCfg.autoconnect
        && s.value(QStringLiteral("network/autoconnect"), true).toBool()) {
        if (startNetwork())
            appendLog(QStringLiteral("Автоподключение: %1")
                      .arg(m_currentAdapter.isEmpty()
                               ? QStringLiteral("все интерфейсы (0.0.0.0)")
                               : m_currentAdapter));
    }

    m_clockTimer = new QTimer(this);
    m_clockTimer->setInterval(200);
    connect(m_clockTimer, &QTimer::timeout, this, &MainWindow::onClockTick);
    m_clockTimer->start();

    // --- Компоновка окна ---------------------------------------------------------
    // Геометрия и расположение панелей (журнал, диагностика, архив)
    // запоминаются при закрытии и восстанавливаются при запуске.
    const QByteArray geo = s.value(QStringLiteral("window/geometry")).toByteArray();
    if (!geo.isEmpty())
        restoreGeometry(geo);
    const QByteArray winState = s.value(QStringLiteral("window/state")).toByteArray();
    if (!winState.isEmpty())
        restoreState(winState);
    syncToolbarToggles();
    // Состояние «скрыть подключение»: выбор оператора (кнопка, прошлые
    // сеансы) имеет приоритет; конфигурационный файл (ui.hide_blocks)
    // задаёт значение ПО УМОЛЧАНИЮ — как ui.theme. Раньше явный
    // «hide_blocks»: false в конфиге перебивал сохранённый выбор
    // оператора, что противоречило документации.
    if (m_btnHideBlocks) {
        const bool hide = s.contains(QStringLiteral("ui/hide_blocks"))
            ? s.value(QStringLiteral("ui/hide_blocks")).toBool()
            : (m_appCfg.uiHideBlocks == 1);
        if (hide) {
            QSignalBlocker block(m_btnHideBlocks);
            m_btnHideBlocks->setChecked(true);
        }
        m_view->setCompact(hide);
    }

    // Оформление (палитра применена в main до создания окна)
    restyleUi();
    updateStatusBar();

    // Журнал: показать сегодняшние записи (в том числе — от прошлых
    // запусков приложения в этот день) и продолжать принимать новые
    onJournalToday();
}

void MainWindow::buildUi()
{
    setWindowTitle(QStringLiteral("АРМ-ШН %1 — мониторинг УТР (ЧКАБ)").arg(armShnVersion()));
    resize(1500, 900);

    // Схема в центре
    m_view = new SchemeView(this);
    // Строка состояния перегона — над схемой, крупно
    {
        auto *central = new QWidget(this);
        auto *lay = new QVBoxLayout(central);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(0);
        m_statusBanner = new QLabel(central);
        m_statusBanner->setWordWrap(true);
        m_statusBanner->setMinimumHeight(44);
        m_statusBanner->setTextFormat(Qt::RichText);
        lay->addWidget(m_statusBanner);
        lay->addWidget(m_view, 1);
        setCentralWidget(central);
        m_bannerTimer = new QTimer(this);
        m_bannerTimer->setInterval(500);
        connect(m_bannerTimer, &QTimer::timeout,
                this, &MainWindow::updateStatusBanner);
        m_bannerTimer->start();
    }
    connect(m_view, &SchemeView::utrSelected,
            this, &MainWindow::onUtrSelected);
    connect(m_view, &SchemeView::utrActivated,
            this, &MainWindow::onUtrActivated);
    connect(m_view, &SchemeView::channelActivated,
            this, &MainWindow::onChannelActivated);
    connect(m_view, &SchemeView::legendActivated,
            this, &MainWindow::onLegendActivated);

    // --- Панель управления ---------------------------------------------------
    // Однотипные кнопки: [+] [домик] [−] | [диагностика] [журнал] [архив].
    // Кнопки панелей — переключатели: открывают/закрывают панель.
    // Подключение/отключение — только через меню «Сеть».
    auto *tb = addToolBar(QStringLiteral("Управление"));
    m_toolbar = tb;
    tb->setObjectName(QStringLiteral("mainToolbar"));
    tb->setMovable(false);

    auto mkToolBtn = [this](const QIcon &icon, const QString &tip) {
        auto *b = new QToolButton(this);
        b->setIcon(icon);
        b->setToolTip(tip);
        b->setStatusTip(tip);
        b->setToolButtonStyle(Qt::ToolButtonIconOnly);
        b->setAutoRaise(false);
        b->setFixedSize(QSize(44, 30));
        return b;
    };

    m_btnZoomIn = mkToolBtn(tbicons::zoomInIcon(),
        QStringLiteral("Приблизить (также Ctrl+колесо мыши)"));
    m_btnZoomFit = mkToolBtn(tbicons::homeIcon(),
        QStringLiteral("По размеру — уместить схему в окно"));
    m_btnZoomOut = mkToolBtn(tbicons::zoomOutIcon(),
        QStringLiteral("Отдалить (также Ctrl+колесо мыши)"));
    // Скрыть подключение: убрать блоки схем увязки/извещения/смены
    // направления и расположить УТР компактно (в одну линию)
    m_btnHideBlocks = mkToolBtn(tbicons::hideBlocksIcon(),
        QStringLiteral("Скрыть подключение — скрыть блоки схем увязки, "
                       "извещения и смены направления, УТР компактно"));
    m_btnHideBlocks->setCheckable(true);
    connect(m_btnZoomIn, &QToolButton::clicked, m_view, &SchemeView::zoomIn);
    connect(m_btnZoomOut, &QToolButton::clicked, m_view, &SchemeView::zoomOut);
    connect(m_btnZoomFit, &QToolButton::clicked, m_view, &SchemeView::zoomFit);
    connect(m_btnHideBlocks, &QToolButton::toggled, this,
            [this](bool on) {
        QSettings().setValue(QStringLiteral("ui/hide_blocks"), on);
        m_view->setCompact(on);
        appendLog(on ? QStringLiteral(
                      "Мнемосхема: подключение скрыто — блоки схем убраны, "
                      "УТР расположены компактно")
                    : QStringLiteral(
                      "Мнемосхема: показаны блоки схем увязки, извещения "
                      "и смены направления"));
    });
    // Раунд 37: ОТДЕЛЬНАЯ кнопка переключения мнемосхем — «полная»
    // (УТР с диагностикой каналов) / «упрощенная» (мини-УТР + блоки
    // схем). Нажата — упрощенная (как в меню «Вид»).
    m_btnViewKind = mkToolBtn(tbicons::viewKindIcon(),
        QStringLiteral("Мнемосхема полная — включена; щелчок: показать "
                       "упрощенную мнемосхему"));
    m_btnViewKind->setCheckable(true);
    connect(m_btnViewKind, &QToolButton::toggled, this, [this](bool on) {
        setViewKind(on ? SchemeView::ViewKind::Connections
                       : SchemeView::ViewKind::Mnemo);
    });
    tb->addWidget(m_btnZoomIn);
    tb->addWidget(m_btnZoomFit);
    tb->addWidget(m_btnZoomOut);
    tb->addWidget(m_btnHideBlocks);
    tb->addWidget(m_btnViewKind);

    tb->addSeparator();   // сплиттер

    m_btnDiag = mkToolBtn(tbicons::utrDiagIcon(),
        QStringLiteral("Диагностика УТР — открыть/закрыть панель"));
    m_btnDiag->setCheckable(true);
    m_btnJournal = mkToolBtn(tbicons::journalIcon(),
        QStringLiteral("Журнал событий — открыть/закрыть"));
    m_btnJournal->setCheckable(true);
    m_btnArchive = mkToolBtn(tbicons::archiveIcon(),
        QStringLiteral("Воспроизведение архива — открыть/закрыть виджет"));
    m_btnArchive->setCheckable(true);
    tb->addWidget(m_btnDiag);
    tb->addWidget(m_btnJournal);
    tb->addWidget(m_btnArchive);

    // Часы и режим
    QWidget *stretch = new QWidget(this);
    stretch->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tb->addWidget(stretch);
    m_modeBadge = new QLabel(QStringLiteral("ОНЛАЙН"), this);
    tb->addWidget(m_modeBadge);
    m_clock = new QLabel(QStringLiteral("—"), this);
    m_clock->setFont(Theme::fontMono());
    tb->addWidget(m_clock);

    // --- Док-панели ----------------------------------------------------------
    // Имена объектов обязательны для сохранения/восстановления компоновки.
    // Панель диагностики, как журнал и архив, разрешено перемещать по всем
    // областям окна (в том числе вниз/вверх).
    m_details = new DetailsPanel(m_state, this);
    m_details->setObjectName(QStringLiteral("dockDetails"));
    m_details->setAllowedAreas(Qt::AllDockWidgetAreas);
    addDockWidget(Qt::RightDockWidgetArea, m_details);

    m_playback = new PlaybackPanel(m_state, this);
    m_playback->setObjectName(QStringLiteral("dockPlayback"));
    m_playback->setAllowedAreas(Qt::AllDockWidgetAreas);
    addDockWidget(Qt::RightDockWidgetArea, m_playback);
    m_playback->hide();
    connect(m_playback, &PlaybackPanel::playbackEnded,
            this, &MainWindow::onPlaybackEnded);

    // Окно легенды обозначений — создаётся по требованию (меню «Вид»
    // или двойной щелчок по легенде на мнемосхеме)
    m_legendWin = nullptr;

    // Журнал событий (живые события — записывается непрерывно).
    // Каждая строка дублируется в файл дня <корень>/journal-ГГГГ-ММ-ДД.log
    // (см. JournalLog); кнопки навигации: «Общий» (последние 1000 записей
    // по всем дням), «За сегодня» и «Перейти» к выбранной дате.
    m_logDock = new QDockWidget(QStringLiteral("Журнал событий"), this);
    m_logDock->setObjectName(QStringLiteral("dockJournal"));
    auto *journalHost = new QWidget(m_logDock);
    auto *journalLay = new QVBoxLayout(journalHost);
    journalLay->setContentsMargins(6, 6, 6, 6);
    journalLay->setSpacing(4);

    auto *journalRow = new QHBoxLayout();
    journalRow->setSpacing(6);
    m_btnJournalGeneral = new QPushButton(
        QStringLiteral("Общий"), journalHost);
    m_btnJournalGeneral->setToolTip(QStringLiteral(
        "Последние 1000 записей журнала по всем дням;\n"
        "новые события продолжают добавляться в конец"));
    connect(m_btnJournalGeneral, &QPushButton::clicked,
            this, &MainWindow::onJournalGeneral);
    m_btnJournalToday = new QPushButton(
        QStringLiteral("За сегодня"), journalHost);
    m_btnJournalToday->setToolTip(QStringLiteral(
        "Записи журнала за текущий день;\n"
        "новые события продолжают добавляться в конец"));
    connect(m_btnJournalToday, &QPushButton::clicked,
            this, &MainWindow::onJournalToday);
    m_journalDate = new QDateEdit(QDate::currentDate(), journalHost);
    m_journalDate->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    m_journalDate->setCalendarPopup(true);
    m_journalDate->setToolTip(QStringLiteral(
        "Дата для перехода по журналу"));
    m_btnJournalGo = new QPushButton(QStringLiteral("Перейти"), journalHost);
    m_btnJournalGo->setToolTip(QStringLiteral(
        "Показать записи журнала за выбранную дату\n"
        "(просмотр — новые события идут только в файл)"));
    connect(m_btnJournalGo, &QPushButton::clicked,
            this, &MainWindow::onJournalGo);
    journalRow->addWidget(m_btnJournalGeneral);
    journalRow->addWidget(m_btnJournalToday);
    journalRow->addStretch(1);
    journalRow->addWidget(m_journalDate);
    journalRow->addWidget(m_btnJournalGo);
    journalLay->addLayout(journalRow);

    m_log = new QPlainTextEdit(journalHost);
    m_log->setReadOnly(true);
    // Без усечения блока: навигация показывает выбранный день целиком
    m_log->setMaximumBlockCount(0);
    journalLay->addWidget(m_log, 1);

    m_journalMode = new QLabel(journalHost);
    m_journalMode->setFont(Theme::fontSmall());
    journalLay->addWidget(m_journalMode);

    m_logDock->setWidget(journalHost);
    addDockWidget(Qt::BottomDockWidgetArea, m_logDock);

    // Второй экземпляр журнала — события воспроизведения архива
    // (открывается автоматически при начале воспроизведения)
    m_archLogDock = new QDockWidget(
        QStringLiteral("Журнал (архив) — события воспроизведения"), this);
    m_archLogDock->setObjectName(QStringLiteral("dockJournalArchive"));
    m_archLog = new QPlainTextEdit(m_archLogDock);
    m_archLog->setReadOnly(true);
    m_archLog->setMaximumBlockCount(2000);
    m_archLogDock->setWidget(m_archLog);
    addDockWidget(Qt::BottomDockWidgetArea, m_archLogDock);
    m_archLogDock->hide();

    tabifyDockWidget(m_logDock, m_archLogDock);

    // --- Кнопки-переключатели панелей ----------------------------------
    // Открыть/закрыть панель; закрытие панели архива останавливает
    // воспроизведение (как крестик панели).
    connect(m_btnDiag, &QToolButton::clicked, this, [this](bool on) {
        if (on) {
            m_details->show();
            m_details->raise();
            m_details->activateWindow();
        } else {
            m_details->close();
        }
    });
    connect(m_btnJournal, &QToolButton::clicked, this, [this](bool on) {
        if (on) {
            m_logDock->show();
            m_logDock->raise();
        } else {
            m_logDock->close();
        }
    });
    connect(m_btnArchive, &QToolButton::clicked, this, [this](bool on) {
        if (on) {
            m_playback->show();
            m_playback->raise();
            m_playback->activateWindow();
        } else {
            // close() — как крестик: остановить воспроизведение и скрыть
            m_playback->close();
        }
    });
    // Синхронизация нажатости кнопок с видимостью панелей
    // (закрытие крестиком, выбором меню «Вид» или восстановлением
    // компоновки при запуске)
    auto syncBtn = [](QToolButton *btn, bool visible) {
        QSignalBlocker block(btn);
        btn->setChecked(visible);
    };
    connect(m_details, &QDockWidget::visibilityChanged, this,
            [this, syncBtn](bool vis) { syncBtn(m_btnDiag, vis); });
    connect(m_logDock, &QDockWidget::visibilityChanged, this,
            [this, syncBtn](bool vis) { syncBtn(m_btnJournal, vis); });
    connect(m_playback, &QDockWidget::visibilityChanged, this,
            [this, syncBtn](bool vis) { syncBtn(m_btnArchive, vis); });

    // --- Меню -------------------------------------------------------------------
    // «Файл»: ЕДИНЫЙ конфигурационный файл — «Загрузить конфигурацию…»
    // применяет всё сразу (сеть, схему перегона из секции "scheme",
    // цепи, индикацию, архив, оформление). «Открыть схему…» остаётся для
    // отдельных файлов схем (поддерживается для совместимости).
    QMenu *mFile = menuBar()->addMenu(QStringLiteral("Файл"));
    QAction *aConfig = mFile->addAction(
        QStringLiteral("Загрузить конфигурацию…"));
    aConfig->setToolTip(QStringLiteral(
        "Единый файл настроек (arm-shn.json): сеть, схема перегона, цепи, "
        "индикация, архив и оформление — всё в одном файле"));
    connect(aConfig, &QAction::triggered, this, &MainWindow::onOpenConfig);
    QAction *aScheme = mFile->addAction(QStringLiteral("Открыть схему…"));
    connect(aScheme, &QAction::triggered, this, &MainWindow::onOpenScheme);
    mFile->addSeparator();
    // Копирование архивов на USB-флеш-накопитель с выбором промежутка
    QAction *aUsbCopy = mFile->addAction(
        QStringLiteral("Копировать архив на USB…"));
    aUsbCopy->setToolTip(QStringLiteral(
        "Часовые файлы архива, захваты .umrec с метками и журналы "
        "за выбранные дату и время — на подключённую флешку"));
    connect(aUsbCopy, &QAction::triggered, this, [this]() {
        ArchiveCopyDialog dlg(m_state->archiveRoot(), this);
        connect(&dlg, &ArchiveCopyDialog::statusMessage,
                this, &MainWindow::onEventMessage);
        dlg.exec();
    });
    mFile->addSeparator();
    QAction *aExit = mFile->addAction(QStringLiteral("Выход"));
    connect(aExit, &QAction::triggered, this, &QWidget::close);

    QMenu *mNet = menuBar()->addMenu(QStringLiteral("Сеть"));
    QAction *aAdapter = mNet->addAction(QStringLiteral("Выбрать адаптер…"));
    connect(aAdapter, &QAction::triggered, this, &MainWindow::onChooseAdapter);
    m_actConnect = mNet->addAction(QStringLiteral("Подключить"));
    connect(m_actConnect, &QAction::triggered, this, &MainWindow::onConnectToggle);
    mNet->addSeparator();
    m_actAutoconnect = mNet->addAction(
        QStringLiteral("Автоподключение при запуске"));
    m_actAutoconnect->setCheckable(true);
    m_actAutoconnect->setChecked(true);
    connect(m_actAutoconnect, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue(QStringLiteral("network/autoconnect"), on);
        appendLog(QStringLiteral("Автоподключение при запуске: %1")
                  .arg(on ? QStringLiteral("включено")
                          : QStringLiteral("выключено")));
    });

    // Диагностика: панели диагностики и наблюдения. Действия-переключатели
    // док-панелей (открыть/закрыть) — БЕЗ ДУБЛЕЙ: эти же действия больше
    // нигде не повторяются, кнопки тулбара лишь синхронизируются с ними.
    QMenu *mDiag = menuBar()->addMenu(QStringLiteral("Диагностика"));
    mDiag->addAction(m_details->toggleViewAction());
    mDiag->addAction(m_playback->toggleViewAction());
    mDiag->addAction(m_logDock->toggleViewAction());
    mDiag->addAction(m_archLogDock->toggleViewAction());
    // Открытие из меню поднимает панель наверх (вкладки доков)
    connect(m_details->toggleViewAction(), &QAction::triggered, this,
            [this](bool on) {
        if (on) { m_details->raise(); m_details->activateWindow(); }
    });
    connect(m_playback->toggleViewAction(), &QAction::triggered, this,
            [this](bool on) {
        if (on) { m_playback->raise(); m_playback->activateWindow(); }
    });
    connect(m_logDock->toggleViewAction(), &QAction::triggered, this,
            [this](bool on) { if (on) m_logDock->raise(); });
    connect(m_archLogDock->toggleViewAction(), &QAction::triggered, this,
            [this](bool on) { if (on) m_archLogDock->raise(); });

    // Вид: только оформление мнемосхемы (масштаб, ряды, легенда, тема)
    QMenu *mView = menuBar()->addMenu(QStringLiteral("Вид"));

    // Вид отображения схемы: «Мнемосхема полная» (диагностика каналов
    // в УТР) или «Мнемосхема упрощенная» (миниатюрные УТР + блоки схем,
    // без диагностики). Дублируется ОТДЕЛЬНОЙ кнопкой тулбара —
    // переключение одним щелчком (Раунд 37). Выбор запоминается.
    m_actViewFull = mView->addAction(QStringLiteral("Мнемосхема полная"));
    m_actViewFull->setCheckable(true);
    m_actViewSimple = mView->addAction(QStringLiteral("Мнемосхема упрощенная"));
    m_actViewSimple->setCheckable(true);
    {
        auto *viewGroup = new QActionGroup(this);
        viewGroup->addAction(m_actViewFull);
        viewGroup->addAction(m_actViewSimple);
        QSettings st;
        const bool conn = st.value(QStringLiteral("view/kind"),
                                    QVariant(false)).toBool();
        m_actViewFull->setChecked(!conn);
        m_actViewSimple->setChecked(conn);
    }
    connect(m_actViewFull, &QAction::triggered, this, [this]() {
        setViewKind(SchemeView::ViewKind::Mnemo);
    });
    connect(m_actViewSimple, &QAction::triggered, this, [this]() {
        setViewKind(SchemeView::ViewKind::Connections);
    });
    mView->addSeparator();

    QAction *aZoomIn = mView->addAction(QStringLiteral("Приблизить"));
    connect(aZoomIn, &QAction::triggered, m_view, &SchemeView::zoomIn);
    QAction *aZoomOut = mView->addAction(QStringLiteral("Отдалить"));
    connect(aZoomOut, &QAction::triggered, m_view, &SchemeView::zoomOut);
    QAction *aFit = mView->addAction(QStringLiteral("По размеру"));
    connect(aFit, &QAction::triggered, m_view, &SchemeView::zoomFit);
    mView->addSeparator();

    // Ряды мнемосхемы: горячие клавиши Ctrl+ / Ctrl- / Ctrl+0.
    // Выбор запоминается (перезапуск сохраняет последний вариант).
    QAction *aRowsMore = mView->addAction(
        QStringLiteral("Больше рядов перегона"));
    aRowsMore->setShortcuts({ QKeySequence(QStringLiteral("Ctrl++")),
                              QKeySequence(QStringLiteral("Ctrl+=")) });
    connect(aRowsMore, &QAction::triggered,
            this, [this]() { changeRows(+1); });
    QAction *aRowsLess = mView->addAction(
        QStringLiteral("Меньше рядов перегона"));
    aRowsLess->setShortcuts({ QKeySequence(QStringLiteral("Ctrl+-")),
                              QKeySequence(QStringLiteral("Ctrl+_")) });
    connect(aRowsLess, &QAction::triggered,
            this, [this]() { changeRows(-1); });
    QAction *aRowsAuto = mView->addAction(
        QStringLiteral("Раскладка перегона: автоматически"));
    aRowsAuto->setShortcut(QKeySequence(QStringLiteral("Ctrl+0")));
    connect(aRowsAuto, &QAction::triggered,
            this, [this]() { setRowsOverride(0); });
    mView->addSeparator();
    QAction *aLegend = mView->addAction(
        QStringLiteral("Легенда обозначений…"));
    connect(aLegend, &QAction::triggered, this, &MainWindow::onLegendActivated);
    mView->addSeparator();

    // Тема оформления: тёмная / светлая (переключение на лету)
    QMenu *mTheme = mView->addMenu(QStringLiteral("Тема"));
    auto *themeGroup = new QActionGroup(this);
    m_actThemeDark = mTheme->addAction(QStringLiteral("Тёмная"));
    m_actThemeDark->setCheckable(true);
    m_actThemeDark->setChecked(!Theme::isLight());
    themeGroup->addAction(m_actThemeDark);
    m_actThemeLight = mTheme->addAction(QStringLiteral("Светлая"));
    m_actThemeLight->setCheckable(true);
    m_actThemeLight->setChecked(Theme::isLight());
    themeGroup->addAction(m_actThemeLight);
    connect(m_actThemeDark, &QAction::triggered,
            this, [this]() { setLightTheme(false); });
    connect(m_actThemeLight, &QAction::triggered,
            this, [this]() { setLightTheme(true); });

    // Статусбар: статистика приёма, лампа записи с подписью файла
    m_statLbl = new QLabel(this);
    m_recLbl = new QLabel(this);
    const QFont sbFont = Theme::fontSmall();
    m_statLbl->setFont(sbFont);
    m_recLbl->setFont(sbFont);
    m_recLamp = new RecLamp(this);
    statusBar()->addWidget(m_statLbl, 2);
    auto *recBox = new QWidget(this);
    auto *recLay = new QHBoxLayout(recBox);
    recLay->setContentsMargins(8, 0, 6, 0);
    recLay->setSpacing(5);
    recLay->addWidget(m_recLamp);
    recLay->addWidget(m_recLbl);
    statusBar()->addPermanentWidget(recBox);

    // События воспроизведения архива — во второй экземпляр журнала
    connect(m_state, &AppState::archiveEventMessage,
            this, &MainWindow::onArchiveEventMessage);
}

void MainWindow::loadConfigFromArg(const QString &path)
{
    m_configArgPath = path;
    const SchemeSettings prevSet = m_state->settings();
    m_appCfg = AppConfig::load(path);
    for (const QString &e : m_appCfg.errors)
        appendLog(QStringLiteral("ОШИБКА КОНФИГУРАЦИИ: ") + e);
    for (const QString &w : m_appCfg.warnings)
        appendLog(w);
    appendLog(m_appCfg.summary());

    // Схема перегона из ЕДИНОГО конфигурационного файла: внешняя по
    // «scheme.path» имеет приоритет, иначе — встроенная секция «scheme»
    // (заменяет текущую схему, как и при запуске).
    // ВАЖНО: applyConfigToSettings() вызывается ПОСЛЕ применения схемы —
    // setScheme сбрасывает настройки значениями из файла схемы.
    if (!m_appCfg.schemePath.isEmpty()) {
        loadScheme(m_appCfg.schemePath, false);
    } else if (m_appCfg.hasEmbeddedScheme) {
        m_state->setScheme(m_appCfg.embeddedScheme);
        appendLog(QStringLiteral("Схема из конфигурационного файла: %1 "
                                 "(%2 объектов)")
                  .arg(m_appCfg.embeddedScheme.name)
                  .arg(m_appCfg.embeddedScheme.objects.size()));
    }
    applyConfigToSettings();

    // Каталог архива из нового конфигурационного файла
    if (!m_appCfg.archiveFolder.isEmpty()) {
        m_state->setRecording(false);
        m_state->setArchiveRoot(m_appCfg.archiveFolder);
        m_playback->refreshTree();
        startRecordingIfConfigured();
    }
    // Каталог файлов журнала (по умолчанию — рядом с архивом)
    m_journal.setFolder(journalFolderDefault());
    onArchiveCleanup();

    // Тема оформления из конфига — если оператор не выбирал свою
    if (m_appCfg.hasTheme
        && !QSettings().contains(QStringLiteral("ui/light")))
        setLightTheme(m_appCfg.themeLight);

    // Смена порта телеметрии при работающей сети — перезапуск приёма
    // (переподключение занимает доли секунды; сырой сокет туннеля УТР
    // открывается заново с новым портом)
    if (m_networkUp
        && m_state->settings().telemetryPort != prevSet.telemetryPort) {
        appendLog(QStringLiteral("Сеть: новые порты — перезапуск приёма"));
        stopNetwork();
        startNetwork();
    }

    applyRowsToView();
    m_view->rebuild(m_state->scheme(), m_state);
    updateStatusBar();
}

void MainWindow::loadSchemeFromArg(const QString &path)
{
    loadScheme(path, true);
}

void MainWindow::loadScheme(const QString &path, bool remember)
{
    SchemeConfig cfg;
    QString err;
    if (!cfg.load(path, &err)) {
        const QString text = QStringLiteral(
            "Не удалось загрузить схему:\n%1\n\n"
            "Используется встроенная схема по умолчанию.").arg(err);
        if (isVisible())
            QMessageBox::warning(this, QStringLiteral("АРМ-ШН"), text);
        else
            appendLog(text);
        m_schemeLoadError = QStringLiteral("схема %1 не загружена (%2) — "
                                           "показана встроенная схема по "
                                           "умолчанию").arg(path, err);
        m_state->setScheme(SchemeConfig::defaultScheme());
        return;
    }
    m_schemeLoadError.clear();
    m_state->setScheme(cfg);
    applyConfigToSettings();
    if (remember)
        QSettings().setValue(QStringLiteral("scheme/last"), path);
    appendLog(QStringLiteral("Схема загружена: %1 (%2)")
              .arg(cfg.name, path));
    m_playback->refreshTree();
}

// Значения конфигурационного файла имеют приоритет над параметрами,
// заданными в файле схемы.
void MainWindow::applyConfigToSettings()
{
    SchemeSettings &st = m_state->settings();
    if (m_appCfg.path.isEmpty()) {
        // Конфигурационного файла нет — оставляем значения схемы
    } else {
        st.ttlMs   = m_appCfg.ttlMs;
        st.laneTtlMs = m_appCfg.laneTtlMs;
        st.laneidInverted = m_appCfg.laneidInverted;   // Раунд 50 (П2)
        st.adcToMa = m_appCfg.adcToMa;
        st.adcLo   = m_appCfg.adcLo;
        st.adcHi   = m_appCfg.adcHi;
        if (m_appCfg.telemetryPort > 0)
            st.telemetryPort = m_appCfg.telemetryPort;
        // Линейные цепи: имена и активность (К-ОК, И-ОИ и т.д.)
        for (const AppConfig::ChannelCfg &c : m_appCfg.channels) {
            if (c.id >= 0 && c.id < utr::ChCount) {
                st.chName[c.id]   = c.name;
                st.chActive[c.id] = c.active;
            }
        }
    }
    // IP-адреса: конфигурационный файл → схема → авто (10.250.0.N)
    for (const SchemeObject &o : m_state->scheme().objects)
        for (const UtrDesc &u : o.utrs)
            if (!u.ip.isEmpty())
                st.utrIps[u.module] = u.ip;
    // v1.0.6: USB-реле MP709 — применяется при каждой загрузке
    // конфигурации (старт, меню «Файл», drag&drop): контроллер
    // перезапускается с новыми параметрами
    {
        RelayController::Config rc;
        rc.enabled     = m_appCfg.relay.enabled;
        rc.deviceId    = m_appCfg.relay.id;
        rc.invert      = m_appCfg.relay.invert;
        rc.checkMs     = m_appCfg.relay.checkMs;
        rc.retryOpenMs = m_appCfg.relay.retryMs;
        rc.mock        = m_appCfg.relay.mock;
        rc.blinkMs     = m_appCfg.relay.blinkMs;
        m_relay->applyConfig(rc);
    }
    for (const AppConfig::UtrNet &u : m_appCfg.utrIps)
        st.utrIps[u.module] = u.ip;
    // Имя схемы — в заголовок окна
    setWindowTitle(QStringLiteral("АРМ-ШН %1 — %2")
                       .arg(armShnVersionFull(), m_state->scheme().name));
    if (m_view)
        m_view->refreshAll();
}

void MainWindow::startRecordingIfConfigured()
{
    if (!m_appCfg.alwaysRecord)
        return;
    m_state->setArchiveOptions(qint64(m_appCfg.archiveMaxGb * double(1LL << 30)),
                               m_appCfg.retentionDays,
                               qint64(m_appCfg.archiveMinFreeGb * double(1LL << 30)),
                               m_appCfg.legacyUtrar);
    m_state->setRecording(true);
    if (m_state->isRecording())
        appendLog(QStringLiteral("Запись архива выполняется постоянно, "
                                 "пока приложение запущено"));
}

void MainWindow::onArchiveCleanup()
{
    const QString root = m_state->archiveRoot();
    QStringList removed;
    const int n = cleanupArchiveFolders(root, m_appCfg.retentionDays, &removed);
    if (n > 0)
        appendLog(QStringLiteral("Архив: удалено устаревших папок %1 "
                                 "(хранение %2 сут.): %3")
                  .arg(n).arg(m_appCfg.retentionDays)
                  .arg(removed.join(QStringLiteral(", "))));
}

void MainWindow::cleanupArchiveNow()
{
    onArchiveCleanup();
}

void MainWindow::startAutoRecord()
{
    // Сетевые адаптеры: прослушивание всех интерфейсов
    m_currentAdapter.clear();
    if (startNetwork())
        startRecordingIfConfigured();
}

// «Скрыть подключение» — программное переключение (ключ --hide-blocks)
void MainWindow::setHideBlocks(bool on)
{
    if (m_btnHideBlocks)
        m_btnHideBlocks->setChecked(on);
    else
        m_view->setCompact(on);
}

// --- ряды мнемосхемы ------------------------------------------------------

// Приоритет: выбор оператора горячими клавишами (QSettings) →
// конфигурационный файл (ui.rows) → файл схемы («rows»)
int MainWindow::effectiveRows() const
{
    QSettings s;
    if (s.contains(QStringLiteral("scheme/rows")))
        return s.value(QStringLiteral("scheme/rows")).toInt();
    if (m_appCfg.uiRows >= 0)
        return m_appCfg.uiRows;
    return m_state->scheme().rows;
}

// Переключение вида мнемосхемы (Раунд 37): «Мнемосхема полная» /
// «Мнемосхема упрощенная». Меню «Вид» и кнопка тулбара сводятся сюда.
// Раунд 40: «Скрыть подключение» действует и в упрощенной мнемосхеме
// (мини-УТР в одну линию без блоков схем) — кнопка доступна в обоих
// видах. Выбор вида запоминается.
void MainWindow::setViewKind(SchemeView::ViewKind kind)
{
    const bool simple = kind == SchemeView::ViewKind::Connections;
    QSettings().setValue(QStringLiteral("view/kind"), QVariant(simple));
    m_view->setViewKind(kind);
    if (m_btnViewKind) {
        QSignalBlocker b(m_btnViewKind);
        m_btnViewKind->setChecked(simple);
        m_btnViewKind->setToolTip(simple
            ? QStringLiteral("Мнемосхема упрощенная — включена; "
                              "щелчок: показать полную мнемосхему")
            : QStringLiteral("Мнемосхема полная — включена; щелчок: "
                              "показать упрощенную мнемосхему"));
    }
    if (m_actViewFull)
        m_actViewFull->setChecked(!simple);
    if (m_actViewSimple)
        m_actViewSimple->setChecked(simple);
    // Раунд 40: кнопка «Скрыть подключение» — доступна в обоих видах
    if (m_btnHideBlocks)
        m_btnHideBlocks->setEnabled(true);
    appendLog(simple
        ? QStringLiteral("Мнемосхема упрощенная: миниатюрные УТР "
                        "(название, состояние, порты ВОЛС, адрес) и блоки "
                        "схем, без диагностики каналов")
        : QStringLiteral("Мнемосхема полная: УТР с диагностикой каналов"));
}

void MainWindow::applyRowsToView()
{
    if (!m_view)
        return;
    const int rows = effectiveRows();
    if (rows >= 0)
        m_view->setRows(rows);
}

void MainWindow::changeRows(int delta)
{
    const int cur = m_view ? m_view->rows() : effectiveRows();
    int rows = cur + delta;
    if (rows < 0)  rows = 0;   // 0 — «авто»
    if (rows > 12) rows = 12;
    setRowsOverride(rows);
}

void MainWindow::setRowsOverride(int rows)
{
    if (rows < 0 || rows > 12)
        return;
    QSettings().setValue(QStringLiteral("scheme/rows"), rows);
    applyRowsToView();
    const QString text = rows == 0
        ? QStringLiteral("раскладка перегона: автоматически")
        : QStringLiteral("рядов перегона: %1").arg(rows);
    appendLog(QStringLiteral("Мнемосхема: %1").arg(text));
    if (statusBar())
        statusBar()->showMessage(text, 4000);
}

bool MainWindow::startNetwork()
{
    if (m_networkUp) return true;
    const QString ifname = m_currentAdapter;
    QHostAddress addr = QHostAddress::AnyIPv4;
    if (!ifname.isEmpty()) {
        const QNetworkInterface ni = QNetworkInterface::interfaceFromName(ifname);
        for (const QNetworkAddressEntry &e : ni.addressEntries())
            if (e.ip().protocol() == QAbstractSocket::IPv4Protocol) {
                addr = e.ip();
                break;
            }
    }
    const quint16 port = quint16(m_state->settings().telemetryPort);
    if (!m_udp->start(addr, port)) {
        appendLog(QStringLiteral("Ошибка: порт %1 занят или адаптер "
                                 "недоступен").arg(port));
        return false;
    }
    // ТУННЕЛЬ УТР (EtherType 0x892F): реальные устройства шлют телеметрию в
    // собственном туннеле, который IP-стек ОС не разбирает — обычный
    // UDP-сокет её НЕ получает (симулятор работает, железо — нет).
    // Приём сырым сокетом AF_PACKET; пустой адаптер = все интерфейсы.
    if (m_appCfg.rawCapture) {
        if (m_udp->startRaw(ifname)) {
            appendLog(QStringLiteral(
                "Приём туннеля УТР (EtherType 0x892F) включён: %1")
                .arg(ifname.isEmpty()
                         ? QStringLiteral("все интерфейсы")
                         : ifname));
        }
        // Неудача (нет CAP_NET_RAW / не Linux) уже пояснена в журнале
        // предупреждением из UdpTelemetry::warning().
    }

    m_networkUp = true;
    if (m_actConnect)
        m_actConnect->setText(QStringLiteral("Отключить"));
    m_view->setArmOnline(true);
    appendLog(QStringLiteral("Подключено: %1, порт телеметрии %2")
              .arg(ifname.isEmpty()
                       ? QStringLiteral("все интерфейсы (0.0.0.0)")
                       : ifname)
              .arg(port));
    m_state->networkStateChanged(true);
    QSettings().setValue(QStringLiteral("network/adapter"), ifname);
    return true;
}

void MainWindow::stopNetwork()
{
    if (!m_networkUp) return;
    m_udp->stop();
    m_networkUp = false;
    if (m_actConnect)
        m_actConnect->setText(QStringLiteral("Подключить"));
    m_view->setArmOnline(false);
    appendLog(QStringLiteral("Отключено"));
    m_state->networkStateChanged(false);
}

// Подача одного Ethernet-кадра в приёмный тракт приложения (автотесты,
// --replay-pcap). Возврат — кадр оказался туннелем УТР с телеметрией
// на настроенный порт (учтён и разобран).
bool MainWindow::injectRawFrame(const QByteArray &frame)
{
    return m_udp->processRawFrame(
        reinterpret_cast<const quint8 *>(frame.constData()), frame.size());
}

// --- слоты ------------------------------------------------------------------

void MainWindow::onConnectToggle()
{
    if (m_networkUp)
        stopNetwork();
    else
        startNetwork();
}

void MainWindow::onChooseAdapter()
{
    AdapterDialog dlg(this, m_currentAdapter);
    if (dlg.exec() != QDialog::Accepted)
        return;
    m_currentAdapter = dlg.selectedName();
    QSettings().setValue(QStringLiteral("network/adapter"), m_currentAdapter);
    const bool wasUp = m_networkUp;
    if (wasUp)
        stopNetwork();
    if (!m_currentAdapter.isEmpty() || wasUp)
        startNetwork();
    appendLog(QStringLiteral("Адаптер: %1")
              .arg(m_currentAdapter.isEmpty()
                       ? QStringLiteral("все интерфейсы (0.0.0.0)")
                       : m_currentAdapter));
}

void MainWindow::onOpenScheme()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Открыть схему перегона"),
        QString(), QStringLiteral("Схема перегона (*.json)"));
    if (path.isEmpty()) return;
    loadScheme(path, true);
}

// Единый конфигурационный файл: загрузка НА ЛЕТУ через меню «Файл»
// (тот же файл, что и при запуске с ключом --config). Применяются ВСЕ
// настройки: сеть (порты), схема перегона (внешняя по "scheme.path" или
// встроенная секция "scheme"), цепи, индикация, архив, оформление.
void MainWindow::onOpenConfig()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Загрузить конфигурацию"),
        QString(), QStringLiteral("Конфигурация АРМ-ШН (*.json)"));
    if (path.isEmpty()) return;
    loadConfigFromArg(path);
    appendLog(QStringLiteral("Конфигурация загружена: %1").arg(path));
}

void MainWindow::onUtrSelected(int module)
{
    m_details->selectModule(module);
    m_details->show();
    m_details->raise();
}

// Двойной щелчок по УТР — график канала (К/ОК, а если цепь не активна —
// первая активная). Отдельные «Графики АЦП» убраны: те же измерения
// доступны в графике канала.
void MainWindow::onUtrActivated(int module)
{
    const SchemeSettings &st = m_state->settings();
    int ch = utr::ChKOk;
    if (!st.channelActive(ch))
        for (int i = 0; i < utr::ChCount; ++i)
            if (st.channelActive(i)) { ch = i; break; }
    onChannelActivated(module, ch);
}

// Окно легенды обозначений: одно на приложение, открывается меню
// «Вид» или двойным щелчком по легенде на мнемосхеме
void MainWindow::onLegendActivated()
{
    if (!m_legendWin) {
        m_legendWin = new SchemeLegendWindow(this);
        connect(m_legendWin, &QObject::destroyed, this, [this]() {
            m_legendWin = nullptr;
        });
    }
    m_legendWin->show();
    m_legendWin->raise();
    m_legendWin->activateWindow();
}

// Щелчок по строке канала на мнемосхеме — окно графика канала.
// Для каждой пары УТР+канал — своё окно; повторный щелчок поднимает его.
void MainWindow::onChannelActivated(int module, int channel)
{
    const QPair<int, int> key(module, channel);
    auto *w = m_channelGraphs.value(key, nullptr);
    if (!w) {
        w = new ChannelGraphWindow(m_state, module, channel, this);
        w->setAttribute(Qt::WA_DeleteOnClose);
        connect(w, &QObject::destroyed, this, [this, key]() {
            m_channelGraphs.remove(key);
        });
        // «Диагностика УТР» в окне графика — панель диагностики
        connect(w, &ChannelGraphWindow::diagnosticsRequested,
                this, &MainWindow::onUtrSelected);
        m_channelGraphs.insert(key, w);
    }
    w->show();
    w->raise();
    w->activateWindow();
}

void MainWindow::onUtrChanged(int module)
{
    m_view->onUtrChanged(module);
}

void MainWindow::onStatsChanged()
{
    updateStatusBar();
}

void MainWindow::onEventMessage(const QString &msg)
{
    appendLog(msg);
}

void MainWindow::onArchiveEventMessage(const QString &msg)
{
    appendArchiveLog(msg);
}

void MainWindow::onClockTick()
{
    if (m_state->isPlaybackMode()) {
        const QDateTime dt = QDateTime::fromMSecsSinceEpoch(
            qint64(m_state->playback()->position()));
        m_clock->setText(dt.toString(QStringLiteral("dd.MM.yyyy HH:mm:ss")));
    } else {
        m_clock->setText(QDateTime::currentDateTime()
                         .toString(QStringLiteral("dd.MM.yyyy HH:mm:ss")));
    }
    // Статистика приёма UDP обновляется только при приходе дейтаграмм —
    // переносим её в состояние здесь, чтобы статусбар жил постоянно.
    m_state->setNetStats(m_udp->datagrams(), m_udp->badLines(),
                         m_udp->datagramsPerSec(), m_udp->linesPerSec());
    updateStatusBar();
}

void MainWindow::onPlaybackStarted()
{
    // Воспроизведение архива не останавливает ни сеть, ни запись —
    // они продолжаются непрерывно, пока приложение запущено.
    // Отображение переключается на записанные данные, события
    // воспроизведения направляются во второй экземпляр журнала.
    setModeBadge(false);
    showArchiveJournal(true);
    if (m_pbSwitchPending) {
        // Переключение файла уже записано (onPlaybackFileSwitched),
        // режим воспроизведения не прерывался — без повторного «начато»
        m_pbSwitchPending = false;
        return;
    }
    appendArchiveLog(QStringLiteral(
        "Воспроизведение архива начато: %1")
        .arg(QDir::toNativeSeparators(m_state->playback()->path())));
}

void MainWindow::onPlaybackEnded()
{
    m_pbSwitchPending = false;
    setModeBadge(true);
    // Вместе с архивом закрывается и его журнал (события воспроизведения)
    showArchiveJournal(false);
    appendArchiveLog(QStringLiteral("Выход в оперативный режим"));
}

// Бесшовное переключение на другой файл архива: режим воспроизведения
// НЕ прерывался (не было выхода в оперативный режим) — в журнал архива
// пишется только смена файла. Метка времени — архивное время нового
// файла (позиция уже у якоря первых данных).
void MainWindow::onPlaybackFileSwitched(const QString &path)
{
    m_pbSwitchPending = true;   // очередной started — продолжение, не старт
    appendArchiveLog(QStringLiteral("Файл архива переключён: %1")
                     .arg(QDir::toNativeSeparators(path)));
}

// --- тема оформления -------------------------------------------------------

void MainWindow::setLightTheme(bool light)
{
    QSettings().setValue(QStringLiteral("ui/light"), light);
    Theme::setLight(light);
    qApp->setPalette(Theme::appPalette(light));
    restyleUi();
    // Мнемосхема перекрашивается полной перестройкой сцены
    m_view->retheme();
    m_view->setArmOnline(m_networkUp);   // сохранить индикацию связи АРМ
    m_playback->retheme();
    for (auto it = m_channelGraphs.begin(); it != m_channelGraphs.end(); ++it)
        it.value()->retheme();
    if (m_legendWin) {
        // легенда перерисовывается цветами новой темы
        m_legendWin->update();
    }
    appendLog(light ? QStringLiteral("Тема оформления: светлая")
                    : QStringLiteral("Тема оформления: тёмная"));
}

void MainWindow::restyleUi()
{
    const bool light = Theme::isLight();
    if (m_toolbar) {
        // Нажатое состояние кнопок-переключателей видно по подсветке
        const QString accent = light ? QStringLiteral("#9fc2e8")
                                     : QStringLiteral("#3d6da0");
        m_toolbar->setStyleSheet(QStringLiteral(
            "QToolBar { background: %1; border: none; spacing: 4px; }"
            "QToolBar::separator { background: %2; width: 2px;"
            "  margin: 5px 4px; }"
            "QToolButton { background: %3; border: 1px solid %4;"
            "  border-radius: 4px; }"
            "QToolButton:hover { background: %5; }"
            "QToolButton:pressed { background: %5; }"
            "QToolButton:checked { background: %7; border: 1px solid %8; }"
            "QLabel { color: %6; }")
            .arg(light ? QStringLiteral("#e8ebef")
                       : QStringLiteral("#1a1f26"),
                 light ? QStringLiteral("#a8b3c0")
                       : QStringLiteral("#55627a"),
                 light ? QStringLiteral("#f4f6f9")
                       : QStringLiteral("#242e3b"),
                 light ? QStringLiteral("#b6c0cc")
                       : QStringLiteral("#3f4c5e"),
                 light ? QStringLiteral("#d9e0e8")
                       : QStringLiteral("#2c3646"),
                 Theme::Text.name(),
                 accent,
                 light ? QStringLiteral("#7fa8d0")
                       : QStringLiteral("#5580b8")));
        // Иконки перерисовываются в цветах новой темы
        if (m_btnZoomIn)  m_btnZoomIn->setIcon(tbicons::zoomInIcon());
        if (m_btnZoomOut) m_btnZoomOut->setIcon(tbicons::zoomOutIcon());
        if (m_btnZoomFit) m_btnZoomFit->setIcon(tbicons::homeIcon());
        if (m_btnHideBlocks) m_btnHideBlocks->setIcon(tbicons::hideBlocksIcon());
        if (m_btnDiag)    m_btnDiag->setIcon(tbicons::utrDiagIcon());
        if (m_btnJournal) m_btnJournal->setIcon(tbicons::journalIcon());
        if (m_btnArchive) m_btnArchive->setIcon(tbicons::archiveIcon());
    }
    if (m_log) {
        const QString logStyle = QStringLiteral(
            "QPlainTextEdit { background: %1; color: %2; "
            "font-family:'DejaVu Sans Mono'; font-size:12px; }")
            .arg(light ? QStringLiteral("#ffffff")
                       : QStringLiteral("#12161b"),
                 light ? QStringLiteral("#3a4654")
                       : QStringLiteral("#a8b4c2"));
        m_log->setStyleSheet(logStyle);
        if (m_archLog)
            m_archLog->setStyleSheet(logStyle);
    }
    if (m_clock)
        m_clock->setStyleSheet(
            QStringLiteral("color:%1;").arg(Theme::Fiber.name()));
    setModeBadge(!m_state->isPlaybackMode());
}

void MainWindow::setModeBadge(bool online)
{
    if (!m_modeBadge)
        return;
    m_modeBadge->setText(online ? QStringLiteral("ОНЛАЙН")
                                : QStringLiteral("АРХИВ"));
    m_modeBadge->setStyleSheet(
        QStringLiteral("color:%1; font-weight:bold;")
            .arg(online ? Theme::Ok.name() : Theme::Info.name()));
}

void MainWindow::appendLog(const QString &msg)
{
    const QString line = QStringLiteral("[%1] %2")
        .arg(QDateTime::currentDateTime()
             .toString(QStringLiteral("dd.MM.yyyy HH:mm:ss")), msg);
    // Строка журнала дублируется в файл дня (один день — один файл,
    // journal-ГГГГ-ММ-ДД.log в каталоге журнала) — независимо от того,
    // какой раздел журнала просматривает оператор
    m_journal.append(line);
    if (m_journalLive)
        m_log->appendPlainText(line);
    qInfo("%s", line.toUtf8().constData());
}

// --- навигация по журналу ----------------------------------------------------

// Каталог файлов журнала: конфигурационный файл ("journal": { "folder": ... })
// или по умолчанию — подкаталог journal рядом с архивом (все данные
// оператора — в одном месте)
QString MainWindow::journalFolderDefault() const
{
    if (!m_appCfg.journalFolder.isEmpty())
        return m_appCfg.journalFolder;
    QString root = m_appCfg.archiveFolder;
    if (root.isEmpty())
        root = QSettings().value(QStringLiteral("archive/root")).toString();
    if (root.isEmpty())
        root = QCoreApplication::applicationDirPath()
               + QStringLiteral("/archive");
    return root + QStringLiteral("/journal");
}

// «Общий» — последние 1000 записей по всем дням; новые продолжают
// добавляться в конец просмотра
void MainWindow::onJournalGeneral()
{
    const QStringList lines = m_journal.readLast(1000);
    m_log->clear();
    if (!lines.isEmpty())
        m_log->appendPlainText(lines.join(QLatin1Char('\n')));
    else
        m_log->appendPlainText(QStringLiteral(
            "(записей в журнале пока нет)"));
    m_journalLive = true;
    if (m_journalMode)
        m_journalMode->setText(lines.isEmpty()
            ? QStringLiteral("журнал пуст — файлы дня не найдены")
            : QStringLiteral("общий вид: последние 1000 записей "
                             "(по всем дням) — новые добавляются"));
    QScrollBar *sb = m_log->verticalScrollBar();
    if (sb) sb->setValue(sb->maximum());
}

// «За сегодня» — записи текущего дня (и прошлых запусков в этот день)
void MainWindow::onJournalToday()
{
    journalShowDay(QDate::currentDate(), true);
    if (m_journalMode)
        m_journalMode->setText(QStringLiteral(
            "сегодня: %1 — новые записи добавляются")
            .arg(m_journal.dayFilePath(QDate::currentDate())));
}

// «Перейти» — записи выбранной даты (просмотр; выбранная сегодня —
// как «За сегодня», с продолжением приёма новых строк)
void MainWindow::onJournalGo()
{
    if (!m_journalDate)
        return;
    const QDate day = m_journalDate->date();
    journalShowDay(day, day == QDate::currentDate());
    if (m_journalMode)
        m_journalMode->setText(day == QDate::currentDate()
            ? QStringLiteral("сегодня: %1 — новые записи добавляются")
                .arg(m_journal.dayFilePath(day))
            : QStringLiteral("%1 — просмотр (новые записи идут только "
                             "в файл дня)")
                .arg(day.toString(QStringLiteral("dd.MM.yyyy"))));
}

// Показать записи одного дня; live — добавлять новые строки по мере
// прихода событий (иначе — статичный просмотр)
void MainWindow::journalShowDay(const QDate &day, bool live)
{
    const QStringList lines = m_journal.readDay(day);
    m_log->clear();
    if (!lines.isEmpty()) {
        m_log->appendPlainText(lines.join(QLatin1Char('\n')));
    } else {
        m_log->appendPlainText(live
            ? QStringLiteral("(записей за сегодня пока нет)")
            : QStringLiteral("(записей за %1 нет — файла %2 не существует)")
                  .arg(day.toString(QStringLiteral("dd.MM.yyyy")),
                       m_journal.dayFilePath(day)));
    }
    m_journalLive = live;
    QScrollBar *sb = m_log->verticalScrollBar();
    if (sb) sb->setValue(sb->maximum());
}

// Второй экземпляр журнала — события воспроизведения архива.
// Метка времени — архивное время (позиция воспроизведения).
void MainWindow::appendArchiveLog(const QString &msg)
{
    const QDateTime dt = m_state && m_state->isPlaybackMode()
        ? QDateTime::fromMSecsSinceEpoch(
              qint64(m_state->playback()->position()))
        : QDateTime::currentDateTime();
    m_archLog->appendPlainText(QStringLiteral("[%1] %2")
        .arg(dt.toString(QStringLiteral("dd.MM.yyyy HH:mm:ss")), msg));
}

// Показ/скрытие журнала архива (автоматически — при начале
// воспроизведения)
void MainWindow::showArchiveJournal(bool show)
{
    if (!m_archLogDock)
        return;
    if (show) {
        m_archLogDock->show();
        m_archLogDock->raise();
    } else {
        m_archLogDock->hide();
    }
}

// Синхронизация кнопок-переключателей с текущей видимостью панелей
// (после восстановления компоновки при запуске)
void MainWindow::syncToolbarToggles()
{
    if (m_btnDiag)
        m_btnDiag->setChecked(m_details && !m_details->isHidden());
    if (m_btnJournal)
        m_btnJournal->setChecked(m_logDock && !m_logDock->isHidden());
    if (m_btnArchive)
        m_btnArchive->setChecked(m_playback && !m_playback->isHidden());
}

void MainWindow::updateStatusBar()
{
    const AppState::Stats st = m_state->stats();
    int total = 0;
    for (const SchemeObject &o : m_state->scheme().objects)
        total += o.utrs.size();
    if (m_networkUp) {
        m_statLbl->setText(QStringLiteral(
            "UDP: %1 пак/с | строк: %2/с | ошибок: %3 | УТР активно: %4/%5")
            .arg(st.dgPerSec, 0, 'f', 1)
            .arg(st.linesPerSec, 0, 'f', 1)
            .arg(st.badLines)
            .arg(st.activeUtrs)
            .arg(total));
    } else {
        m_statLbl->setText(QStringLiteral(
            "UDP: отключено | УТР активно: %1/%2")
            .arg(st.activeUtrs)
            .arg(total));
    }
    // Лампа записи + подпись текущего файла архива
    if (auto *lamp = dynamic_cast<RecLamp *>(m_recLamp))
        lamp->setActive(m_state->isRecording());
    m_recLbl->setText(m_state->isRecording()
        ? QStringLiteral("запись: %1").arg(m_state->currentArchiveFile())
        : !m_state->recordingFault().isEmpty()
              ? QStringLiteral("ЗАПИСЬ НЕ ИДЁТ: %1").arg(m_state->recordingFault())
              : QStringLiteral("запись остановлена"));
}

QImage MainWindow::renderSchemeToImage(const QSize &size)
{
    QImage img(size, QImage::Format_ARGB32);
    img.fill(Theme::Bg);
    QPainter pt(&img);
    m_view->scene()->render(&pt, QRectF(), m_view->scene()->sceneRect());
    return img;
}

// v1.0.5 (П3): управление видом схемы ДЛЯ СНИМКА (--render-*):
// те же переключатели, но без записи настроек и журнала — снимок
// не должен менять конфигурацию сеанса оператора
void MainWindow::setViewKindForRender(SchemeView::ViewKind kind)
{
    m_view->setViewKind(kind);
}

void MainWindow::setCompactForRender(bool on)
{
    m_view->setCompact(on);
}

void MainWindow::setRowsForRender(int rows)
{
    if (rows >= 0)
        m_view->setRows(rows);
}

void MainWindow::closeEvent(QCloseEvent *ev)
{
    QSettings s;
    s.setValue(QStringLiteral("window/geometry"), saveGeometry());
    // Компоновка панелей (журнал, диагностика, архив) — запоминается
    // и восстанавливается при следующем запуске
    s.setValue(QStringLiteral("window/state"), saveState());
    // Вид схемы (масштаб и центр просмотра) — тоже запоминается
    if (m_view)
        m_view->saveViewState();
    stopNetwork();
    m_state->setRecording(false);
    QMainWindow::closeEvent(ev);
}


// Строка состояния перегона: всё, что включает реле сигнализации, — крупно
// над схемой. Источник — живой приём (во время воспроизведения архива на
// схеме архив, а здесь — что происходит на перегоне сейчас).
void MainWindow::updateStatusBanner()
{
    if (!m_statusBanner || !m_state)
        return;
    const SchemeConfig &sc = m_state->scheme();
    QHash<int, QString> where;               // УТР → «УТР N (объект)»
    int total = 0, alive = 0;
    const quint64 now = m_state->liveNowMs();
    const int ttl = m_state->settings().ttlMs;
    for (const SchemeObject &o : sc.objects) {
        for (const UtrDesc &u : o.utrs) {
            ++total;
            where[u.module] = QStringLiteral("УТР %1 (%2)").arg(u.module).arg(o.name);
            const auto it = m_state->liveUtrs().constFind(u.module);
            if (it != m_state->liveUtrs().constEnd()
                && utr::utrAlive(it.value(), now, ttl))
                ++alive;
        }
    }
    // Ошибки — те же, что включают реле (последний такт контроля), плюс
    // то, чего реле показать не может: ошибки конфигурации и отсутствие
    // самого устройства
    QStringList errors;
    for (const QString &e : configErrors())
        errors << QStringLiteral("ОШИБКА КОНФИГУРАЦИИ: ") + e.toHtmlEscaped();
    if (m_relay->deviceMissing())
        errors << QStringLiteral("Реле MP709 недоступно — сигнализация не работает");
    if (!m_state->recordingFault().isEmpty())
        errors << QStringLiteral("Запись архива не идёт: ")
                      + m_state->recordingFault().toHtmlEscaped();
    if (m_relay->noScheme())
        errors << QStringLiteral("Схема перегона не загружена — контроль невозможен");
    for (const fiber::Link &l : m_relay->lastFiber().links) {
        if (l.state != fiber::LinkState::Broken)
            continue;
        errors << (l.armLink
            ? QStringLiteral("ОБРЫВ ВОЛС на линии АРМ: между %1 и %2")
                  .arg(where.value(l.moduleA), where.value(l.moduleB))
            : QStringLiteral("ОБРЫВ ВОЛС между %1 и %2")
                  .arg(where.value(l.moduleA), where.value(l.moduleB)));
    }
    for (int m : m_relay->missingUtrs())
        errors << QStringLiteral("%1: нет данных").arg(where.value(m));
    const bool waiting = m_relay->inWarmup() && alive < total;

    QString text, bg, fg, border;
    const bool light = Theme::isLight();
    if (!errors.isEmpty()) {
        text = QStringLiteral("&#9888; ") + errors.join(QStringLiteral(" &nbsp;•&nbsp; "));
        bg = light ? QStringLiteral("#fdecea") : QStringLiteral("#4a1c1c");
        fg = light ? QStringLiteral("#b71c1c") : QStringLiteral("#ffb4ab");
        border = QStringLiteral("#d32f2f");
    } else if (waiting || alive == 0) {
        text = QStringLiteral("Ожидание данных от УТР… на связи %1 из %2")
                   .arg(alive).arg(total);
        bg = light ? QStringLiteral("#eceff1") : QStringLiteral("#263238");
        fg = light ? QStringLiteral("#455a64") : QStringLiteral("#b0bec5");
        border = QStringLiteral("#90a4ae");
    } else {
        text = QStringLiteral("&#10004; Перегон в норме — УТР на связи: %1 из %2")
                   .arg(alive).arg(total);
        bg = light ? QStringLiteral("#e8f5e9") : QStringLiteral("#1b3a1f");
        fg = light ? QStringLiteral("#1b5e20") : QStringLiteral("#a5d6a7");
        border = QStringLiteral("#43a047");
    }
    if (m_state->isPlaybackMode())
        text += QStringLiteral(" <span style='font-weight:normal; font-size:14px'>"
                               "(сейчас на перегоне; на схеме — архив)</span>");
    const QString css = QStringLiteral(
        "QLabel { background:%1; color:%2; border-bottom:3px solid %3;"
        " font-size:20px; font-weight:bold; padding:8px 16px; }")
        .arg(bg, fg, border);
    if (m_statusBanner->styleSheet() != css)
        m_statusBanner->setStyleSheet(css);
    if (m_statusBanner->text() != text)
        m_statusBanner->setText(text);
}

QStringList MainWindow::configErrors() const
{
    QStringList out = m_appCfg.errors;
    if (!m_schemeLoadError.isEmpty())
        out << m_schemeLoadError;
    const QString al = m_state->scheme().armLinkError();
    if (!al.isEmpty())
        out << al;
    return out;
}
