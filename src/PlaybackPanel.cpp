#include "PlaybackPanel.h"
#include "Theme.h"
#include "ToolbarIcons.h"

#include <QApplication>

#include <QCloseEvent>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDir>
#include <QFileDialog>
#include "ArchiveRecorder.h"

#include <algorithm>
#include <QMap>
#include <QFileInfo>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QToolButton>
#include <QToolTip>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

#include <cmath>

// ---------------------------------------------------------------------------
// PosSlider
// ---------------------------------------------------------------------------
PosSlider::PosSlider(Qt::Orientation orient, QWidget *parent)
    : QSlider(orient, parent)
{
    // Подсказка со временем — и при простом наведении, не только при drag
    setMouseTracking(true);
}

// Значение по точке: учёт полуширины рукоятки, чтобы точка щелчка
// совпадала с центром рукоятки после перехода.
int PosSlider::valueAtPos(const QPoint &pos) const
{
    if (maximum() <= minimum())
        return minimum();
    QStyleOptionSlider opt;
    initStyleOption(&opt);
    const QRect gr = style()->subControlRect(
        QStyle::CC_Slider, &opt, QStyle::SC_SliderGroove, this);
    const QRect sr = style()->subControlRect(
        QStyle::CC_Slider, &opt, QStyle::SC_SliderHandle, this);
    const int half = sr.width() / 2;
    const int span = gr.width() - sr.width();
    if (span <= 0)
        return minimum();
    const int x = qBound(gr.left() + half, pos.x(), gr.right() - half);
    const double rel = double(x - gr.left() - half) / double(span);
    return minimum() + int(std::lround(rel * (maximum() - minimum())));
}

void PosSlider::mousePressEvent(QMouseEvent *ev)
{
    // Щелчок по дорожке — точный переход в позицию щелчка (стандартное
    // поведение QSlider — «страничный шаг» к рукоятке). После перехода
    // рукоятка оказывается под курсором, и её сразу можно перетаскивать:
    // базовый обработчик захватывает рукоятку в новой позиции.
    if (ev->button() == Qt::LeftButton && maximum() > minimum()) {
        const int v = valueAtPos(ev->pos());
        if (v != value()) {
            setValue(v);
            emit sliderMoved(v);   // панель выполняет переход (seek)
        }
    }
    QSlider::mousePressEvent(ev);
}

void PosSlider::mouseMoveEvent(QMouseEvent *ev)
{
    QSlider::mouseMoveEvent(ev);
    // Подсказка со временем архива под курсором — при наведении
    // и при перетаскивании
    if (m_fmt && maximum() > minimum()) {
        const int v = valueAtPos(ev->pos());
        const QString text = m_fmt(v);
        if (!text.isEmpty()) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            QToolTip::showText(ev->globalPosition().toPoint(), text, this);
#else
            QToolTip::showText(ev->globalPos(), text, this);
#endif
        }
    }
}

