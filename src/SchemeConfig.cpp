#include "SchemeConfig.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QSet>
#include <QVector>

namespace {
SchemeObject makeStation(const QString &id, const QString &name, int module, bool arm)
{
    SchemeObject o;
    o.type = SchemeObject::Station;
    o.id = id;
    o.name = name;
    o.arm = arm;
    o.utrs.append(UtrDesc{module, QStringLiteral("УТР 1"), QString()});
    // «Схема смены направления» — единственная схема с реле Н/Ж у С/У
    // (ранее «Схема направления» — переименована; отдельный дубль
    // «Схема смены направления» убран по замечанию оператора)
    o.innerBlocks << QStringLiteral("Схема смены направления")
                  << QStringLiteral("Схема увязки кодовой АБ с ЭЦ");
    return o;
}

SchemeObject makeSignalPoint(const QString &id, const QString &name, int m1, int m2)
{
    SchemeObject o;
    o.type = SchemeObject::SignalPoint;
    o.id = id;
    o.name = name;
    o.utrs.append(UtrDesc{m1, QStringLiteral("УТР 1"), QString()});
    o.utrs.append(UtrDesc{m2, QStringLiteral("УТР 2"), QString()});
    // «Схема смены направления» (была «Схема направления») — с реле Н/Ж
    // на мнемосхеме (каналы Н/ОН и К/ОК УТР1 из диагностики);
    // отдельный блок «Схема смены направления» убран
    o.innerBlocks << QStringLiteral("Схема смены направления")
                  << QStringLiteral("Схемы извещения");
    return o;
}
} // namespace

SchemeConfig SchemeConfig::defaultScheme()
{
    SchemeConfig s;
    s.name = QStringLiteral("Перегон Новая — Маккавеево");
    s.path = QStringLiteral("(встроенная схема по умолчанию)");
    // Порядок объектов слева направо — по схеме «Общий вид».
    // Адреса УТР (последний октет IP 10.250.0.x) нумеруются линейно
    // слева направо: Ст. Новая — 1, далее по два на каждую С/У,
    // Ст. Маккавеево — 12.
    s.objects << makeStation(QStringLiteral("st_nov"), QStringLiteral("Ст. Новая"), 1, true)
              << makeSignalPoint(QStringLiteral("su10"), QStringLiteral("С/У № 10"), 2, 3)
              << makeSignalPoint(QStringLiteral("su8"),  QStringLiteral("С/У № 8"),  4, 5)
              << makeSignalPoint(QStringLiteral("su6"),  QStringLiteral("С/У № 6"),  6, 7)
              << makeSignalPoint(QStringLiteral("su4"),  QStringLiteral("С/У № 4"),  8, 9)
              << makeSignalPoint(QStringLiteral("su2"),  QStringLiteral("С/У № 2"),  10, 11)
              << makeStation(QStringLiteral("st_mak"), QStringLiteral("Ст. Маккавеево"), 12, false);
    s.valid = s.validate().isEmpty();
    return s;
}

QString SchemeConfig::validate() const
{
    if (objects.isEmpty())
        return QStringLiteral("в схеме нет ни одного объекта");
    QSet<int> modules;
    for (const SchemeObject &o : objects) {
        if (o.name.isEmpty())
            return QStringLiteral("у объекта %1 не задано имя").arg(o.id);
        const int expected = (o.type == SchemeObject::Station) ? 1 : 2;
        if (o.utrs.size() != expected)
            return QStringLiteral("объект %1: ожидалось %2 УТР, задано %3")
                   .arg(o.id).arg(expected).arg(o.utrs.size());
        for (const UtrDesc &u : o.utrs) {
            if (u.module < 1 || u.module > 254)
                return QStringLiteral("объект %1: некорректный адрес УТР %2")
                       .arg(o.id).arg(u.module);
            if (modules.contains(u.module))
                return QStringLiteral("адрес УТР %1 повторяется").arg(u.module);
            modules.insert(u.module);
        }
    }
    if (settings.ttlMs < 100)
        return QStringLiteral("TTL слишком мал (минимум 100 мс)");
    if (settings.telemetryPort <= 0 || settings.telemetryPort > 65535)
        return QStringLiteral("некорректный UDP-порт телеметрии");
    return QString();
}

