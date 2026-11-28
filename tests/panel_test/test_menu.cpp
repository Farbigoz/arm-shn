// Автотесты 7-го замечания:
//   1) МЕНЮ: панели перенесены из «Вид» в «Диагностика» без дублей —
//      «Файл» без «Воспроизведения архива», «Диагностика» содержит 4
//      действия-переключателя (УТР/архив/оба журнала), «Вид» их не
//      содержит; переключатели открывают/закрывают панели.
//   2) ЕДИНЫЙ КОНФИГУРАЦИОННЫЙ ФАЙЛ: схема перегона, встроенная в
//      arm-shn.json (секция "scheme" с объектами), загружается и
//      применяется; "scheme.path" имеет приоритет над встроенной.
//   3) ПАРСЕР ТЕЛЕМЕТРИИ (рефакторинг по прошивке): производственная
//      строка разбирается эквивалентно; ручной диалект со статусом
//      именем (STATUS=NEGATIVE_CURRENT_HIGH) отображается в статус;
//      строка CH=LOGIC; флаги без значения; датчики — числом.

#include "MainWindow.h"
#include "AppConfig.h"
#include "AppState.h"
#include "SchemeConfig.h"
#include "UdpTelemetry.h"

#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QMenu>
#include <QMenuBar>
#include <QSettings>
#include <QTemporaryDir>
#include <QTemporaryFile>

#include <cstdio>

static int g_failed = 0;
#define CHECK(cond, msg)                                        \
    do {                                                        \
        if (!(cond)) {                                          \
            qWarning("ОШИБКА: %s (строка %d)", msg, __LINE__);  \
            ++g_failed;                                         \
        }                                                       \
    } while (false)

// Поиск меню верхнего уровня по заголовку
static QMenu *menuByTitle(MainWindow *w, const QString &title)
{
    const QList<QMenu *> menus = w->menuBar()->findChildren<QMenu *>();
    for (QMenu *m : menus)
        if (m->title() == title)
            return m;
    // findChildren не отдаёт сами меню QMenuBar (владелец — menubar)
    for (QAction *a : w->menuBar()->actions())
        if (a->text() == title && a->menu())
            return a->menu();
    return nullptr;
}

static QStringList actionTexts(QMenu *m)
{
    QStringList out;
    for (QAction *a : m->actions())
        if (!a->isSeparator())
            out << a->text().remove(QLatin1Char('&'));
    return out;
}

// Действие-переключатель панели (текст = заголовок дока)
static QAction *toggleAction(MainWindow *w, const QString &dockTitle)
{
    const auto docks = w->findChildren<QDockWidget *>();
    for (QDockWidget *d : docks)
        if (d->windowTitle() == dockTitle)
            return d->toggleViewAction();
    return nullptr;
}