// ---------------------------------------------------------------------------
// PlaybackPanel
// ---------------------------------------------------------------------------
PlaybackPanel::PlaybackPanel(AppState *state, QWidget *parent)
    : QDockWidget(QStringLiteral("Воспроизведение архива"), parent)
    , m_state(state)
{
    auto *host = new QWidget();
    auto *lay = new QVBoxLayout(host);
    lay->setContentsMargins(8, 8, 8, 8);
    lay->setSpacing(6);

    // Дерево файлов архива — главный элемент панели; минимальная высота
    // + прокрутка всего содержимого не дают ему «исчезнуть» в низком доке
    m_tree = new QTreeWidget(host);
    m_tree->setHeaderLabel(QStringLiteral("Архив (дата → часовой файл)"));
    m_tree->setMinimumHeight(170);
    connect(m_tree, &QTreeWidget::itemActivated,
            this, [this](QTreeWidgetItem *, int) { onTreeActivated(0); });
    lay->addWidget(m_tree, 1);

    auto *row1 = new QHBoxLayout();
    m_btnOpen = new QPushButton(QStringLiteral("Открыть файл…"), host);
    connect(m_btnOpen, &QPushButton::clicked, this, &PlaybackPanel::onOpenFile);
    row1->addWidget(m_btnOpen);
    row1->addStretch(1);
    lay->addLayout(row1);

    // Управление воспроизведением: [◀◀ файл] [⏮] [▶/⏸] [⏹] [▶▶ файл] [×N]
    // Все кнопки однотипные QToolButton с рисованными иконками;
    // воспроизведение и пауза — ОДНА кнопка (иконка меняется по состоянию).
    auto mkBtn = [host](const QIcon &icon, const QString &tip) {
        auto *b = new QToolButton(host);
        b->setIcon(icon);
        b->setToolTip(tip);
        b->setStatusTip(tip);
        b->setToolButtonStyle(Qt::ToolButtonIconOnly);
        b->setAutoRaise(false);
        b->setFixedSize(QSize(44, 30));
        return b;
    };
    m_btnPrevFile = mkBtn(tbicons::prevFileIcon(),
        QStringLiteral("Предыдущий часовой файл архива"));
    m_btnToStart = mkBtn(tbicons::toStartIcon(),
        QStringLiteral("В начало текущего файла"));
    m_btnPlayPause = mkBtn(tbicons::playIcon(),
        QStringLiteral("Воспроизвести (с текущей позиции)"));
    m_btnStop = mkBtn(tbicons::stopIcon(),
        QStringLiteral("Остановить и закрыть архив — возврат в режим «Онлайн»"));
    m_btnNextFile = mkBtn(tbicons::nextFileIcon(),
        QStringLiteral("Следующий часовой файл архива"));
    m_speed = new QComboBox(host);
    const double speeds[] = { 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 50.0 };
    for (double s : speeds)
        m_speed->addItem(QStringLiteral("×%1").arg(s), s);
    m_speed->setCurrentIndex(2);
    m_speed->setToolTip(QStringLiteral("Скорость воспроизведения"));
    connect(m_btnPrevFile, &QToolButton::clicked,
            this, &PlaybackPanel::onPrevFile);
    connect(m_btnToStart, &QToolButton::clicked, this, [this]() {
        if (m_state->playback()->isOpen())
            m_state->playback()->seekTo(0);
    });
    connect(m_btnPlayPause, &QToolButton::clicked,
            this, &PlaybackPanel::onPlayPause);
    connect(m_btnStop, &QToolButton::clicked, this, &PlaybackPanel::onStop);
    connect(m_btnNextFile, &QToolButton::clicked,
            this, &PlaybackPanel::onNextFile);
    connect(m_speed, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &PlaybackPanel::onSpeedChanged);
    auto *row2 = new QHBoxLayout();
    row2->setSpacing(4);
    row2->addWidget(m_btnPrevFile);
    row2->addWidget(m_btnToStart);
    row2->addWidget(m_btnPlayPause);
    row2->addWidget(m_btnStop);
    row2->addWidget(m_btnNextFile);
    row2->addWidget(m_speed);
    row2->addStretch(1);
    lay->addLayout(row2);

    // Ползунок позиции: щелчок по дорожке — переход, подсказка — время;
    // время архива — ОТДЕЛЬНОЙ строкой сразу под ним
    m_slider = new PosSlider(Qt::Horizontal, host);
    m_slider->setRange(0, 1000);
    m_slider->setToolTip(QStringLiteral(
        "Позиция в текущем файле: щелчок или перетаскивание — переход; "
        "в подсказке — время архива"));
    m_slider->setValueFormatter([this](int v) {
        return formatSliderValue(v);
    });
    // Раунд 47 (П1): перетаскивание ползунка — переход ТОЛЬКО на
    // отпускании. Прежний код дёргал seekTo на КАЖДОМ sliderMoved
    // (каждый пиксель тяги = перемотка архива, у .umrec — с полным
    // перечитыванием файла: «медленно переходит» + залп «Файл архива
    // переключён» в журнал). Щелчок по дорожке (PosSlider) выполняет
    // переход сразу — как и было.
    connect(m_slider, &QSlider::sliderPressed, this, [this]() {
        m_dragging = true;  // не дёргать ползунок, пока его тянет человек
    });
    connect(m_slider, &QSlider::sliderReleased, this, [this]() {
        m_dragging = false;
        onSliderMoved(m_slider->value());
    });
    lay->addWidget(m_slider);

    m_pos = new QLabel(host);
    m_pos->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    lay->addWidget(m_pos);

    m_range = new QLabel(QStringLiteral("файл не открыт"), host);
    m_range->setAlignment(Qt::AlignCenter);
    m_range->setWordWrap(true);
    lay->addWidget(m_range);

    auto *row3 = new QHBoxLayout();
    m_jumpTime = new QDateTimeEdit(QDateTime::currentDateTime(), host);
    m_jumpTime->setDisplayFormat(QStringLiteral("dd.MM.yyyy HH:mm:ss"));
    m_btnJump = new QPushButton(QStringLiteral("Перейти"), host);
    m_btnJump->setToolTip(QStringLiteral("Переход к заданному времени в архиве"));
    connect(m_btnJump, &QPushButton::clicked, this, &PlaybackPanel::onJump);
    row3->addWidget(m_jumpTime, 1);
    row3->addWidget(m_btnJump);
    lay->addLayout(row3);
    lay->addStretch(1);

    // Прокрутка содержимого: в низком доке (внизу окна) дерево файлов
    // остаётся видимым, остальное прокручивается
    m_scroll = new QScrollArea(this);
    m_scroll->setWidget(host);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    setWidget(m_scroll);

    auto *pb = m_state->playback();
    connect(pb, &PlaybackDriver::positionChanged,
            this, &PlaybackPanel::onPosition);
    connect(pb, &PlaybackDriver::started,
            this, &PlaybackPanel::onStarted);
    connect(pb, &PlaybackDriver::stopped,
            this, &PlaybackPanel::onStoppedByDriver);
    connect(pb, &PlaybackDriver::reachedEnd,
            this, &PlaybackPanel::onReachedEnd);
    // v1.0.4: фоновая подготовка больших файлов — прогресс и готовность
    connect(pb, &PlaybackDriver::busy, this, &PlaybackPanel::onBusy);
    connect(pb, &PlaybackDriver::ready, this, &PlaybackPanel::onReady);
    connect(pb, &PlaybackDriver::openFailed, this,
            &PlaybackPanel::onOpenFailed);

    // При каждом показе панели дерево обновляется: с прошлого раза
    // могли появиться новые часовые файлы (запись идёт непрерывно)
    connect(this, &QDockWidget::visibilityChanged, this, [this](bool vis) {
        if (vis)
            refreshTree();
    });

    refreshTree();
    updateButtons();
}

