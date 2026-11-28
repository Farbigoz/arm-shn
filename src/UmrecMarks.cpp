// Реализация меток захвата .umrec — формат unimon v1.0.2. Портировано с
// unimon src/core/marks.cpp (library.md «Метки в архиве»): сериализация
// JSON — байт-в-байт как у MarkStore, включая автора «host» (программа,
// ведущая захват). Отличия порта: нет QObject/сигнала changed() (АРМ-ШН
// метки не редактирует в окне), методы update/remove не нужны —
// хост-программа только добавляет метки и описание.

#include "UmrecMarks.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>

#include <algorithm>

namespace {

constexpr int kMarksVersion = 1;   // как kMarksVersion unimon

void setError(QString *error, const QString &text)
{
    if (error)
        *error = text;
}

// У точки конец равен началу, у интервала концы идут по возрастанию
// (как normalize() unimon).
void normalize(UmrecMark &mark)
{
    if (!mark.interval) {
        mark.endUs = mark.startUs;
    } else if (mark.endUs < mark.startUs) {
        std::swap(mark.startUs, mark.endUs);
    }
}

} // namespace

QString umrecMarkAuthorName(const UmrecMarkAuthor author)
{
    switch (author) {
    case UmrecMarkAuthor::Agent:
        return QStringLiteral("agent");
    case UmrecMarkAuthor::Host:
        return QStringLiteral("host");
    case UmrecMarkAuthor::User:
        break;
    }
    return QStringLiteral("user");
}

void UmrecMarkStore::sort()
{
    std::stable_sort(m_marks.begin(), m_marks.end(),
                     [](const UmrecMark &a, const UmrecMark &b) {
                         return a.startUs != b.startUs ? a.startUs < b.startUs
                                                       : a.id < b.id;
                     });
}

const UmrecMark *UmrecMarkStore::find(const int id) const
{
    for (const UmrecMark &mark : m_marks) {
        if (mark.id == id)
            return &mark;
    }
    return nullptr;
}

int UmrecMarkStore::add(const UmrecMark &mark)
{
    UmrecMark added = mark;
    added.id = m_nextId++;
    normalize(added);
    m_marks.append(added);
    sort();
    return added.id;
}

void UmrecMarkStore::setNote(const QString &note)
{
    m_note = note;
}

void UmrecMarkStore::clear()
{
    m_marks.clear();
    m_note.clear();
    m_nextId = 1;
}

QJsonObject UmrecMarkStore::toJsonObject() const
{
    QJsonArray marks;
    for (const UmrecMark &mark : m_marks) {
        QJsonObject m;
        m.insert(QStringLiteral("id"), mark.id);
        m.insert(QStringLiteral("kind"),
                 mark.interval ? QStringLiteral("interval")
                               : QStringLiteral("point"));
        m.insert(QStringLiteral("startUs"), double(mark.startUs));
        m.insert(QStringLiteral("endUs"), double(mark.endUs));
        m.insert(QStringLiteral("signal"), mark.signal);
        m.insert(QStringLiteral("text"), mark.text);
        m.insert(QStringLiteral("author"), umrecMarkAuthorName(mark.author));
        m.insert(QStringLiteral("visible"), mark.visible);
        marks.append(m);
    }

    QJsonObject o;
    o.insert(QStringLiteral("format"), QStringLiteral("unimon-marks"));
    o.insert(QStringLiteral("version"), kMarksVersion);
    o.insert(QStringLiteral("note"), m_note);
    o.insert(QStringLiteral("nextId"), m_nextId);
    o.insert(QStringLiteral("marks"), marks);
    return o;
}

bool UmrecMarkStore::fromJsonObject(const QJsonObject &json, QString *error)
{
    if (json.value(QStringLiteral("format")).toString()
        != QLatin1String("unimon-marks")) {
        setError(error, QStringLiteral("Это не файл меток unimon"));
        return false;
    }
    if (json.value(QStringLiteral("version")).toInt(0) > kMarksVersion) {
        setError(error, QStringLiteral(
            "Файл меток создан более новой версией программы"));
        return false;
    }

    QVector<UmrecMark> marks;
    QSet<int> ids;
    int maxId = 0;

    for (const QJsonValue &value : json.value(QStringLiteral("marks")).toArray()) {
        const QJsonObject m = value.toObject();
        UmrecMark mark;
        mark.id = m.value(QStringLiteral("id")).toInt(0);
        // Метка без номера или с повтором номера: файл правили руками,
        // такую пропускаем (как unimon).
        if (mark.id <= 0 || ids.contains(mark.id))
            continue;
        ids.insert(mark.id);
        maxId = qMax(maxId, mark.id);
        mark.interval = (m.value(QStringLiteral("kind")).toString()
                         == QLatin1String("interval"));
        mark.startUs = qint64(m.value(QStringLiteral("startUs")).toDouble(0.0));
        mark.endUs = qint64(m.value(QStringLiteral("endUs")).toDouble(0.0));
        mark.signal = m.value(QStringLiteral("signal")).toString();
        mark.text = m.value(QStringLiteral("text")).toString();
        const QString author = m.value(QStringLiteral("author")).toString();
        mark.author = (author == QLatin1String("agent"))
                      ? UmrecMarkAuthor::Agent
                      : (author == QLatin1String("host"))
                        ? UmrecMarkAuthor::Host
                        : UmrecMarkAuthor::User;
        mark.visible = m.value(QStringLiteral("visible")).toBool(true);
        normalize(mark);
        marks.append(mark);
    }

    m_marks = marks;
    m_note = json.value(QStringLiteral("note")).toString();
    m_nextId = qMax(maxId + 1,
                    json.value(QStringLiteral("nextId")).toInt(1));
    sort();
    return true;
}

bool UmrecMarkStore::save(const QString &path, QString *error) const
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        setError(error, file.errorString());
        return false;
    }
    file.write(QJsonDocument(toJsonObject()).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        setError(error, file.errorString());
        return false;
    }
    return true;
}

bool UmrecMarkStore::load(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(error, file.errorString());
        return false;
    }
    QJsonParseError parse;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parse);
    if (parse.error != QJsonParseError::NoError || !doc.isObject()) {
        setError(error, QStringLiteral("Файл меток испорчен: %1")
                         .arg(parse.errorString()));
        return false;
    }
    return fromJsonObject(doc.object(), error);
}

QString UmrecMarkStore::markFileFor(const QString &capturePath)
{
    return capturePath + QStringLiteral(".marks.json");
}