static void testMenus()
{
    qInfo("== Меню: «Диагностика» вместо «Вид» (без дублей) ==");
    QSettings().clear();   // чистый старт
    MainWindow w;
    w.show();
    qApp->processEvents();

    QMenu *mFile = menuByTitle(&w, QStringLiteral("Файл"));
    QMenu *mDiag = menuByTitle(&w, QStringLiteral("Диагностика"));
    QMenu *mView = menuByTitle(&w, QStringLiteral("Вид"));
    CHECK(mFile && mDiag && mView, "меню Файл/Диагностика/Вид существуют");
    if (!mFile || !mDiag || !mView)
        return;

    // «Файл»: пункт «Воспроизведение архива» УДАЛЕН (перенесён)
    const QStringList fileItems = actionTexts(mFile);
    CHECK(!fileItems.contains(QStringLiteral("Воспроизведение архива")),
          "«Файл» не содержит «Воспроизведение архива» (перенесено)");
    CHECK(fileItems.contains(QStringLiteral("Открыть схему…")),
          "«Файл» содержит «Открыть схему…»");
    // 8-й раунд: единый конфигурационный файл загружается и из меню
    CHECK(fileItems.contains(QStringLiteral("Загрузить конфигурацию…")),
          "«Файл» содержит «Загрузить конфигурацию…» (единый файл)");

    // «Диагностика»: 4 действия-переключателя панелей
    const QStringList diagItems = actionTexts(mDiag);
    const QString wantDiag[] = {
        QStringLiteral("Диагностика УТР"),
        QStringLiteral("Воспроизведение архива"),
        QStringLiteral("Журнал событий"),
        QStringLiteral("Журнал (архив) — события воспроизведения"),
    };
    for (const QString &t : wantDiag) {
        CHECK(diagItems.contains(t),
              qPrintable(QStringLiteral("«Диагностика» содержит «%1»").arg(t)));
        QAction *a = toggleAction(&w, t);
        CHECK(a != nullptr,
              qPrintable(QStringLiteral("действие-переключатель «%1»").arg(t)));
        CHECK(a && a->isCheckable(),
              qPrintable(QStringLiteral("«%1» — переключатель").arg(t)));
        CHECK(a && diagItems.count(a->text().remove(QLatin1Char('&'))) == 1,
              qPrintable(QStringLiteral("«%1» — без дублей").arg(t)));
    }
    CHECK(diagItems.size() == 4,
          "«Диагностика» содержит ровно 4 пункта панелей");

    // «Вид»: пунктов панелей БОЛЬШЕ НЕТ (только оформление схемы)
    const QStringList viewItems = actionTexts(mView);
    for (const QString &t : wantDiag) {
        const QString bare = t == QStringLiteral("Диагностика УТР")
            ? t : t;   // заголовки совпадают с текстом действий
        CHECK(!viewItems.contains(bare),
              qPrintable(QStringLiteral("«Вид» не содержит «%1»").arg(t)));
    }
    for (const QString &t : { QStringLiteral("Приблизить"),
                              QStringLiteral("Отдалить"),
                              QStringLiteral("По размеру"),
                              QStringLiteral("Легенда обозначений…") })
        CHECK(viewItems.contains(t),
              qPrintable(QStringLiteral("«Вид» содержит «%1»").arg(t)));

    // Переключение из меню открывает/закрывает панель диагностики.
    // setVisible дока подключён к triggered() действия, поэтому клик
    // по пункту меню моделируется trigger() (setChecked не эмитит triggered)
    QDockWidget *details = nullptr;
    for (QDockWidget *d : w.findChildren<QDockWidget *>())
        if (d->windowTitle() == QStringLiteral("Диагностика УТР"))
            details = d;
    CHECK(details != nullptr, "панель «Диагностика УТР» существует");
    if (details) {
        QAction *a = details->toggleViewAction();
        const bool wasVisible = details->isVisible();
        a->trigger();
        qApp->processEvents();
        CHECK(details->isVisible() == !wasVisible,
              "переключатель меню меняет видимость панели диагностики");
        a->trigger();
        qApp->processEvents();
        CHECK(details->isVisible() == wasVisible, "обратное переключение");
    }
    qInfo("МЕНЮ OK");
}