namespace {
// Файл архива для списка воспроизведения
struct ArchiveEntry {
    QString path;
    qint64  startMs = 0;
    bool    part = false;   // часть архива unimon (иначе часовой .utrar)
};

// Начало части архива unimon по имени arm-shn_ГГГГ-ММ-ДД_чч-мм-сс[_N].umrec
// (местное время начала части, docs/library.md «Имена частей»)
qint64 partStartFromName(const QString &fileName)
{
    const QString prefix = ArchiveRecorder::prefix() + QLatin1Char('_');
    if (!fileName.startsWith(prefix) || !fileName.endsWith(QStringLiteral(".umrec")))
        return -1;
    const QString stamp = fileName.mid(prefix.size(), 19);   // ГГГГ-ММ-ДД_чч-мм-сс
    const QDateTime dt = QDateTime::fromString(stamp,
                                               QStringLiteral("yyyy-MM-dd_HH-mm-ss"));
    return dt.isValid() ? dt.toMSecsSinceEpoch() : -1;
}

QList<ArchiveEntry> collectArchive(const QString &root, const QString &partsDir)
{
    QList<ArchiveEntry> out;
    // Прежний архив: <корень>/ГГГГ-ММ-ДД/ЧЧh.utrar
    for (const QString &day : ArchiveReader::listDayFolders(root)) {
        const QDate d = QDate::fromString(day, QStringLiteral("yyyy-MM-dd"));
        for (const QString &f : ArchiveReader::listHourFiles(QDir(root).filePath(day))) {
            ArchiveEntry e;
            e.path = QFileInfo(QDir(root).filePath(day + QLatin1Char('/') + f))
                         .absoluteFilePath();
            e.startMs = QDateTime(d, QTime(f.left(2).toInt(), 0)).toMSecsSinceEpoch();
            out << e;
        }
    }
    // Архив unimon: части в <корень>/unimon
    const QDir pd(partsDir);
    const QFileInfoList parts = pd.entryInfoList(
        QStringList(ArchiveRecorder::prefix() + QStringLiteral("_*.umrec")),
        QDir::Files, QDir::Name);
    for (const QFileInfo &fi : parts) {
        const qint64 start = partStartFromName(fi.fileName());
        if (start < 0 || fi.size() < 64)
            continue;
        ArchiveEntry e;
        e.path = fi.absoluteFilePath();
        e.startMs = start;
        e.part = true;
        out << e;
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const ArchiveEntry &a, const ArchiveEntry &b) {
                         return a.startMs < b.startMs;
                     });
    return out;
}
} // namespace

