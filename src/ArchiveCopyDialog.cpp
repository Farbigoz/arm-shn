#include "ArchiveCopyDialog.h"

#include <QEventLoop>

#include <QThread>
#include "Theme.h"

#include <QCalendarWidget>
#include <QToolButton>
#include <QTimeEdit>
#include <QVBoxLayout>
#include <QComboBox>
#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDateTimeEdit>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFileInfoList>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QStorageInfo>
#include <QVBoxLayout>

namespace {

// Файл часа, попавший в промежуток: [начало часа, конец часа)
// пересекается с [from, to). Файл называется ЧЧh.utrar / ЧЧh.umrec
// в каталоге дня ГГГГ-ММ-ДД.
bool hourInRange(const QDate &day, int hour, const QDateTime &from,
                 const QDateTime &to)
{
    const QDateTime hourStart(day, QTime(hour, 0));
    const QDateTime hourEnd = hourStart.addSecs(3600);
    return hourStart < to && hourEnd > from;
}

struct CopyItem {
    QString srcPath;   // файл-источник
    QString relPath;   // путь внутри экспорта (день/файл)
    qint64 size = 0;
};

// Файлы архива за период: .utrar (корень/день/ЧЧh.utrar),
// .umrec и .umrec.marks.json (корень/umrec/день/…), журнал
// (корень/journal/журнал-ГГГГ-ММ-ДД.log — дни периода).
QList<CopyItem> collectFiles(const QString &root, const QDateTime &from,
                              const QDateTime &to)
{
    QList<CopyItem> out;

    // Основной архив + захват .umrec (структура одинаковая: umrec/ —
    // вложенный каталог, файлы внутри добавляются с префиксом)
    const QList<QPair<QString, QString>> roots = {
        { QString(), QStringLiteral("utrar") },
        { QStringLiteral("umrec"), QStringLiteral("umrec") },
    };
    for (const auto &rr : roots) {
        const QDir dayDir(QDir(root).filePath(rr.first));
        const QStringList days = dayDir.entryList(
            QStringList(QStringLiteral("????-??-??")),
            QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QString &day : days) {
            const QDate d = QDate::fromString(day, QStringLiteral("yyyy-MM-dd"));
            if (!d.isValid())
                continue;
            const QDir hd(QDir(root).filePath(
                rr.first.isEmpty() ? day : rr.first + QLatin1Char('/') + day));
            const QFileInfoList files = hd.entryInfoList(
                QStringList() << QStringLiteral("??h.utrar")
                              << QStringLiteral("??h.umrec")
                              << QStringLiteral("??h.umrec.marks.json")
                              << QStringLiteral("*.umrec.marks.json"),
                QDir::Files, QDir::Name);
            for (const QFileInfo &fi : files) {
                const QString base = fi.fileName();
                bool ok = false;
                const int hour = base.left(2).toInt(&ok);
                if (!ok || hour < 0 || hour > 23)
                    continue;
                if (!hourInRange(d, hour, from, to))
                    continue;
                CopyItem it;
                it.srcPath = fi.absoluteFilePath();
                it.relPath = QStringLiteral("archive/%1/%2/%3")
                                 .arg(rr.second, day, base);
                it.size = fi.size();
                out.append(it);
            }
        }
    }

    // Архив unimon (v1.1.0): части корень/unimon/arm-shn_ГГГГ-ММ-ДД_чч-мм-сс.umrec
    // (часовые, местное время начала в имени) + файлы меток и индексы.
    // Часть берётся, если её час [начало, начало+1 ч) пересекает период
    {
        const QDir pd(QDir(root).filePath(QStringLiteral("unimon")));
        const QFileInfoList parts = pd.entryInfoList(
            QStringList(QStringLiteral("arm-shn_*.umrec")), QDir::Files, QDir::Name);
        for (const QFileInfo &fi : parts) {
            const QDateTime start = QDateTime::fromString(
                fi.fileName().mid(8, 19), QStringLiteral("yyyy-MM-dd_HH-mm-ss"));
            if (!start.isValid())
                continue;
            if (!(start < to && start.addSecs(3600) > from))
                continue;
            for (const QString &suffix : { QString(), QStringLiteral(".marks.json"),
                                           QStringLiteral(".umidx") }) {
                const QFileInfo f(fi.absoluteFilePath() + suffix);
                if (!f.exists())
                    continue;
                CopyItem it;
                it.srcPath = f.absoluteFilePath();
                it.relPath = QStringLiteral("archive/unimon/%1").arg(f.fileName());
                it.size = f.size();
                out.append(it);
            }
        }
    }

    // Журнал событий: файлы «журнал-ГГГГ-ММ-ДД.log» в корень/journal,
    // дни внутри периода (±1 день: запись часа у границ относится
    // к соседнему файлу дня)
    const QDir journalDir(QDir(root).filePath(QStringLiteral("journal")));
    if (journalDir.exists()) {
        const QFileInfoList files = journalDir.entryInfoList(
            QStringList() << QStringLiteral("journal-????-??-??.log")
                          << QStringLiteral("????-??-??.log"),
            QDir::Files, QDir::Name);
        for (const QFileInfo &fi : files) {
            QString dayStr = fi.fileName();
            dayStr.remove(QStringLiteral("journal-"));
            dayStr.chop(4);   // .log
            const QDate d = QDate::fromString(dayStr,
                                              QStringLiteral("yyyy-MM-dd"));
            if (!d.isValid())
                continue;
            const QDate fromD = from.date().addDays(-1);
            const QDate toD = to.date().addDays(1);
            if (d < fromD || d > toD)
                continue;
            CopyItem it;
            it.srcPath = fi.absoluteFilePath();
            it.relPath = QStringLiteral("archive/journal/%1")
                             .arg(fi.fileName());
            it.size = fi.size();
            out.append(it);
        }
    }

    // Примечание: файл часа с записями ЗА пределами периода копируется
    // целиком — вырезка изнутри двоичной записи не делается (разбор
    // архива в АРМ-ШН и unimon работает с целыми часами).
    return out;
}

} // namespace