// Вырезание комментариев «// до конца строки» и блочных /* */ вне
// строковых литералов (те же правила, что в AppConfig::stripComments —
// файлы схемы, как и конфигурация, можно писать с пояснениями).
QByteArray SchemeConfig::stripComments(const QByteArray &json)
{
    QByteArray out;
    out.reserve(json.size());
    bool inString = false;
    bool escaped = false;
    for (int i = 0; i < json.size(); ++i) {
        const char c = json.at(i);
        const char next = (i + 1 < json.size()) ? json.at(i + 1) : '\0';
        if (inString) {
            out.append(c);
            if (escaped)
                escaped = false;
            else if (c == '\\')
                escaped = true;
            else if (c == '"')
                inString = false;
            continue;
        }
        if (c == '"') {
            inString = true;
            out.append(c);
            continue;
        }
        if (c == '/' && next == '/') {          // строчный комментарий
            while (i < json.size() && json.at(i) != '\n')
                ++i;
            out.append('\n');                   // сохранить разрыв строки
            continue;
        }
        if (c == '/' && next == '*') {          // блочный комментарий
            i += 2;
            while (i < json.size()
                   && !(json.at(i) == '*' && i + 1 < json.size()
                        && json.at(i + 1) == '/'))
                ++i;
            ++i;                                // закрытие «*/»
            out.append(' ');
            continue;
        }
        out.append(c);
    }
    return out;
}

bool SchemeConfig::load(const QString &jsonPath, QString *error)
{
    QFile f(jsonPath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("не удалось открыть файл %1: %2")
                            .arg(jsonPath).arg(f.errorString());
        return false;
    }
    QByteArray raw = f.readAll();
    // BOM (файл мог быть сохранён редактором Windows) и комментарии
    if (raw.startsWith("\xEF\xBB\xBF"))
        raw.remove(0, 3);
    QJsonParseError perr;
    const QJsonDocument doc =
        QJsonDocument::fromJson(stripComments(raw), &perr);
    if (doc.isNull()) {
        if (error) *error = QStringLiteral("ошибка JSON (%1): %2")
                            .arg(jsonPath).arg(perr.errorString());
        return false;
    }
    return parseJson(doc.object(), jsonPath, error);
}