void PlaybackPanel::refreshTree()
{
    m_tree->clear();
    m_files.clear();
    m_fileStart.clear();
    m_curFile = -1;
    const QList<ArchiveEntry> entries =
        collectArchive(m_state->archiveRoot(), m_state->unimonArchiveFolder());
    QMap<QString, QTreeWidgetItem *> days;
    for (int i = 0; i < entries.size(); ++i) {
        const ArchiveEntry &e = entries.at(i);
        const QDateTime start = QDateTime::fromMSecsSinceEpoch(e.startMs);
        const QString day = start.toString(QStringLiteral("yyyy-MM-dd"));
        QTreeWidgetItem *dayItem = days.value(day, nullptr);
        if (!dayItem) {
            dayItem = new QTreeWidgetItem(m_tree);
            dayItem->setText(0, day);
            days.insert(day, dayItem);
        }
        // Конец: начало следующего файла (часть ещё пишется — «…»);
        // часовой .utrar — ровно час
        QString endText;
        if (!e.part)
            endText = start.addSecs(3600).toString(QStringLiteral("HH:mm"));
        else if (i + 1 < entries.size())
            endText = QDateTime::fromMSecsSinceEpoch(entries.at(i + 1).startMs)
                          .toString(QStringLiteral("HH:mm"));
        else
            endText = QStringLiteral("…");
        auto *fi = new QTreeWidgetItem(dayItem);
        fi->setText(0, QStringLiteral("%1–%2")
                           .arg(start.toString(QStringLiteral("HH:mm")), endText));
        fi->setData(0, Qt::UserRole, e.path);
        fi->setToolTip(0, QFileInfo(e.path).fileName());
        m_files.append(e.path);
        m_fileStart.append(e.startMs);
    }
    m_tree->expandAll();

    // Если файл уже открыт — восстановить его положение в списке
    auto *pb = m_state->playback();
    if (pb->isOpen()) {
        m_curFile = m_files.indexOf(
            QFileInfo(pb->path()).absoluteFilePath());
        syncTreeToCurrent();
    }
    updateButtons();
}

void PlaybackPanel::onTreeActivated(int)
{
    QTreeWidgetItem *it = m_tree->currentItem();
    if (!it || it->data(0, Qt::UserRole).isNull())
        return;
    openAndPlay(it->data(0, Qt::UserRole).toString());
}

void PlaybackPanel::onOpenFile()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Открыть файл архива / захвата"),
        m_state->archiveRoot(),
        QStringLiteral("Архив АРМ-ШН: части unimon и прежний .utrar (*.umrec *.utrar)"));
    if (path.isEmpty()) return;
    openAndPlay(path);
}

void PlaybackPanel::openAndPlay(const QString &path)
{
    auto *pb = m_state->playback();
    QString err;
    // Переключение на другой файл во время воспроизведения — БЕСШОВНОЕ:
    // PlaybackDriver::open закрывает прежний файл «тихо» (без выхода
    // в оперативный режим, без «моргания» индикации и журнала).
    if (!pb->open(path, &err)) {
        // Неудача при переключении: драйвер уже вернул оперативный режим
        // (сигнал stopped); здесь — только сообщение и сброс панели.
        m_pos->setText(err);
        m_range->setText(QStringLiteral("файл не открыт"));
        m_curFile = -1;
        updateButtons();
        return;
    }
    m_curFile = m_files.indexOf(QFileInfo(path).absoluteFilePath());
    // v1.0.4: границы файла известны после фоновой подготовки; до
    // готовности показываем «чтение файла…» (onReady/onPosition
    // заполнят диапазон и запустят воспроизведение)
    if (pb->isReady()) {
        fillRangeLabel();
        m_jumpTime->setDateTime(
            QDateTime::fromMSecsSinceEpoch(qint64(pb->minTime())));
        pb->play();
    } else {
        m_range->setText(QStringLiteral("чтение файла…"));
    }
    syncTreeToCurrent();
    updateButtons();
}

