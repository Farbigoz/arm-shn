// Автотест журнала событий в файлах «один день — один файл» (JournalLog):
//   1) каждая строка дописывается в файл текущего дня
//      journal-ГГГГ-ММ-ДД.log (имя — по текущей дате);
//   2) readDay возвращает записи дня;
//   3) readLast(n) — последние n записей ПО ВСЕМ дням, от старых к новым
//      (файлы перебираются от сегодняшнего назад);
//   4) пустой/несуществующий день — пусто, hasDay=false;
//   5) смена каталога (конфигурация) — записи идут в новый каталог.
//
// Требование оператора: «сделай логирование журнала в отдельный файл,
// содержащий информацию за один день; добавь кнопки навигации — Общий
// (последний 1000 записей), За сегодня, Перейти (к определённой дате)».
// Навигация MainWindow (кнопки) работает поверх этих функций чтения.

#include "JournalLog.h"

#include <QCoreApplication>
#include <QDate>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cstdio>

static bool writeDayFile(const QString &folder, const QDate &day,
                         const QStringList &lines)
{
    QDir().mkpath(folder);
    QFile f(folder + QStringLiteral("/journal-")
            + day.toString(QStringLiteral("yyyy-MM-dd"))
            + QStringLiteral(".log"));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Append))
        return false;
    for (const QString &s : lines)
        f.write((s + QStringLiteral("\n")).toUtf8());
    f.close();
    return true;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    QTemporaryDir tmp;
    const QString folder = tmp.path() + QStringLiteral("/journal");
    const QDate today = QDate::currentDate();
    const QDate yesterday = today.addDays(-1);
    const QDate longAgo = today.addDays(-10);

    int failures = 0;
    auto expect = [&](const char *what, bool cond) {
        if (!cond) {
            ++failures;
            qWarning("ОШИБКА: %s", what);
        } else {
            qInfo("ok: %s", what);
        }
    };

    // --- 1) Дописывание в файл текущего дня ----------------------
    JournalLog log(folder);
    log.append(QStringLiteral("[сегодня 10:00:00] строка 1"));
    log.append(QStringLiteral("[сегодня 10:00:01] строка 2"));
    {
        QFile f(log.dayFilePath(today));
        expect("файл дня создан journal-ГГГГ-ММ-ДД.log",
               f.exists() && f.open(QIODevice::ReadOnly));
        QStringList lines;
        while (!f.atEnd())
            lines << QString::fromUtf8(f.readLine()).trimmed();
        f.close();
        expect("обе строки дописаны в файл дня",
               lines.size() == 2 && lines.first().endsWith(QStringLiteral("строка 1"))
                               && lines.last().endsWith(QStringLiteral("строка 2")));
    }

    // --- 2) readDay -----------------------------------------------
    {
        const QStringList day = log.readDay(today);
        expect("readDay возвращает записи дня",
               day.size() == 2 && day.last().endsWith(QStringLiteral("строка 2")));
    }

    // --- 3) readLast по всем дням ---------------------------------
    // Вчерашний файл + сегодняшний: 5 строк всего
    writeDayFile(folder, yesterday, {
        QStringLiteral("[вчера 09:00:00] вчерашняя 1"),
        QStringLiteral("[вчера 09:00:01] вчерашняя 2"),
        QStringLiteral("[вчера 09:00:02] вчерашняя 3"),
    });
    {
        const QStringList all = log.readLast(1000);
        expect("readLast(1000) — все 5 строк, от старых к новым",
               all.size() == 5
                   && all.first().endsWith(QStringLiteral("вчерашняя 1"))
                   && all.last().endsWith(QStringLiteral("строка 2")));
        const QStringList tail3 = log.readLast(3);
        expect("readLast(3) — последние 3 строки, порядок сохранён",
               tail3.size() == 3
                   && tail3.first().endsWith(QStringLiteral("вчерашняя 3"))
                   && tail3.last().endsWith(QStringLiteral("строка 2")));
    }
    // Далёкий день (не ищется бесконечно): последний — сегодняшний
    writeDayFile(folder, longAgo, { QStringLiteral("[старое] давняя строка") });
    {
        const QStringList tail1 = log.readLast(1);
        expect("readLast(1) — самая свежая строка (сегодняшняя)",
               tail1.size() == 1
                   && tail1.first().endsWith(QStringLiteral("строка 2")));
    }

    // --- 4) Несуществующий день ----------------------------------
    {
        const QDate future = today.addDays(5);
        expect("readDay несуществующего дня — пусто",
               log.readDay(future).isEmpty());
        expect("hasDay несуществующего дня — false", !log.hasDay(future));
        expect("hasDay сегодняшнего дня — true", log.hasDay(today));
    }

    // --- 5) Смена каталога (конфигурация на лету) -----------------
    {
        const QString folder2 = tmp.path() + QStringLiteral("/journal2");
        log.setFolder(folder2);
        log.append(QStringLiteral("[новый каталог] строка 3"));
        JournalLog reader2(folder2);
        expect("после смены каталога записи идут в новый файл",
               reader2.readDay(today).size() == 1
                   && reader2.readDay(today).first()
                          .endsWith(QStringLiteral("строка 3")));
        JournalLog readerOld(folder);
        expect("старый каталог не тронут (2 строки дня)",
               readerOld.readDay(today).size() == 2);
    }

    qInfo("ИТОГ: ошибок %d", failures);
    printf(failures == 0 ? "JOURNAL TEST: OK\n"
                         : "JOURNAL TEST: FAILED\n");
    return failures == 0 ? 0 : 1;
}