// Раунд 38: выпадающий календарь с ВЫБОРОМ ВРЕМЕНИ — собственный
// popup: QCalendarWidget + строка «Время: [ЧЧ][:][ММ]» под календарём.
// Срабатывает по щелчку стрелки поля (кнопка календаря) — штатный
// calendarPopup заменён: setCalendarPopup(false), наша кнопка + popup.
void ArchiveCopyDialog::setupDateTimePopup(QDateTimeEdit *host)
{
    host->setCalendarPopup(false);   // popup свой — с полем времени
    auto *btn = new QToolButton(host);
    btn->setText(QStringLiteral("▾"));
    btn->setFixedWidth(26);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setToolTip(QStringLiteral("Календарь и время"));
    // кнопка встроена в поле: правый край
    btn->move(host->width() - btn->width() - 2, 2);
    auto *pop = new QWidget(host, Qt::Popup);
    pop->setAttribute(Qt::WA_StyledBackground, true);
    auto *pl = new QVBoxLayout(pop);
    pl->setContentsMargins(8, 8, 8, 8);
    auto *cal = new QCalendarWidget(pop);
    cal->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
    pl->addWidget(cal);
    auto *row = new QWidget(pop);
    auto *rl = new QHBoxLayout(row);
    rl->setContentsMargins(0, 6, 0, 0);
    auto *lt = new QLabel(QStringLiteral("Время (час):"), row);
    // Раунд 39: выбор времени — С ШАГОМ В ЧАС (архивы часовые):
    // только часы, стрелки листают по 60 минут
    auto *te = new QTimeEdit(row);
    te->setDisplayFormat(QStringLiteral("hh:00"));
    te->setButtonSymbols(QAbstractSpinBox::UpDownArrows);
    // одно нажатие стрелки = ±1 час (контент минут всегда :00)
    const QTime t0(0, 0, 0), t23(23, 0, 0);
    te->setMinimumTime(t0);
    te->setMaximumTime(t23);
    te->setTime(QTime(QTime::currentTime().hour(), 0, 0));
    auto *ok = new QPushButton(QStringLiteral("Выбрать"), row);
    ok->setDefault(true);
    rl->addWidget(lt);
    rl->addWidget(te);
    rl->addStretch(1);
    rl->addWidget(ok);
    pl->addWidget(row);

    // открытие: время поля — в спин, календарь — на дату поля
    QObject::connect(btn, &QToolButton::clicked, host, [=]() {
        te->setTime(QTime(host->time().hour(), 0, 0));
        cal->setSelectedDate(host->date());
        cal->showSelectedDate();
        // Раунд 43 (П4): popup позиционируется по ФАКТИЧЕСКОМУ
        // размеру (adjustSize до show; прежний contentsRect() до
        // компоновки был пуст — popup «наезжал» на соседнее поле
        // даты). Ширина ограничена полем host, popup — ПОД ним,
        // левый край выровнен с полем
        pop->adjustSize();
        const QPoint hostG = host->mapToGlobal(QPoint(0, 0));
        const int pw = qMin<int>(pop->width(), host->width());
        pop->setFixedWidth(pw);
        pop->move(hostG.x(), hostG.y() + host->height() + 2);
        pop->show();
        // поле времени — в границах popup (не шире календаря)
        te->setFixedWidth(qMin<int>(te->sizeHint().width(), pw - 140));
        ok->setFixedWidth(qMin<int>(ok->sizeHint().width(), 90));
    });
    // «Выбрать»: дата из календаря + час из спина (минуты 00) — в поле
    QObject::connect(ok, &QPushButton::clicked, host, [=]() {
        host->setDate(cal->selectedDate());
        host->setTime(QTime(te->time().hour(), 0, 0));
        pop->hide();
    });
    // щелчок мимо popup — закрыть (штатное поведение Qt::Popup)
}