// v1.0.4: подпись диапазона открытого файла
void PlaybackPanel::fillRangeLabel()
{
    auto *pb = m_state->playback();
    const QDateTime t0 = QDateTime::fromMSecsSinceEpoch(qint64(pb->minTime()));
    const QDateTime t1 = QDateTime::fromMSecsSinceEpoch(qint64(pb->maxTime()));
    m_range->setText(QStringLiteral("записи: %1 — %2 (%3 мин) — файл %4 из %5")
                      .arg(t0.toString(QStringLiteral("dd.MM.yyyy HH:mm:ss")))
                      .arg(t1.toString(QStringLiteral("dd.MM.yyyy HH:mm:ss")))
                      .arg(pb->duration() / 60000)
                      .arg(m_curFile + 1)
                      .arg(m_files.size()));
}

// v1.0.4: фоновая подготовка (индексация/прогон) — прогресс под ползунком.
// v1.0.5 (П1, замечание оператора): курсор НЕ меняется — о подготовке
// сигнализирует только текст статуса и прогресс
void PlaybackPanel::onBusy(const QString &stage, double fraction)
{
    if (stage.isEmpty()) {
        m_pos->setText(QString());
        return;
    }
    m_pos->setText(QStringLiteral("%1… %2%")
                       .arg(stage)
                       .arg(int(fraction * 100)));
}

// v1.0.4: файл готов — границы, время перехода, автозапуск,
// отложенный переход «Перейти» (файл был не готов в момент клика)
void PlaybackPanel::onReady(const QString &path)
{
    Q_UNUSED(path);
    fillRangeLabel();
    m_jumpTime->setDateTime(
        QDateTime::fromMSecsSinceEpoch(qint64(m_state->playback()->minTime())));
    if (m_pendingJumpMs >= 0) {
        // Отложенный «Перейти»: цель задана ДО готовности файла —
        // применяем её (seekTo ограничит фактическими данными файла)
        m_state->playback()->seekTo(quint64(m_pendingJumpMs));
        m_pendingJumpMs = -1;
    }
    updateButtons();
    // Автозапуск после открытия (как раньше openAndPlay → play())
    if (!m_state->playback()->isPlaying())
        m_state->playback()->play();
    updateButtons();
}

// v1.0.4: фоновое открытие не удалось
void PlaybackPanel::onOpenFailed(const QString &path, const QString &error)
{
    Q_UNUSED(path);
    m_pendingJumpMs = -1;
    m_pos->setText(error);
    m_range->setText(QStringLiteral("файл не открыт"));
    m_curFile = -1;
    updateButtons();
}

// Одна кнопка «воспроизведение/пауза»: состояние видно по иконке
void PlaybackPanel::onPlayPause()
{
    auto *pb = m_state->playback();
    if (!pb->isOpen())
        return;
    if (pb->isPlaying())
        pb->pause();
    else
        pb->play();
    updateButtons();
}

void PlaybackPanel::onStop()
{
    m_state->playback()->close();   // → stopped → MainWindow вернёт «Онлайн»
    emit playbackEnded();
    resetLabels();
    m_pos->setText(QStringLiteral("воспроизведение остановлено"));
}

void PlaybackPanel::onPrevFile() { advanceFile(-1); }
void PlaybackPanel::onNextFile() { advanceFile(+1); }

void PlaybackPanel::advanceFile(int delta)
{
    const int idx = m_curFile + delta;
    if (idx < 0 || idx >= m_files.size())
        return;
    // И вперёд, и назад — БЕСШОВНОЕ переключение: тихое закрытие
    // предыдущего файла, без выхода в оперативный режим.
    openAndPlay(m_files[idx]);
}

