#pragma once

// Диалог копирования архивов на USB-флеш-накопитель (Раунды 36–37):
// выбор подключённого съёмного носителя, выбор промежутка (даты
// И времени «от — до») и копирование файлов архива за период:
//   * часовые файлы .utrar основного архива + захваты .umrec
//     (с файлами меток .umrec.marks.json) + журналы журнала событий;
//   * копируются ЧАСОВЫЕ ФАЙЛЫ, чей интервал [начало часа, конец часа]
//     пересекается с выбранным промежутком — оператору для разбора
//     проще целый час, чем вырезка изнутри записи;
//   * копирование — в КОРЕНЬ носителя, в папку utr/<дата копирования>
//     (Раунд 37), с сохранением структуры (день/файл); уже
//     скопированное (тот же размер) не перезаписывается, файл другого
//     размера (часть ещё писалась) — перезаписывается;
//   * копирование — в фоновом потоке (приём и запись архива не стоят).
//
// Носители: перечисляются через QStorageInfo — блочные устройства
// /dev/sdX*/mmcblk*/usb* или типичные для флешек ФС (vfat/exfat/ntfs);
// кнопка «Обновить» перечитывает список.
//
// Отчёт — в журнал приложения (сигнал statusMessage) и в диалог:
// скопировано файлов/байт, пропущено, ошибки.

#include <QComboBox>
#include <QDialog>
#include <QDateTimeEdit>

class QDateEdit;
class QLabel;
class QProgressBar;
class QPushButton;

class ArchiveCopyDialog : public QDialog {
    Q_OBJECT
public:
    // root — корень архива АРМ-ШН (день/ЧЧh.utrar; umrec/день/ЧЧh.umrec).
    // При закрытии диалог копирует выбранные файлы на носитель.
    explicit ArchiveCopyDialog(const QString &archiveRoot, QWidget *parent = nullptr);

signals:
    // Строка в журнал событий/архива (ход копирования и итог)
    void statusMessage(const QString &msg);

protected:
    // Во время копирования диалог не закрывается (Esc, крестик)
    void reject() override;

private slots:
    void refreshDevices();
    void runCopy();

private:
    // Заполнить списки: устройства + путь для копирования
    void updateFileList();
    QString currentTargetDir() const;
    // Раунд 38: popup-календарь с полем времени (кнопка ▾ у поля)
    void setupDateTimePopup(QDateTimeEdit *host);

public:
    // --- Доступ автотеста test_round36 -------------------------------------
    // Установить промежуток и пересчитать выборку файлов
    void setFromTo(const QDateTime &from, const QDateTime &to)
    {
        m_from->setDateTime(from);
        m_to->setDateTime(to);
        updateFileList();
    }
    // Сколько файлов попадает в выбранный промежуток
    int selectedFileCount() const
    {
        return m_selectedFiles;
    }
    // Целевой носитель — добавить «флешку» в список и выбрать её
    // (визуальная проверка и автотест: каталог, монтируемый как том)
    void setTargetDir(const QString &dir)
    {
        m_devices->insertItem(0, QStringLiteral("Каталог: %1").arg(dir), dir);
        m_devices->setCurrentIndex(0);
        updateFileList();
    }
    // Запустить копирование (визуальная проверка без нажатия кнопки)
    void doCopy() { m_silent = true; runCopy(); }

    QString m_root;
    QComboBox *m_devices = nullptr;
    QDateTimeEdit *m_from = nullptr;
    QDateTimeEdit *m_to = nullptr;
    QLabel *m_summary = nullptr;
    QLabel *m_progress = nullptr;
    QProgressBar *m_bar = nullptr;
    QPushButton *m_copyBtn = nullptr;
    int m_selectedFiles = 0;  // файлов в выборке (для автотеста)
    // Автотест/визуальная проверка: без модальных итоговых окон
    bool m_silent = false;
    bool m_copying = false;   // идёт копирование (фоновый поток)
};