ArchiveCopyDialog::ArchiveCopyDialog(const QString &archiveRoot,
                                       QWidget *parent)
    : QDialog(parent)
    , m_root(archiveRoot)
{
    setWindowTitle(QStringLiteral("Копирование архива на USB-накопитель"));
    setMinimumWidth(560);

    auto *lay = new QVBoxLayout(this);

    // --- Носитель ------------------------------------------------------------
    auto *devBox = new QGroupBox(QStringLiteral("USB-накопитель"), this);
    auto *devLay = new QGridLayout(devBox);
    m_devices = new QComboBox(devBox);
    devLay->addWidget(new QLabel(QStringLiteral("Устройство:"), devBox), 0, 0);
    devLay->addWidget(m_devices, 0, 1);
    auto *btnRefresh = new QPushButton(QStringLiteral("Обновить"), devBox);
    devLay->addWidget(btnRefresh, 0, 2);   // в ряд с выбором устройства
    lay->addWidget(devBox);
    connect(btnRefresh, &QPushButton::clicked,
            this, &ArchiveCopyDialog::refreshDevices);

    // --- Промежуток ------------------------------------------------------------
    auto *rangeBox = new QGroupBox(
        QStringLiteral("Промежуток (дата и время)"), this);
    auto *rangeLay = new QGridLayout(rangeBox);
    m_from = new QDateTimeEdit(rangeBox);
    m_to = new QDateTimeEdit(rangeBox);
    for (QDateTimeEdit *e : { m_from, m_to }) {
        // Раунд 39: время — с ШАГОМ В ЧАС (архивы часовые):
        // поле показывает «чч:00», стрелки листают по 1 часу
        e->setDisplayFormat(QStringLiteral("dd.MM.yyyy  hh:00"));
        e->setCalendarPopup(true);
        e->setTimeSpec(Qt::LocalTime);
        // Раунд 38: в выпадающем календаре — и выбор ВРЕМЕНИ.
        // Штатный popup QDateTimeEdit показывает только календарь;
        // собственный popup (календарь + поле часа) — ниже,
        // в setupDateTimePopup(): срабатывает по щелчку на поле.
        setupDateTimePopup(e);
    }
    // По умолчанию — последние сутки, до текущего ЧАСА (Раунд 39:
    // границы периода — целые часы, архивы часовые)
    const QDateTime now = QDateTime::currentDateTime();
    const QTime hourFloor(now.time().hour(), 0, 0);
    const QDateTime nowH(now.date(), hourFloor);
    m_from->setDateTime(nowH.addDays(-1));
    m_to->setDateTime(nowH);
    rangeLay->addWidget(new QLabel(QStringLiteral("от:"), rangeBox), 0, 0);
    rangeLay->addWidget(m_from, 0, 1);
    rangeLay->addWidget(new QLabel(QStringLiteral("до:"), rangeBox), 0, 2);
    rangeLay->addWidget(m_to, 0, 3);
    lay->addWidget(rangeBox);

    // --- Что скопируется -------------------------------------------------------
    m_summary = new QLabel(this);
    m_summary->setWordWrap(true);
    lay->addWidget(m_summary);

    // --- Копирование -----------------------------------------------------------
    m_bar = new QProgressBar(this);
    m_bar->setRange(0, 100);
    m_bar->setValue(0);
    lay->addWidget(m_bar);
    m_progress = new QLabel(this);
    lay->addWidget(m_progress);

    // Кнопки: «Закрыть» СЛЕВА, «Копировать на носитель» справа
    // (Раунд 37 — замечание оператора: кнопка закрытия слева)
    auto *btnBox = new QWidget(this);
    auto *btnLay = new QHBoxLayout(btnBox);
    auto *btnClose = new QPushButton(QStringLiteral("Закрыть"), btnBox);
    btnLay->addWidget(btnClose);
    btnLay->addStretch(1);
    m_copyBtn = new QPushButton(
        QStringLiteral("Копировать на носитель"), btnBox);
    m_copyBtn->setDefault(true);
    btnLay->addWidget(m_copyBtn);
    lay->addWidget(btnBox);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_copyBtn, &QPushButton::clicked,
            this, &ArchiveCopyDialog::runCopy);
    connect(m_from, &QDateTimeEdit::dateTimeChanged,
            this, &ArchiveCopyDialog::updateFileList);
    connect(m_to, &QDateTimeEdit::dateTimeChanged,
            this, &ArchiveCopyDialog::updateFileList);

    refreshDevices();
}

