#pragma once

// Загрузка конфигурации схемы перегона из JSON.
//
// ДВА способа задания схемы:
//   1. ОТДЕЛЬНЫЙ файл — редактируется сторонними средствами и передаётся
//      приложению параметром командной строки:
//        arm-shn <путь/к/peregon.json>   либо   arm-shn --scheme <путь>
//      Успешно загруженный путь запоминается (QSettings) и используется
//      при следующем запуске без параметров.
//   2. ВСТРОЕННАЯ в единый конфигурационный файл arm-shn.json секция
//      "scheme" (name/rows/objects) — один файл со всеми настройками.
//      Приоритет при запуске: аргумент командной строки > scheme.path
//      из конфигурационного файла > встроенная схема > последняя
//      открытая > встроенная в программу схема по умолчанию.
//
// Оба формата допускают комментарии «//» и «/* */» (как arm-shn.json).

#include <QMap>
#include <QString>
#include <QList>
#include <QDateTime>

#include "TelemetryTypes.h"

struct SchemeSettings {
    int    ttlMs        = 5000;                              // TTL телеметрии
    double adcToMa      = 0.1;   // мА на единицу АЦП (настраиваемый)
    int    adcLo        = 50;    // ступень «малый ток», ед. АЦП
    int    adcHi        = 300;   // ступень «большой ток», ед. АЦП
    int    telemetryPort = 12345; // UDP-порт телеметрии УТР
    // Раунд 50 (П2): маппинг hsr.laneid → порт ВОЛС. true (по
    // умолчанию, прошивка v1.0.3): laneid 0 = порт ВОЛС 2,
    // laneid 1 = порт ВОЛС 1 (инверсия, Раунд 46). false — прямой:
    // laneid 0 = порт ВОЛС 1, laneid 1 = порт ВОЛС 2. Настраивается
    // в конфигурационном файле: display.laneid_inverted
    bool   laneidInverted = true;
    // Копия кадра HSR (lane A/B) считается пропавшей, если её нет дольше
    // laneTtlMs (обрыв ВОЛС, FiberDiag.h). Копии идут ~40 раз в секунду,
    // поэтому таймаут много меньше общего TTL «УТР нет данных».
    int    laneTtlMs = 1000;
    // IP-адреса УТР (module → «10.250.0.N»); заполняется из файла
    // конфигурации приложения и/или из схемы перегона
    QMap<int, QString> utrIps;

    // Линейные цепи (каналы УТР): имена и признак активности.
    // Задаются конфигурационным файлом приложения (arm-shn.json,
    // секция "channels"); неактивная цепь показывается на схеме
    // приглушённой с пометкой, её график недоступен.
    QString chName[utr::ChCount];   // пустая строка — стандартное имя
    bool    chActive[utr::ChCount] = { true, true, true, true };

    // Отображаемое имя линейной цепи с учётом конфигурации
    QString channelName(int ch) const {
        if (ch >= 0 && ch < utr::ChCount && !chName[ch].isEmpty())
            return chName[ch];
        return utr::channelName(ch);
    }
    bool channelActive(int ch) const {
        return ch >= 0 && ch < utr::ChCount ? chActive[ch] : true;
    }
};

struct UtrDesc {
    int     module = 0;   // адрес УТР = последний октет IP (поле MODULE)
    QString label;        // подпись на схеме («УТР 1», «УТР»)
    QString ip;            // IP-адрес УТР (если задан в схеме)
};

struct SchemeObject {
    enum Type { Station, SignalPoint } type = SignalPoint;
    QString id;
    QString name;          // «Ст. Новая», «С/У № 10»
    QList<UtrDesc> utrs;  // у станции — 1 УТР, у С/У — 2
    bool    arm = false;  // на станции есть АРМ (пассивный ответвитель)
    QStringList innerBlocks; // внутренние блоки («Схема смены направления» и т.д.)

    // Настраиваемое расположение на мнемосхеме (файл схемы, «layout"):
    //   { "row": N } — номер ряда с нуля (ряды с явными объектами
    //                  не используются автоматической раскладкой);
    //   { "x": К }   — координата левого края в ряду (пересечения
    //                  устраняются сдвигом вправо).
    // Отрицательные значения — автоматическое размещение.
    int  layoutRow = -1;
    qreal layoutX  = -1.0;
};

class SchemeConfig {
public:
    // Разбор схемы из файла (отдельный JSON-файл перегона).
    bool load(const QString &jsonPath, QString *error = nullptr);
    // Разбор схемы из готового объекта JSON — секция "scheme"
    // конфигурационного файла arm-shn.json (единый файл настроек).
    // source — человекочитаемое имя источника (для журнала/диагностики).
    bool parseJson(const QJsonObject &root, const QString &source,
                   QString *error = nullptr);

    // Встроенная схема по умолчанию (перегон Новая — Маккавеено).
    static SchemeConfig defaultScheme();

    // Валидация: уникальность адресов, непустые имена и т.п.
    QString validate() const;

    QString        name;   // название перегона
    QString        path;   // файл, из которого загружена
    SchemeSettings settings;
    QList<SchemeObject> objects;
    // Число рядов компоновки («rows»): 0 — автоматически («змейка» по
    // ширине), 1 — перегон в одну линию, 3 — в три ряда и т.д.
    int rows = 0;
    // Участок кольца ВОЛС, на котором включён АРМ («arm_link»: пара
    // адресов соседних УТР, например [11, 12]). 0/0 — по умолчанию:
    // замыкающая линия между последним и первым УТР схемы.
    int armLinkA = 0, armLinkB = 0;
    bool armLinkMalformed = false;   // arm_link задан, но не пара адресов
    // Пусто — arm_link не задан или задан верно (соседние УТР кольца)
    QString armLinkError() const;
    bool valid = false;

    // Удаление комментариев и BOM (как в arm-shn.json) — файлы схемы
    // тоже можно писать с пояснениями.
    static QByteArray stripComments(const QByteArray &json);
};
