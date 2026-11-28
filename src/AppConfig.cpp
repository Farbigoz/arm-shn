#include "AppConfig.h"
#include "TelemetryTypes.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#ifndef ARM_SHN_DEFAULT_CONFIG_DIR
#define ARM_SHN_DEFAULT_CONFIG_DIR ""
#endif

QStringList AppConfig::candidatePaths()
{
    QStringList paths;
    // Конфиг объекта (вне репозитория, см. scripts/update.sh)
    paths << QDir::homePath() + QStringLiteral("/.config/arm-shn/arm-shn.json");
    const QString exeDir = QCoreApplication::applicationDirPath();
    paths << exeDir + QStringLiteral("/arm-shn.json")
          << exeDir + QStringLiteral("/config/arm-shn.json");
    const QString defDir = QStringLiteral(ARM_SHN_DEFAULT_CONFIG_DIR);
    if (!defDir.isEmpty())
        paths << defDir + QStringLiteral("/arm-shn.json");
    return paths;
}

// Вырезание комментариев конфигурационного файла: «// до конца строки»
// и блочные /* … */. Состояние «внутри строкового литерала» учитывается,
// чтобы «//» в значении (например, в пути) не превратился в комментарий.
QByteArray AppConfig::stripComments(const QByteArray &json)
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