void ArchiveCopyDialog::refreshDevices()
{
    m_devices->clear();

    // Съёмные носители с точкой монтирования (USB-флешки).
    // Раунд 39: в списке — ТОЛЬКО подключенные USB-носители: системные
    // разделы (загрузочные vfat: /boot, /boot/efi — как у АРМ) не
    // показываются. Фильтр: блочные устройства /dev/sdX*/mmcblk*/usb*
    // ИЛИ vfat/exfat/ntfs ВНЕ системных точек монтирования.
    const QList<QStorageInfo> vols = QStorageInfo::mountedVolumes();
    // системные точки — не носители для копирования
    auto isSystemMount = [](const QString &root) {
        return root == QStringLiteral("/")
            || root == QStringLiteral("/boot")
            || root == QStringLiteral("/boot/efi")
            || root == QStringLiteral("/boot/firmware")
            || root.startsWith(QStringLiteral("/run/"))
            || root.startsWith(QStringLiteral("/tmp/"))
            || root.startsWith(QStringLiteral("/proc/"))
            || root.startsWith(QStringLiteral("/sys/"))
            || root.startsWith(QStringLiteral("/var/lib/"));
    };
    int added = 0;
    for (const QStorageInfo &v : vols) {
        if (!v.isValid() || v.isReadOnly()
            || v.rootPath().isEmpty() || !v.isReady())
            continue;
        const QString root = v.rootPath();
        if (isSystemMount(root))
            continue;   // Раунд 39: /boot/efi и пр. — не USB-носитель
        const QString dev = QString::fromLatin1(v.device());
        const QString fs = QString::fromLatin1(v.fileSystemType());
        const bool looksUsb = dev.startsWith(QStringLiteral("/dev/sd"))
                              || dev.contains(QStringLiteral("usb"))
                              || dev.contains(QStringLiteral("mmcblk"))
                              || fs == QStringLiteral("vfat")
                              || fs == QStringLiteral("exfat")
                              || fs == QStringLiteral("ntfs")
                              || fs == QStringLiteral("fuse.msdosfs");
        if (!looksUsb)
            continue;
        {
            const QString label = QStringLiteral("%1 — %2 (%3 МБ своб.)")
                .arg(v.displayName().isEmpty()
                     ? QStringLiteral("USB-накопитель") : v.displayName())
                .arg(v.rootPath())
                .arg(QString::number(v.bytesAvailable() / (1000 * 1000)));
            m_devices->addItem(label, v.rootPath());
            ++added;
        }
    }
    if (added == 0)
        m_devices->addItem(
            QStringLiteral("съёмный носитель не найден — подключите "
                           "флешку и нажмите «Обновить»"),
            QString());
    updateFileList();
}