void PlaybackPanel::onSliderMoved(int value)
{
    auto *pb = m_state->playback();
    // v1.0.4: до готовности файла (индексация/прогон) ползунок неактивен
    if (!pb->isOpen() || !pb->isReady() || pb->duration() == 0) return;
    const quint64 wall = pb->minTime()
                       + quint64(qint64(value) * qint64(pb->duration()) / 1000);
    pb->seekTo(wall);
}

// Время архива для подсказки ползунка (значение 0…1000)
QString PlaybackPanel::formatSliderValue(int value) const
{
    auto *pb = m_state->playback();
    if (!pb->isOpen() || pb->duration() == 0)
        return QString();
    const quint64 wall = pb->minTime()
                       + quint64(qint64(value) * qint64(pb->duration()) / 1000);
    return QDateTime::fromMSecsSinceEpoch(qint64(wall))
        .toString(QStringLiteral("dd.MM.yyyy HH:mm:ss"));
}

void PlaybackPanel::onSpeedChanged(int idx)
{
    const double s = m_speed->itemData(idx).toDouble();
    m_state->playback()->setSpeed(s);
}

// Индекс файла архива для заданного времени: файл, в интервал которого
// [начало, начало следующего) попадает время; время раньше всех — первый.
int PlaybackPanel::fileIndexForTime(qint64 wallMs) const
{
    if (m_fileStart.isEmpty())
        return -1;
    int best = 0;
    for (int i = 0; i < m_fileStart.size(); ++i)
        if (m_fileStart.at(i) <= wallMs)
            best = i;                          // последний начавшийся раньше
    return best;
}

void PlaybackPanel::onJump()
{
    auto *pb = m_state->playback();
    const QDateTime dt = m_jumpTime->dateTime();
    const qint64 target = dt.toMSecsSinceEpoch();
    const QString targetText =
        dt.toString(QStringLiteral("dd.MM.yyyy HH:mm:ss"));

    // 1) Время внутри открытого файла — просто переход. v1.0.4: если
    // файл ещё готовится (диапазон неизвестен) — цель откладывается
    // до onReady; известный диапазон — переход сразу
    if (pb->isOpen() && pb->isReady()
        && target >= qint64(pb->minTime())
        && target <= qint64(pb->maxTime())) {
        pb->seekTo(quint64(target));
        m_pos->setText(QStringLiteral("переход: %1").arg(targetText));
        return;
    }
    if (pb->isOpen() && !pb->isReady()) {
        m_pendingJumpMs = target;
        m_pos->setText(QStringLiteral(
            "переход: %1 — файл готовится…").arg(targetText));
        return;
    }

    // 2) Нужен другой часовой файл (или архив ещё не открыт)
    if (m_files.isEmpty()) {
        m_pos->setText(QStringLiteral("архив пуст — файлов нет"));
        return;
    }
    const int idx = fileIndexForTime(target);
    if (idx < 0) {
        m_pos->setText(QStringLiteral(
            "не найден файл архива для %1").arg(targetText));
        return;
    }
    if (!(pb->isOpen() && idx == m_curFile)) {
        // Смена файла — БЕСШОВНАЯ (тихое закрытие предыдущего).
        // Введённое время сохраняем — openAndPlay выставляет своё
        const QDateTime keep = m_jumpTime->dateTime();
        openAndPlay(m_files.at(idx));
        m_jumpTime->setDateTime(keep);
    }
    // v1.0.4: файл готовится асинхронно — seek по готовности
    // (onReady применит отложенную цель)
    if (pb->isReady()) {
        pb->seekTo(quint64(target));
    } else {
        m_pendingJumpMs = target;
        m_pos->setText(QStringLiteral(
            "переход: %1 — файл готовится…").arg(targetText));
        return;
    }
    m_pos->setText(QStringLiteral("переход: %1 — файл %2")
        .arg(targetText,
             QDir::toNativeSeparators(
                 QFileInfo(m_files.at(idx)).fileName())));
}

void PlaybackPanel::onPosition(quint64 wallMs)
{
    auto *pb = m_state->playback();
    m_pos->setText(QStringLiteral("%1 (×%2)")
        .arg(QDateTime::fromMSecsSinceEpoch(qint64(wallMs))
             .toString(QStringLiteral("dd.MM.yyyy HH:mm:ss")))
        .arg(pb->speed()));
    if (!m_dragging && pb->duration() > 0) {
        // Позиция относительно начала файла (position() — абсолютное время)
        const qint64 rel = qint64(pb->position()) - qint64(pb->minTime());
        const qint64 dur = qint64(pb->duration());
        m_slider->setRange(0, 1000);
        m_slider->setValue(int(rel * 1000 / dur));
    }
}