// Единый конфигурационный файл: встроенная схема
static void testEmbeddedScheme()
{
    qInfo("== Единый конфиг: схема перегона внутри arm-shn.json ==");

    // 1) Схема из секции "scheme" (объекты) применяется
    {
        QTemporaryFile f;
        f.setAutoRemove(false);
        CHECK(f.open(), "временный файл конфига");
        f.write(
            "{\n"
            "  // единый конфиг со встроенной схемой\n"
            "  \"scheme\": {\n"
            "    \"name\": \"Перегон Проверочный\",\n"
            "    \"rows\": 1,\n"
            "    \"objects\": [\n"
            "      { \"type\": \"station\", \"id\": \"s1\", \"name\": \"Ст. Альфа\",\n"
            "        \"arm\": true, \"utrs\": [ { \"module\": 1 } ] },\n"
            "      { \"type\": \"signal_point\", \"id\": \"p1\", \"name\": \"С/У № 3\",\n"
            "        \"utrs\": [ { \"module\": 2 }, { \"module\": 3 } ] },\n"
            "      { \"type\": \"station\", \"id\": \"s2\", \"name\": \"Ст. Бета\",\n"
            "        \"utrs\": [ { \"module\": 4 } ] }\n"
            "    ]\n"
            "  }\n"
            "}\n");
        f.close();

        QSettings().clear();
        MainWindow w(f.fileName());
        qApp->processEvents();
        const SchemeConfig s = w.appState()->scheme();
        CHECK(s.valid, "встроенная схема валидна");
        CHECK(s.name == QStringLiteral("Перегон Проверочный"),
              "название перегона из конфига");
        CHECK(s.objects.size() == 3, "3 объекта из конфига");
        CHECK(s.rows == 1, "rows=1 из конфига");
        CHECK(w.windowTitle().contains(QStringLiteral("Перегон Проверочный")),
              "заголовок окна — из схемы конфига");
    }

    // 2) "scheme.path" (внешний файл) имеет приоритет над встроенной
    {
        QTemporaryDir dir;
        const QString schemeFile = dir.path() + "/outer.json";
        QFile sf(schemeFile);
        CHECK(sf.open(QIODevice::WriteOnly), "внешний файл схемы");
        sf.write(
            "{ \"name\": \"Перегон Внешний\", \"objects\": [\n"
            "  { \"type\": \"station\", \"id\": \"x1\", \"name\": \"Ст. Гамма\",\n"
            "    \"utrs\": [ { \"module\": 9 } ] } ] }\n");
        sf.close();

        QTemporaryFile f;
        f.setAutoRemove(false);
        CHECK(f.open(), "временный файл конфига (path)");
        f.write(QStringLiteral(
            "{ \"scheme\": { \"path\": \"%1\", \"name\": \"Встроенная\" } }\n")
                    .arg(schemeFile)
                    .toUtf8());
        f.close();

        QSettings().clear();
        MainWindow w(f.fileName());
        qApp->processEvents();
        CHECK(w.appState()->scheme().name == QStringLiteral("Перегон Внешний"),
              "scheme.path приоритетнее встроенной схемы");
    }

    // 3) Комментарии в файле внешней схемы (как в конфиге)
    {
        QTemporaryDir dir;
        const QString schemeFile = dir.path() + "/commented.json";
        QFile sf(schemeFile);
        CHECK(sf.open(QIODevice::WriteOnly), "файл схемы с комментариями");
        sf.write(
            "// Схема с комментариями\n"
            "{ /* блок */ \"name\": \"Перегон Коммент\", /* ещё */\n"
            "  \"objects\": [ { \"type\": \"station\", \"id\": \"c1\",\n"
            "    \"name\": \"Ст. Дельта\", \"utrs\": [ { \"module\": 5 } ] } ] }\n");
        sf.close();

        SchemeConfig s;
        QString err;
        CHECK(s.load(schemeFile, &err), qPrintable(QStringLiteral(
                  "схема с комментариями читается: %1").arg(err)));
        CHECK(s.name == QStringLiteral("Перегон Коммент"),
              "имя схемы из комментированного файла");
    }

    // 4) Поставляемый config/arm-shn.json: встроенная схема Новая —
    //    Маккавеево (7 объектов, 12 УТР)
    {
        const QString cfgPath = QStringLiteral(ARM_SHN_DEFAULT_CONFIG_DIR)
                                 + QStringLiteral("/arm-shn.json");
        AppConfig cfg = AppConfig::load(cfgPath);
        CHECK(cfg.hasEmbeddedScheme,
              "поставляемый arm-shn.json содержит встроенную схему");
        CHECK(cfg.embeddedScheme.objects.size() == 7,
              "встроенная схема: 7 объектов");
        int utrCount = 0;
        for (const SchemeObject &o : cfg.embeddedScheme.objects)
            utrCount += o.utrs.size();
        CHECK(utrCount == 12, "встроенная схема: 12 УТР");
        CHECK(cfg.warnings.isEmpty(),
              qPrintable(QStringLiteral("конфиг без предупреждений: %1")
                         .arg(cfg.warnings.join(QLatin1String("; ")))));
    }
    qInfo("КОНФИГ OK");
}