void ArchiveCopyDialog::updateFileList()
{
    const QDateTime from = m_from->dateTime();
    const QDateTime to = m_to->dateTime();

    if (to < from) {
        m_summary->setText(QStringLiteral(
            "Промежуток пуст: «до» раньше «от»"));
        m_copyBtn->setEnabled(false);
        return;
    }

    const QList<CopyItem> items = collectFiles(m_root, from, to);
    m_selectedFiles = items.size();
    qint64 total = 0;
    for (const CopyItem &it : items)
        total += it.size;

    QString target = currentTargetDir();
    QString space;
    if (!target.isEmpty()) {
        const QStorageInfo si(target);
        if (si.isValid() && si.isReady()) {
            space = QStringLiteral("; на носителе свободно %1 МБ")
                        .arg(si.bytesAvailable() / (1000 * 1000));
        }
    } else {
        target = QStringLiteral("не выбран");
    }

    m_summary->setText(QStringLiteral(
        "За период %1 — %2:\n"
        "файлов: %3 (запись архива, захват .umrec с метками, журнал),\n"
        "объём: %4 МБ, носитель: %5%6.")
        .arg(from.toString(QStringLiteral("dd.MM.yyyy hh:mm")),
             to.toString(QStringLiteral("dd.MM.yyyy hh:mm")))
        .arg(items.size())
        .arg(total / (1000 * 1000))
        .arg(target, space));
    m_copyBtn->setEnabled(!items.isEmpty() && !currentTargetDir().isEmpty());
}

QString ArchiveCopyDialog::currentTargetDir() const
{
    if (m_devices->count() <= 0)
        return QString();
    const QVariant v = m_devices->currentData();
    return v.toString();   // пустой — «не найдено»
}

// Копирование файла блоками во временный «.part» и переименование:
// оборванное копирование не оставляет на носителе файл «как целый»
static bool copyFileChunked(const QString &src, const QString &dst)
{
    QFile in(src);
    if (!in.open(QIODevice::ReadOnly))
        return false;
    const QString tmp = dst + QStringLiteral(".part");
    QFile::remove(tmp);
    QFile out(tmp);
    if (!out.open(QIODevice::WriteOnly))
        return false;
    QByteArray buf;
    while (!in.atEnd()) {
        buf = in.read(1 << 20);
        if (buf.isEmpty() && in.error() != QFileDevice::NoError)
            break;
        if (out.write(buf) != buf.size()) {
            out.close();
            QFile::remove(tmp);
            return false;
        }
    }
    const bool ok = in.error() == QFileDevice::NoError && out.flush();
    out.close();
    if (!ok) {
        QFile::remove(tmp);
        return false;
    }
    QFile::remove(dst);
    return QFile::rename(tmp, dst);
}

void ArchiveCopyDialog::reject()
{
    if (m_copying)
        return;   // идёт копирование — дождаться конца
    QDialog::reject();
}