void PlaybackPanel::onStarted()
{
    updateButtons();
}

void PlaybackPanel::onStoppedByDriver()
{
    updateButtons();
}

void PlaybackPanel::onReachedEnd()
{
    auto *pb = m_state->playback();
    if (!pb->isOpen())
        return;
    // Автоматический переход на следующий часовой файл — БЕСШОВНЫЙ
    // (тихое закрытие текущего, без выхода в оперативный режим)
    if (m_curFile >= 0 && m_curFile + 1 < m_files.size()) {
        const QString next = m_files[m_curFile + 1];
        m_pos->setText(QStringLiteral("конец файла — переход к %1")
                       .arg(QDir::toNativeSeparators(next)));
        openAndPlay(next);
        return;
    }
    // Следующего файла нет — полный выход в оперативный режим
    pb->close();                     // → stopped → MainWindow вернёт «Онлайн»
    emit playbackEnded();
    resetLabels();
    m_pos->setText(QStringLiteral(
        "достигнут конец архива — возврат в оперативный режим"));
}

void PlaybackPanel::closeEvent(QCloseEvent *ev)
{
    auto *pb = m_state->playback();
    if (pb->isOpen()) {
        pb->close();
        emit playbackEnded();
        resetLabels();
        m_pos->setText(QStringLiteral("архив закрыт — оперативный режим"));
    }
    QDockWidget::closeEvent(ev);
}

void PlaybackPanel::updateButtons()
{
    auto *pb = m_state->playback();
    // Единая кнопка «воспроизведение/пауза»: иконка и подсказка отражают
    // состояние, доступность — как у остальных кнопок
    const bool open = pb->isOpen() && pb->isReady();
    m_btnPlayPause->setIcon(pb->isPlaying() ? tbicons::pauseIcon()
                                            : tbicons::playIcon());
    m_btnPlayPause->setToolTip(pb->isPlaying()
        ? QStringLiteral("Пауза")
        : QStringLiteral("Воспроизвести (с текущей позиции)"));
    m_btnPlayPause->setStatusTip(m_btnPlayPause->toolTip());
    m_btnPlayPause->setEnabled(open);
    m_btnToStart->setEnabled(open);
    m_btnStop->setEnabled(open);
    m_btnPrevFile->setEnabled(m_curFile > 0);
    m_btnNextFile->setEnabled(m_curFile >= 0
                              && m_curFile + 1 < m_files.size());
}

void PlaybackPanel::resetLabels()
{
    m_range->setText(QStringLiteral("файл не открыт"));
    m_slider->setValue(0);
    m_curFile = -1;
    updateButtons();
}

void PlaybackPanel::syncTreeToCurrent()
{
    if (m_curFile < 0 || m_curFile >= m_files.size())
        return;
    const QString path = m_files[m_curFile];
    QTreeWidgetItemIterator it(m_tree);
    while (*it) {
        QTreeWidgetItem *item = *it;
        const bool cur = item->data(0, Qt::UserRole).toString() == path;
        QFont f = item->font(0);
        f.setBold(cur);
        item->setFont(0, f);
        if (cur) {
            m_tree->setCurrentItem(item);
            if (item->parent())
                m_tree->expandItem(item->parent());
        }
        ++it;
    }
}

void PlaybackPanel::retheme()
{
    // Иконки кнопок перерисовываются в цветах новой темы
    if (m_btnPrevFile)  m_btnPrevFile->setIcon(tbicons::prevFileIcon());
    if (m_btnToStart)   m_btnToStart->setIcon(tbicons::toStartIcon());
    if (m_btnStop)      m_btnStop->setIcon(tbicons::stopIcon());
    if (m_btnNextFile)  m_btnNextFile->setIcon(tbicons::nextFileIcon());
    if (m_btnPlayPause) m_btnPlayPause->setIcon(
        m_state->playback()->isPlaying() ? tbicons::pauseIcon()
                                         : tbicons::playIcon());
    updateButtons();
}