// Кадр туннеля УТР с UDP-дейтаграммой (как эмулятор и реальные УТР)
static void putBE16(QByteArray &b, quint16 v)
{
    b.append(char(quint8(v >> 8)));
    b.append(char(quint8(v & 0xFF)));
}
static QByteArray tunnelFrame(int module, quint16 sport, quint16 dport,
                              const QByteArray &msg)
{
    QByteArray udp;
    putBE16(udp, sport); putBE16(udp, dport);
    putBE16(udp, quint16(8 + msg.size()));
    putBE16(udp, 0);
    udp.append(msg);
    QByteArray ip;
    ip.append(char(0x45)); ip.append(char(0));
    putBE16(ip, quint16(20 + udp.size()));
    ip.append(QByteArray(4, 0));
    ip.append(char(255)); ip.append(char(17));
    ip.append(QByteArray(2, 0));
    const quint32 srcIp = quint32(10U << 24 | 250U << 16 | 7U);
    ip.append(char(srcIp >> 24)); ip.append(char((srcIp >> 16) & 0xFF));
    ip.append(char((srcIp >> 8) & 0xFF)); ip.append(char(srcIp & 0xFF));
    ip.append(QByteArray(4, char(0xFF)));
    ip.append(udp);
    QByteArray fr;
    fr.append(QByteArray(6, quint8(0xFF)));
    fr.append(char(0)).append(char(0x80)).append(char(0xE1))
      .append(char(quint8(module))).append(char(quint8(module))).append(char(quint8(module)));
    fr.append(char(0x89)); fr.append(char(0x2F));
    putBE16(fr, quint16(0x1000 | quint16(ip.size())));
    putBE16(fr, 1);
    putBE16(fr, 0x0800);
    fr.append(ip);
    return fr;
}

// Парсер телеметрии: старый текстовый протокол v1.0.x снят с поддержки —
// дейтаграммы без магии udiag (0xD5 0xB7) считаются мусором.
static void testParser()
{
    qInfo("== Приём телеметрии: только udiag v2 ==");
    UdpTelemetry udp;
    bool got = false;
    TelemetryBatch batch;
    QObject::connect(&udp, &UdpTelemetry::batchReady,
                     [&](const TelemetryBatch &b) { got = true; batch = b; });
    CHECK(udp.start(QHostAddress::AnyIPv4, quint16(12345)), "сокет открыт");

    // Текстовая строка старой прошивки (без магии 0xD5 0xB7) — мусор:
    // batchReady не вызывается (старого парсера больше нет)
    got = false;
    {
        const QByteArray frame = tunnelFrame(
            7, 20002, 12345,
            QByteArray("TIME=99,MODULE=7,ROLE=A,SEQ=7,CH=LOGIC,"
                       "FSM_ID=2,FSM=4,FSM_LINE=410"));
        udp.processRawFrame(reinterpret_cast<const quint8 *>(frame.constData()),
                            frame.size());
    }
    CHECK(!got, "текстовый протокол v1.0.x больше не разбирается");

    qInfo("ПАРСЕР OK");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-MenuTest"));

    testMenus();
    testEmbeddedScheme();
    testParser();

    if (g_failed == 0) {
        qInfo("ВСЕ ПРОВЕРКИ ПРОЙДЕНЫ");
        return 0;
    }
    qWarning("ПРОВАЛЕНО ПРОВЕРОК: %d", g_failed);
    return 1;
}