void ArchiveCopyDialog::runCopy()
{
    const QString target = currentTargetDir();
    if (target.isEmpty()) {
        if (!m_silent)
            QMessageBox::warning(this, QStringLiteral("Копирование"),
                QStringLiteral("Сначала выберите USB-накопитель или каталог."));
        return;
    }

    const QDateTime from = m_from->dateTime();
    const QDateTime to = m_to->dateTime();
    const QList<CopyItem> items = collectFiles(m_root, from, to);
    if (items.isEmpty()) {
        if (!m_silent)
            QMessageBox::information(this, QStringLiteral("Копирование"),
                QStringLiteral("За выбранный период файлов архива нет."));
        return;
    }

    // Экспорт — в КОРЕНЬ носителя, в папку utr/archive_<дата копирования>
    // (Раунды 37–38: без ручного выбора каталога; повторное копирование
    // в тот же день — та же папка, без перезаписи имеющихся файлов)
    const QString dayStamp = QDateTime::currentDateTime().toString(
        QStringLiteral("yyyy-MM-dd"));
    const QDir exportRoot(QDir(target).filePath(
        QStringLiteral("utr/archive_%1").arg(dayStamp)));
    if (!exportRoot.mkpath(QStringLiteral("."))) {
        if (!m_silent)
            QMessageBox::critical(this, QStringLiteral("Копирование"),
                QStringLiteral("Не удалось создать каталог %1.")
                    .arg(exportRoot.absolutePath()));
        return;
    }

    qint64 totalBytes = 0, doneBytes = 0;
    int copied = 0, skipped = 0;
    QStringList errors;
    for (const CopyItem &it : items)
        totalBytes += it.size;

    emit statusMessage(QStringLiteral(
        "Копирование архива на %1: период %2 — %3, файлов %4…")
        .arg(target)
        .arg(from.toString(QStringLiteral("dd.MM.yyyy hh:mm")))
        .arg(to.toString(QStringLiteral("dd.MM.yyyy hh:mm")))
        .arg(items.size()));

    // Копирование — в ФОНОВОМ потоке: файлы частей до 1 ГБ на медленную
    // флешку копируются минутами, а GUI-поток в это время обслуживает
    // приём телеметрии, запись архива и реле. Здесь — локальный цикл
    // событий до конца копирования (диалог закрыть нельзя, см. reject)
    m_copying = true;
    m_copyBtn->setEnabled(false);
    QThread *worker = QThread::create([this, items, exportRoot, &copied,
                                       &skipped, &errors, &doneBytes]() {
        for (int i = 0; i < items.size(); ++i) {
            const CopyItem &it = items[i];
            const QString dst = QDir(exportRoot).filePath(it.relPath);
            QDir().mkpath(QFileInfo(dst).absolutePath());
            // Уже скопированный тем же именем и размером — не трогаем.
            // Другой размер (часть, которая ещё писалась при прошлом
            // копировании) — перезаписываем
            const QFileInfo di(dst);
            if (di.exists() && di.size() == it.size) {
                ++skipped;
            } else if (copyFileChunked(it.srcPath, dst)) {
                ++copied;
            } else {
                errors << it.srcPath;
            }
            doneBytes += it.size;
            QMetaObject::invokeMethod(this, [this, i, n = items.size()]() {
                m_bar->setValue(int(100.0 * (i + 1) / n));
                m_progress->setText(QStringLiteral("Скопировано %1 из %2 файлов…")
                                    .arg(i + 1).arg(n));
            }, Qt::QueuedConnection);
        }
    });
    QEventLoop loop;
    connect(worker, &QThread::finished, &loop, &QEventLoop::quit);
    worker->start();
    loop.exec();
    worker->wait();
    delete worker;
    QCoreApplication::processEvents();   // последние строки прогресса
    m_copying = false;
    m_copyBtn->setEnabled(true);

    const QString done = QStringLiteral(
        "Копирование архива на %1 (период %2 — %3) завершено: "
        "скопировано %4 файлов (%5 МБ), пропущено уже имеющихся %6, "
        "ошибок %7.")
        .arg(target)
        .arg(from.toString(QStringLiteral("dd.MM.yyyy hh:mm")))
        .arg(to.toString(QStringLiteral("dd.MM.yyyy hh:mm")))
        .arg(copied).arg(doneBytes / (1000 * 1000)).arg(skipped)
        .arg(errors.size());
    emit statusMessage(done);
    m_progress->setText(done);
    m_summary->setText(done);

    if (!m_silent) {
        if (!errors.isEmpty())
            QMessageBox::warning(this, QStringLiteral("Копирование"),
                QStringLiteral("Часть файлов не скопирована:\n%1")
                    .arg(errors.join(QStringLiteral("\n"))));
        else
            QMessageBox::information(this, QStringLiteral("Копирование"),
                QStringLiteral("Готово: %1 файлов в %2.")
                    .arg(copied + skipped)
                    .arg(exportRoot.absolutePath()));
    }
}