// Разбор корня JSON со схемой: либо отдельный файл перегона (корень =
// схема), либо секция «scheme» единого конфигурационного файла.
// source — имя источника (файл или «встроенная в конфигурацию») для
// журнала и диагностики.
bool SchemeConfig::parseJson(const QJsonObject &root, const QString &source,
                              QString *error)
{
    SchemeConfig s;
    s.name = root.value(QStringLiteral("name")).toString(
        QStringLiteral("Перегон без названия"));
    s.path = source;

    // Параметры отображения/сети в схеме имеют НИЖНИЙ приоритет, чем те
    // же ключи основного конфигурационного файла (AppConfig): при их
    // наличии значения из arm-shn.json переопределяют эти.
    const QJsonObject js = root.value(QStringLiteral("settings")).toObject();
    s.settings.ttlMs        = js.value(QStringLiteral("ttl_ms")).toInt(5000);
    s.settings.adcToMa      = js.value(QStringLiteral("adc_to_ma")).toDouble(0.1);
    s.settings.adcLo        = js.value(QStringLiteral("adc_lo")).toInt(50);
    s.settings.adcHi        = js.value(QStringLiteral("adc_hi")).toInt(300);
    s.settings.telemetryPort = js.value(QStringLiteral("telemetry_port")).toInt(12345);
    // Число рядов компоновки перегона: 0/отсутствует — автоматически;
    // 1 — в одну линию; 3 — в три ряда (порядок объектов сохраняется)
    s.rows = root.value(QStringLiteral("rows")).toInt(0);
    {
        const QJsonValue av = root.value(QStringLiteral("arm_link"));
        const QJsonArray al = av.toArray();
        if (al.size() == 2) {
            s.armLinkA = al.at(0).toInt(0);
            s.armLinkB = al.at(1).toInt(0);
        }
        s.armLinkMalformed = !av.isUndefined()
            && (al.size() != 2 || s.armLinkA <= 0 || s.armLinkB <= 0);
    }
    const QJsonArray jobjs = root.value(QStringLiteral("objects")).toArray();
    for (const QJsonValue &v : jobjs) {
        const QJsonObject jo = v.toObject();
        SchemeObject o;
        const QString t = jo.value(QStringLiteral("type")).toString();
        if (t == QLatin1String("station"))        o.type = SchemeObject::Station;
        else if (t == QLatin1String("signal_point")) o.type = SchemeObject::SignalPoint;
        else {
            if (error) *error = QStringLiteral("объект %1: неизвестный тип %2")
                                .arg(jo.value(QStringLiteral("id")).toString(), t);
            return false;
        }
        o.id   = jo.value(QStringLiteral("id")).toString();
        o.name = jo.value(QStringLiteral("name")).toString();
        o.arm  = jo.value(QStringLiteral("arm")).toBool(false);
        // Настраиваемое расположение элемента на мнемосхеме
        const QJsonObject jl = jo.value(QStringLiteral("layout")).toObject();
        o.layoutRow = jl.value(QStringLiteral("row")).toInt(-1);
        o.layoutX   = jl.value(QStringLiteral("x")).toDouble(-1.0);
        const QJsonArray jib = jo.value(QStringLiteral("inner_blocks")).toArray();
        for (const QJsonValue &b : jib) o.innerBlocks.append(b.toString());
        // Старые конфиги: «Схема направления» = «Схема смены направления»
        // (переименована), отдельный одноимённый дубль убран
        for (QString &b : o.innerBlocks) {
            if (b == QStringLiteral("Схема направления"))
                b = QStringLiteral("Схема смены направления");
        }
        o.innerBlocks.removeAll(QStringLiteral("Схема смены направления"));
        o.innerBlocks.removeAll(QStringLiteral("Схема направления"));
        if (o.innerBlocks.isEmpty()) {
            if (o.type == SchemeObject::SignalPoint)
                o.innerBlocks << QStringLiteral("Схемы извещения");
            else
                o.innerBlocks << QStringLiteral("Схема увязки кодовой АБ с ЭЦ");
        }
        // С/У: блок «Схема смены направления» с реле Н/Ж (каналы Н/ОН
        // и К/ОК из диагностики УТР1) — первый, всегда
        if (o.type == SchemeObject::SignalPoint)
            o.innerBlocks.prepend(QStringLiteral("Схема смены направления"));
        else if (!o.innerBlocks.contains(QStringLiteral("Схема смены направления")))
            o.innerBlocks.prepend(QStringLiteral("Схема смены направления"));
        const QJsonArray jutrs = jo.value(QStringLiteral("utrs")).toArray();
        for (const QJsonValue &u : jutrs) {
            const QJsonObject ju = u.toObject();
            UtrDesc d;
            d.module = ju.value(QStringLiteral("module")).toInt(0);
            d.label  = ju.value(QStringLiteral("label")).toString(
                QStringLiteral("УТР"));
            d.ip     = ju.value(QStringLiteral("ip")).toString();
            o.utrs.append(d);
        }
        s.objects.append(o);
    }

    const QString verr = s.validate();
    if (!verr.isEmpty()) {
        if (error) *error = QStringLiteral("%1: %2").arg(source, verr);
        return false;
    }
    s.valid = true;
    *this = s;
    return true;
}

QString SchemeConfig::armLinkError() const
{
    if (armLinkMalformed)
        return QStringLiteral("scheme.arm_link: ожидается пара адресов УТР "
                              "[A, B], например [12, 1]");
    if (armLinkA == 0 && armLinkB == 0)
        return QString();   // не задан: линия АРМ — последний участок кольца
    QVector<int> ring;
    for (const SchemeObject &o : objects)
        for (const UtrDesc &u : o.utrs)
            ring << u.module;
    const int n = ring.size();
    for (int i = 0; i < n && n >= 2; ++i) {
        const int a = ring[i], b = ring[(i + 1) % n];
        if ((a == armLinkA && b == armLinkB) || (a == armLinkB && b == armLinkA))
            return QString();
    }
    return QStringLiteral("scheme.arm_link [%1, %2]: УТР не соседние по кольцу "
                          "ВОЛС или их нет в схеме — линия АРМ определена "
                          "неверно").arg(armLinkA).arg(armLinkB);
}