AppConfig AppConfig::load(const QString &explicitPath)
{
    AppConfig cfg;

    QString path = explicitPath;
    if (path.isEmpty()) {
        for (const QString &c : candidatePaths()) {
            if (QFile::exists(c)) {
                path = c;
                break;
            }
        }
    }
    if (path.isEmpty() || !QFile::exists(path)) {
        cfg.errors << (explicitPath.isEmpty()
            ? QStringLiteral("Конфигурационный файл не найден (используются "
                             "значения по умолчанию, реле выключено)")
            : QStringLiteral("Конфигурационный файл не найден: %1 (используются "
                             "значения по умолчанию, реле выключено)")
                  .arg(explicitPath));
        return cfg;
    }

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        cfg.errors << QStringLiteral(
            "Не удалось открыть конфигурационный файл %1: %2 (используются "
            "значения по умолчанию, реле выключено)")
            .arg(path, f.errorString());
        return cfg;
    }
    const QByteArray raw = f.readAll();

    // Допускаем BOM (файл мог быть сохранён редактором Windows)
    QByteArray json = raw;
    if (json.startsWith("\xEF\xBB\xBF"))
        json.remove(0, 3);
    // Комментарии (// и /* */) вырезаются — файл удобно писать
    // с пояснениями к каждому параметру
    json = stripComments(json);

    QJsonParseError perr;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &perr);
    if (doc.isNull()) {
        cfg.errors << QStringLiteral(
            "Ошибка JSON в %1: %2 (позиция %3; используются значения по "
            "умолчанию, реле выключено)")
            .arg(path, perr.errorString()).arg(perr.offset);
        return cfg;
    }
    if (!doc.isObject()) {
        cfg.errors << QStringLiteral(
            "Конфигурационный файл %1: корень JSON не объект {…} "
            "(используются значения по умолчанию, реле выключено)").arg(path);
        return cfg;
    }
    const QJsonObject root = doc.object();
    cfg.path = path;

    // --- сеть -----------------------------------------------------------------
    const QJsonObject jn = root.value(QStringLiteral("network")).toObject();
    cfg.autoconnect = jn.value(QStringLiteral("autoconnect")).toBool(true);
    if (jn.contains(QStringLiteral("adapter"))) {
        cfg.adapter = jn.value(QStringLiteral("adapter")).toString().trimmed();
        cfg.hasAdapter = true;
    }
    {
        const int p = jn.value(QStringLiteral("telemetry_port")).toInt(12345);
        if (p > 0 && p <= 65535)
            cfg.telemetryPort = p;
        else if (jn.contains(QStringLiteral("telemetry_port")))
            cfg.warnings << QStringLiteral(
                "network.telemetry_port вне диапазона 1..65535, "
                "используется %1").arg(cfg.telemetryPort);
    }
    // Приём туннеля УТР сырым сокетом (EtherType 0x892F, см. RawEth.h).
    // Отключать имеет смысл только для отладки (например, конфликт
    // с другим снифером) — реальные УТР шлют телеметрию только в нём.
    cfg.rawCapture = jn.value(QStringLiteral("raw_capture")).toBool(true);

    // --- индикация --------------------------------------------------------------
    const QJsonObject jd = root.value(QStringLiteral("display")).toObject();
    if (jd.contains(QStringLiteral("ttl_ms"))) {
        const int v = jd.value(QStringLiteral("ttl_ms")).toInt(5000);
        cfg.ttlMs = (v >= 100) ? v : 5000;
        if (v < 100)
            cfg.warnings << QStringLiteral(
                "display.ttl_ms слишком мал (минимум 100 мс), "
                "используется 5000");
    }
    if (jd.contains(QStringLiteral("lane_ttl_ms"))) {
        const int v = jd.value(QStringLiteral("lane_ttl_ms")).toInt(1000);
        const bool ok = v >= 200 && v <= 60000;
        cfg.laneTtlMs = ok ? v : 1000;
        if (!ok)
            cfg.warnings << QStringLiteral(
                "display.lane_ttl_ms вне диапазона 200..60000, "
                "используется 1000");
    }
    if (jd.contains(QStringLiteral("adc_to_ma"))) {
        const double v = jd.value(QStringLiteral("adc_to_ma")).toDouble(0.1);
        if (v > 0.0 && v <= 100.0)
            cfg.adcToMa = v;
        else
            cfg.warnings << QStringLiteral(
                "display.adc_to_ma вне диапазона, используется 0.1");
    }
    // Раунд 50 (П2): маппинг hsr.laneid → порт ВОЛС (инверсия по
    // умолчанию — прошивка v1.0.3; false — прямой 0=ВОЛС 1, 1=ВОЛС 2)
    cfg.laneidInverted = jd.value(
        QStringLiteral("laneid_inverted")).toBool(true);
    if (jd.contains(QStringLiteral("adc_lo")))
        cfg.adcLo = jd.value(QStringLiteral("adc_lo")).toInt(50);
    if (jd.contains(QStringLiteral("adc_hi")))
        cfg.adcHi = jd.value(QStringLiteral("adc_hi")).toInt(300);

    // --- архив ------------------------------------------------------------------
    const QJsonObject ja = root.value(QStringLiteral("archive")).toObject();
    cfg.archiveFolder = ja.value(QStringLiteral("folder")).toString().trimmed();
    {
        const int d = ja.value(QStringLiteral("retention_days")).toInt(90);
        cfg.retentionDays = (d >= 1) ? d : 90;
        if (d < 1)
            cfg.warnings << QStringLiteral(
                "archive.retention_days меньше суток, используется 90 "
                "(3 месяца)");
    }
    cfg.alwaysRecord = ja.value(QStringLiteral("always_record")).toBool(true);
    {
        const double v = ja.value(QStringLiteral("max_gb")).toDouble(15.0);
        const bool ok = v >= 0.5 && v <= 100000.0;
        cfg.archiveMaxGb = ok ? v : 15.0;
        if (!ok)
            cfg.warnings << QStringLiteral(
                "archive.max_gb вне диапазона 0.5..100000, используется 15");
    }
    {
        const double v = ja.value(QStringLiteral("min_free_gb")).toDouble(2.0);
        const bool ok = v >= 0.5 && v <= 10000.0;
        cfg.archiveMinFreeGb = ok ? v : 2.0;
        if (!ok)
            cfg.warnings << QStringLiteral(
                "archive.min_free_gb вне диапазона 0.5..10000, используется 2");
    }
    cfg.legacyUtrar = ja.value(QStringLiteral("legacy_utrar")).toBool(false);

    // --- USB-реле MP709 -------------------------------------------------------
    // Реле сигнализации ошибок: мигает при ошибках телеметрии
    // (УТР пропал / обрыв кольца ВОЛС). Секция опциональна —
    // по умолчанию контроль выключен (реле может не быть на стенде).
    const QJsonObject jr = root.value(QStringLiteral("relay")).toObject();
    {
        const QJsonValue v = jr.value(QStringLiteral("enable"));
        if (!v.isUndefined() && !v.isBool())
            cfg.errors << QStringLiteral(
                "relay.enable должно быть true или false (без кавычек) — "
                "реле выключено");
        cfg.relay.enabled = v.toBool(false);
    }
    cfg.relay.id = quint32(jr.value(
        QStringLiteral("id")).toInt(0));
    if (cfg.relay.id > 0xFFFFFFF)
        cfg.relay.id = 0;
    cfg.relay.invert = jr.value(QStringLiteral("invert")).toBool(false);
    {
        const int v = jr.value(QStringLiteral("check_ms")).toInt(2000);
        cfg.relay.checkMs = (v >= 200 && v <= 600000) ? v : 2000;
        if (v < 200 || v > 600000)
            cfg.warnings << QStringLiteral(
                "relay.check_ms вне диапазона 200..600000, "
                "используется 2000");
    }
    {
        const int v = jr.value(QStringLiteral("retry_open_ms")).toInt(10000);
        cfg.relay.retryMs = (v >= 1000 && v <= 3600000) ? v : 10000;
        if (v < 1000 || v > 3600000)
            cfg.warnings << QStringLiteral(
                "relay.retry_open_ms вне диапазона 1000..3600000, "
                "используется 10000");
    }
    cfg.relay.mock = jr.value(QStringLiteral("mock")).toBool(false);
    {
        const int v = jr.value(QStringLiteral("blink_ms")).toInt(500);
        const bool ok = (v == 0) || (v >= 200 && v <= 10000);
        cfg.relay.blinkMs = ok ? v : 500;
        if (!ok)
            cfg.warnings << QStringLiteral(
                "relay.blink_ms вне диапазона 0 или 200..10000, "
                "используется 500");
    }

    // --- журнал событий (файлы «один день — один файл») --------------------
    const QJsonObject jlog = root.value(QStringLiteral("journal")).toObject();
    cfg.journalFolder = jlog.value(QStringLiteral("folder")).toString().trimmed();

    // --- схема перегона -------------------------------------------------------
    // Единый конфигурационный файл: секция "scheme" либо содержит схему
    // перегона целиком (name/rows/objects — встроенная схема), либо
    // ссылается на внешний файл ("path"). Приоритет: внешний файл >
    // встроенная секция > последняя открытая > схема по умолчанию.
    const QJsonObject jsc = root.value(QStringLiteral("scheme")).toObject();
    cfg.schemePath = jsc.value(QStringLiteral("path")).toString().trimmed();
    if (jsc.contains(QStringLiteral("objects"))) {
        QString err;
        SchemeConfig embedded;
        if (embedded.parseJson(jsc, QStringLiteral(
                "встроенная в конфигурационный файл"), &err)) {
            cfg.embeddedScheme = embedded;
            cfg.hasEmbeddedScheme = true;
        } else {
            cfg.embeddedSchemeError = err;
            cfg.errors << QStringLiteral(
                "scheme: ошибка встроенной схемы — %1 (схема не "
                "применена, используется источник по умолчанию)").arg(err);
        }
    }

    // --- УТР --------------------------------------------------------------------
    const QJsonArray ju = root.value(QStringLiteral("utrs")).toArray();
    for (const QJsonValue &v : ju) {
        const QJsonObject jo = v.toObject();
        UtrNet u;
        u.module = jo.value(QStringLiteral("module")).toInt(0);
        u.ip = jo.value(QStringLiteral("ip")).toString().trimmed();
        if (u.module >= 1 && u.module <= 254 && !u.ip.isEmpty())
            cfg.utrIps.append(u);
    }

    // --- линейные цепи (каналы К-ОК, И-ОИ и т.д.) --------------------------
    // id 0 = К/ОК, 1 = Н/ОН, 2 = И/ОИ, 3 = ЗС/ОЗС; имя и активность
    const QJsonArray jc = root.value(QStringLiteral("channels")).toArray();
    for (const QJsonValue &v : jc) {
        const QJsonObject jo = v.toObject();
        ChannelCfg c;
        c.id     = jo.value(QStringLiteral("id")).toInt(-1);
        c.name   = jo.value(QStringLiteral("name")).toString().trimmed();
        c.active = jo.value(QStringLiteral("active")).toBool(true);
        if (c.id >= 0 && c.id < 4) {
            if (c.name.isEmpty()) {
                c.name = utr::channelName(c.id);   // стандартное имя
                cfg.warnings << QStringLiteral(
                    "channels[%1]: пустое имя, используется «%2»")
                    .arg(c.id).arg(c.name);
            }
            cfg.channels.append(c);
        } else if (jo.contains(QStringLiteral("id"))) {
            cfg.warnings << QStringLiteral(
                "channels: некорректный id %1 (0..3), запись пропущена")
                .arg(c.id);
        }
    }

    // --- оформление --------------------------------------------------------------
    const QJsonObject jui = root.value(QStringLiteral("ui")).toObject();
    if (jui.contains(QStringLiteral("theme"))) {
        const QString t = jui.value(QStringLiteral("theme")).toString();
        if (t.compare(QStringLiteral("light"), Qt::CaseInsensitive) == 0) {
            cfg.themeLight = true;
            cfg.hasTheme = true;
        } else if (t.compare(QStringLiteral("dark"), Qt::CaseInsensitive) == 0) {
            cfg.themeLight = false;
            cfg.hasTheme = true;
        } else {
            cfg.warnings << QStringLiteral(
                "ui.theme: неизвестное значение «%1» (dark или light), "
                "используется тёмная").arg(t);
        }
    }
    if (jui.contains(QStringLiteral("rows"))) {
        const int r = jui.value(QStringLiteral("rows")).toInt(-1);
        if (r >= 0 && r <= 12)
            cfg.uiRows = r;
        else
            cfg.warnings << QStringLiteral(
                "ui.rows: допустимо 0 (авто) или 1..12, значение %1 "
                "проигнорировано").arg(r);
    }
    if (jui.contains(QStringLiteral("hide_blocks"))) {
        const bool hb = jui.value(QStringLiteral("hide_blocks")).toBool(false);
        cfg.uiHideBlocks = hb ? 1 : 0;
    }

    return cfg;
}

