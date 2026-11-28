#include "JournalLog.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
// Qt6: QStringConverter для явного UTF-8 в QTextStream (setCodec удалён)
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QStringConverter>
#endif

JournalLog::JournalLog(const QString &folder)
    : m_folder(folder)
{
}

JournalLog::~JournalLog()
{
    closeFile();
}

void JournalLog::setFolder(const QString &folder)
{
    if (m_folder == folder)
        return;
    closeFile();
    m_folder = folder;
}

QString JournalLog::dayFilePath(const QDate &day) const
{
    if (m_folder.isEmpty() || !day.isValid())
        return QString();
    return m_folder + QStringLiteral("/journal-") + day.toString(QStringLiteral("yyyy-MM-dd"))
         + QStringLiteral(".log");
}

void JournalLog::closeFile()
{
    if (m_file) {
        m_file->close();
        delete m_file;
        m_file = nullptr;
    }
    m_openDate = QDate();
}

void JournalLog::append(const QString &line)
{
    if (m_folder.isEmpty())
        return;                       // каталог журнала не задан — только окно

    const QDate today = QDate::currentDate();
    if (!m_file || m_openDate != today) {
        // Первый запуск за день (или ротация в полночь): открыть файл дня
        closeFile();
        if (!QDir().mkpath(m_folder))
            return;
        m_file = new QFile(dayFilePath(today));
        if (!m_file->open(QIODevice::WriteOnly | QIODevice::Append)) {
            delete m_file;
            m_file = nullptr;
            return;
        }
        m_openDate = today;
    }
    QTextStream ts(m_file);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    ts.setEncoding(QStringConverter::Utf8);   // Qt6: UTF-8 (setCodec удалён)
#else
    ts.setCodec("UTF-8");                     // Qt5: умолчание — локаль, задаём явно
#endif
    ts << line << "\n";
    ts.flush();
}

QStringList JournalLog::readDay(const QDate &day) const
{
    QStringList out;
    if (!day.isValid())
        return out;
    QFile f(dayFilePath(day));
    if (!f.open(QIODevice::ReadOnly))
        return out;
    QTextStream ts(&f);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    ts.setEncoding(QStringConverter::Utf8);   // Qt6: UTF-8 (setCodec удалён)
#else
    ts.setCodec("UTF-8");                     // Qt5: умолчание — локаль, задаём явно
#endif
    while (!ts.atEnd())
        out << ts.readLine();
    f.close();
    return out;
}

QStringList JournalLog::readLast(int n) const
{
    QStringList out;
    if (m_folder.isEmpty() || n <= 0)
        return out;
    // Файлы дней: от сегодняшнего назад, пока не набрали n строк.
    // Просмотр ограничен (журнал хранится не дольше архива — по умолчанию
    // 90 дней; запас до года), иначе перебор дат уходил бы в бесконечность.
    const int kMaxLookbackDays = 366;
    QDate day = QDate::currentDate();
    for (int back = 0; day.isValid() && out.size() < n && back < kMaxLookbackDays;
         ++back, day = day.addDays(-1)) {
        const QString path = dayFilePath(day);
        if (!QFileInfo::exists(path))
            continue;
        QStringList dayLines = readDay(day);
        if (dayLines.isEmpty())
            continue;
        while (!dayLines.isEmpty() && out.size() < n)
            out.prepend(dayLines.takeLast());
    }
    return out;
}

bool JournalLog::hasDay(const QDate &day) const
{
    if (!day.isValid())
        return false;
    return QFileInfo::exists(dayFilePath(day));
}
