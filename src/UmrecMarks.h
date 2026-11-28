#pragma once

// МЕТКИ ЗАХВАТА .umrec — ФОРМАТ UNIMON v1.0.2 (src/core/marks.h/.cpp,
// docs/library.md «Метки в архиве»). Порт MarkStore: файлы полностью
// взаимно совместимы — метки, поставленные АРМ-ШН (автор «host»),
// unimon показывает на шкале и в панели меток, агент читает через
// MCP вместе с метками человека; метки host-программы агент не правит
// и не удаляет.
//
// Формат файла (JSON, UTF-8, рядом с файлом захвата):
//   {
//     "format": "unimon-marks",
//     "version": 1,
//     "note": "стенд 2, на 01:10 выдернули кабель",
//     "nextId": 4,
//     "marks": [
//       { "id": 1, "kind": "point", "startUs": 4360123000, "endUs": 4360123000,
//         "signal": "UTR 5/A/K_OK/STATE", "text": "залипание",
//         "author": "user", "visible": true }
//     ]                     // kind: "point" | "interval";
//                           // author: "user" | "agent" | "host"
//   }
//
// Время метки — на оси файла (микросекунды от НАЧАЛА записи), как его
// видит график unimon. Номер метки (id) выдаётся по порядку и не
// переиспользуется. В отличие от Qt-класса MarkStore unimon этот порт
// — не QObject (АРМ-ШН не показывает метки в окне): сигнала changed()
// нет, изменения сразу сохраняются save().
//
// Отличие от собственного журнала (JournalLog): журнал — текст АРМ-ШН,
// по дню; метки — структурированные точки на оси КОНКРЕТНОГО файла
// захвата, с авторством и привязкой к сигналу.

#include <QString>
#include <QVector>

class QJsonObject;

// Автор метки — как в unimon v1.0.2 (MarkAuthor):
//   User  — человек, ставящий метки при разборе в unimon;
//   Agent — ИИ-агент (unimon_mcp);
//   Host  — ПРОГРАММА, ведущая захват (АРМ-ШН, см. library.md):
//           «Метки хоста агент не правит и не удаляет».
enum class UmrecMarkAuthor {
    User,
    Agent,
    Host,
};

QString umrecMarkAuthorName(UmrecMarkAuthor author);

// Метка: точка или интервал на оси файла захвата.
struct UmrecMark {
    int id = 0;                    // 0 — ещё не добавлена в хранилище
    bool interval = false;         // точка / интервал
    qint64 startUs = 0;            // мкс от начала записи (ось файла)
    qint64 endUs = 0;              // у точки равно startUs
    QString signal;                // путь сигнала уТР (пусто — только время)
    QString text;                  // описание («перезапуск УТР 3»)
    UmrecMarkAuthor author = UmrecMarkAuthor::User;
    bool visible = true;           // показывать ли на графике

    qint64 durationUs() const { return endUs - startUs; }
};

// Хранилище меток одного файла захвата (+ описание файла note).
// Порт MarkStore unimon v1.0.2 (без QObject-сигналов): АРМ-ШН только
// пишет host-метки и note; при воспроизведении — читает.
class UmrecMarkStore {
public:
    // Метки по возрастанию начала, при равном начале — по номеру.
    const QVector<UmrecMark> &marks() const { return m_marks; }
    int count() const { return m_marks.size(); }

    const UmrecMark *find(int id) const;

    // Добавить метку; возвращает номер (id), номер из mark не берётся.
    // У точки конец приравнивается к началу, у интервала концы — по
    // возрастанию.
    int add(const UmrecMark &mark);

    // Описание файла захвата: стенд, версия прошивки, что проверялось
    // (library.md: setArchiveNote). Показывается в unimon при разборе.
    QString note() const { return m_note; }
    void setNote(const QString &note);

    // Нет ни меток, ни описания: файл меток такому захвату не нужен.
    bool isEmpty() const { return m_marks.isEmpty() && m_note.isEmpty(); }

    // Стирает метки и описание, нумерация начинается с единицы.
    void clear();

    // --- обмен форматом unimon (байт-в-байт) -----------------------------
    QJsonObject toJsonObject() const;
    // Заменяет содержимое. false — это не файл меток unimon; содержимое
    // тогда не меняется.
    bool fromJsonObject(const QJsonObject &json, QString *error = nullptr);

    bool save(const QString &path, QString *error = nullptr) const;
    bool load(const QString &path, QString *error = nullptr);

    // Путь файла меток для файла захвата: рядом с ним, «.marks.json»
    // (как MarkStore::markFileFor unimon: <архив>.umrec.marks.json).
    static QString markFileFor(const QString &capturePath);

private:
    void sort();

    QVector<UmrecMark> m_marks;
    QString m_note;
    int m_nextId = 1;
};