QString AppConfig::summary() const
{
    QString s;
    if (path.isEmpty()) {
        s = QStringLiteral(
            "Конфигурационный файл не найден — значения по умолчанию "
            "(поиск: %1)").arg(candidatePaths().join(QStringLiteral("; ")));
    } else {
        s = QStringLiteral("Конфигурация: %1").arg(path);
    }
    s += QStringLiteral(
        " | TTL %1 мс, АЦП %2 мА/ед., ступени %3/%4")
             .arg(ttlMs).arg(adcToMa).arg(adcLo).arg(adcHi);
    s += QStringLiteral(" | архив: %1, хранение %2 сут.")
             .arg(archiveFolder.isEmpty()
                      ? QStringLiteral("(каталог программы)/archive")
                      : archiveFolder)
             .arg(retentionDays);
    s += QStringLiteral(" | журнал: файлы по дням — %1")
             .arg(journalFolder.isEmpty()
                      ? QStringLiteral("(корень архива)/journal")
                      : journalFolder);
    s += QStringLiteral(" | УТР с IP: %1").arg(utrIps.size());
    int inactiveCh = 0;
    for (const ChannelCfg &c : channels)
        if (!c.active) ++inactiveCh;
    if (!channels.isEmpty())
        s += QStringLiteral(" | цепи: %1 (неактивных %2)")
                 .arg(channels.size()).arg(inactiveCh);
    if (hasAdapter)
        s += QStringLiteral(" | адаптер: %1")
                 .arg(adapter.isEmpty() ? QStringLiteral("все интерфейсы")
                                        : adapter);
    if (!rawCapture)
        s += QStringLiteral(" | туннель УТР (0x892F): выключен конфигом");
    if (uiRows >= 0)
        s += QStringLiteral(" | рядов схемы: %1")
                 .arg(uiRows == 0 ? QStringLiteral("авто")
                                  : QString::number(uiRows));
    if (relay.enabled)
        s += QStringLiteral(" | реле MP709: контроль ошибок включён%1%2")
                 .arg(relay.mock ? QStringLiteral(" (мок)") : QString())
                 .arg(relay.invert
                      ? QStringLiteral(", инверсия")
                      : QString());
    if (hasEmbeddedScheme)
        s += QStringLiteral(" | схема перегона в конфиге: %1 (%2 объектов)")
                 .arg(embeddedScheme.name)
                 .arg(embeddedScheme.objects.size());
    else if (!schemePath.isEmpty())
        s += QStringLiteral(" | схема из файла: %1").arg(schemePath);
    return s;
}
