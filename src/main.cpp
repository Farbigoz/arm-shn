// АРМ-ШН: рабочее место электромеханика СЦБ для мониторинга устройств УТР
// на перегоне с ЧКАБ (Ст. Новая — Ст. Маккавеево).
//
// Запуск:
//   arm_shn                        — последняя (или встроенная) схема
//   arm_shn <файл.json>            — схема перегона из JSON
//   arm_shn --scheme <файл.json>   — то же самое
//   arm_shn --config arm-shn.json  — ЕДИНЫЙ конфигурационный файл
//                                     (сеть, схема перегона, цепи, архив,
//                                     оформление — всё в одном файле;
//                                     то же — меню «Файл → Загрузить
//                                     конфигурацию…» на лету)
// Дополнительные режимы (для документации и проверки):
//   --render <out.png> — снять мнемосхему с демо-данными в PNG и выйти
//   --render-size WxH  — размер снимка (по умолчанию 2800x1900)
#include "MainWindow.h"
#include "AppConfig.h"
#include "AppState.h"
#include "SchemeConfig.h"
#include "TelemetryTypes.h"
#include "Theme.h"

#include <QApplication>

#include "Version.h"
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDateTime>
#include <QDir>
#include <QImage>
#include <QPalette>
#include <QSettings>
#include <QStyleFactory>
#include <QObject>
#include <QTimer>
#include <QVector>
#include <QSocketNotifier>

#include <functional>
#ifdef Q_OS_UNIX
#include <csignal>
#include <cstring>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace {

// Демонстрационная телеметрия для снимка мнемосхемы (--render):
// все УТР «живые», каналы в характерных состояниях.
void injectDemoData(AppState *state)
{
    static int tick = 0;
    ++tick;
    const QList<int> modules = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    for (int m : modules) {
        utr::UtrData d;
        d.module = m;
        d.lastUpdateMs = state->nowMs();
        d.packets = 1500 + m * 7;
        d.seqLost = (m == 5) ? 3 : 0;
        d.hasLogic = true;
        d.fsm = 2; d.fsmLine = 400 + m;
        // udiag v1.0.3: счётчики сбросов синхронизации и сторож
        d.hasResets = true;
        d.rstLocal = quint32(m % 3);
        d.rstRemote = (m == 5) ? 2 : 0;
        d.rstDone = quint32(m % 3) + ((m == 5) ? 2 : 0);
        d.wdState = 2;
        d.lockCnt = (m == 9) ? 1 : 0;
        for (int c = 0; c < utr::ChCount; ++c) {
            utr::ChannelData &ch = d.ch[c];
            ch.seq = 900 + c + tick;
            ch.devTime = 3600u * 1000u + quint32(m * 100 + c);
            ch.halStatus = ch.ethStatus = utr::StNone;
            ch.halState = ch.ethState = ch.state = 0;
            // демо-данные «собраны из udiag v1.0.4» — поля ETH шлёт
            // условная прошивка; АРМу достаточно hasEth для 2CPU
            ch.hasEth = true;
            const int variant = (m + c) % 6;
            switch (variant) {
                case 0: // +напряжение, считывает
                    ch.pvsA = ch.pvsB = true;
                    ch.state = ch.halState = ch.ethState = 1;
                    ch.halStatus = ch.ethStatus = utr::StPosU;
                    break;
                case 1: // −напряжение, формирует
                    ch.nvsA = ch.nvsB = true;
                    ch.state = ch.halState = ch.ethState = 8;
                    ch.halStatus = ch.ethStatus = utr::StNegU;
                    ch.ld = true;
                    break;
                case 2: // +ток малый
                    ch.pvsA = ch.pvsB = true;
                    ch.adcA = ch.adcB = 120; ch.hasAdc = true;
                    ch.state = ch.halState = ch.ethState = 3;
                    ch.halStatus = ch.ethStatus = utr::StPosILo;
                    break;
                case 3: // −ток большой
                    ch.nvsA = ch.nvsB = true;
                    ch.adcA = ch.adcB = -420; ch.hasAdc = true;
                    ch.state = ch.halState = ch.ethState = 12;
                    ch.halStatus = ch.ethStatus = utr::StNegIHi;
                    break;
                case 4: // шунт
                    ch.shnt = true;
                    ch.setup = utr::SuShnt;
                    ch.adcA = ch.adcB = 60; ch.hasAdc = true;
                    break;
                default: // покой
                    break;
            }
            // К/ОК и Н/ОН снабжены АЦП
            if (c <= 1 && !ch.hasAdc) {
                ch.adcA = ch.adcB = 0;
                ch.hasAdc = true;
            }
        }
        // УТР с адресом 5: расхождение процессоров для демонстрации
        if (m == 5) {
            d.ch[utr::ChKOk].ethStatus = utr::StNone;
            d.ch[utr::ChKOk].ethState = 0;
        }
        state->applyArchived(d, state->nowMs());
    }
}


void applyStyle(QApplication &app, bool light)
{
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    // Базовый шрифт — семейство с гарантированной кириллицей
    QFont uiFont(Theme::uiFamily());
    uiFont.setPointSize(9);
    app.setFont(uiFont);
    app.setPalette(Theme::appPalette(light));
}

} // namespace

#ifdef Q_OS_UNIX
// Сигналы остановки → цикл событий Qt (self-pipe: в обработчике сигнала
// можно только write(); дальше QSocketNotifier в GUI-потоке)
static int s_sigFd[2] = {-1, -1};
static void onQuitSignal(int)
{
    const char c = 1;
    if (::write(s_sigFd[0], &c, 1) < 0) {
        // буфер полон — сигнал уже ждёт обработки
    }
}
static void installQuitSignals(std::function<void()> onQuit)
{
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, s_sigFd) != 0)
        return;
    auto *sn = new QSocketNotifier(s_sigFd[1], QSocketNotifier::Read,
                                   QCoreApplication::instance());
    QObject::connect(sn, &QSocketNotifier::activated, sn, [sn, onQuit]() {
        char c;
        if (::read(s_sigFd[1], &c, 1) < 0) {}
        sn->setEnabled(false);   // один раз
        onQuit();
    });
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = onQuitSignal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGHUP, &sa, nullptr);
}
#else
static void installQuitSignals(std::function<void()>) {}
#endif

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN"));
    QApplication::setApplicationVersion(armShnVersionFull());

    // Путь конфигурационного файла (для выбора темы до создания окна)
    QCommandLineParser preParser;
    QCommandLineOption preConfigOpt(QStringLiteral("config"),
        QString(), QStringLiteral("файл"));
    preParser.addOption(preConfigOpt);
    preParser.parse(app.arguments());

    // Тема оформления: выбор оператора (настройки приложения) имеет
    // приоритет; иначе — тема из конфигурационного файла (ui.theme)
    bool lightTheme = false;
    QSettings settings;
    if (settings.contains(QStringLiteral("ui/light")))
        lightTheme = settings.value(QStringLiteral("ui/light")).toBool();
    else {
        const AppConfig pre = AppConfig::load(
            preParser.isSet(preConfigOpt) ? preParser.value(preConfigOpt)
                                           : QString());
        if (pre.hasTheme)
            lightTheme = pre.themeLight;
    }
    Theme::setLight(lightTheme);
    applyStyle(app, lightTheme);

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("АРМ-ШН — мониторинг устройств УТР на перегоне"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption schemeOpt(
        { QStringLiteral("s"), QStringLiteral("scheme") },
        QStringLiteral("файл JSON со схемой перегона"),
        QStringLiteral("файл"));
    parser.addOption(schemeOpt);
    QCommandLineOption renderOpt(QStringLiteral("render"),
        QStringLiteral("снять мнемосхему с демо-данными в PNG и выйти"),
        QStringLiteral("файл"));
    parser.addOption(renderOpt);
    // v1.0.5 (П3): снимок УПРОЩЁННОЙ мнемосхемы с параметрами
    QCommandLineOption renderMiniOpt(QStringLiteral("render-mini"),
        QStringLiteral("снимок упрощенной мнемосхемы (с --render)"));
    parser.addOption(renderMiniOpt);
    QCommandLineOption renderFullOpt(QStringLiteral("render-full"),
        QStringLiteral("снимок полной мнемосхемы (с --render), независимо от выбранного вида"));
    parser.addOption(renderFullOpt);
    QCommandLineOption renderCompactOpt(QStringLiteral("render-compact"),
        QStringLiteral("упрощенная мнемосхема со скрытыми подключениями"));
    parser.addOption(renderCompactOpt);
    QCommandLineOption renderRowsOpt(QStringLiteral("render-rows"),
        QStringLiteral("число рядов компоновки для снимка (0 — авто)"));
    parser.addOption(renderRowsOpt);
    QCommandLineOption renderSizeOpt(QStringLiteral("render-size"),
        QStringLiteral("размер снимка, например 2800x1900"),
        QStringLiteral("WxH"));
    parser.addOption(renderSizeOpt);
    QCommandLineOption winShotOpt(QStringLiteral("window-shot"),
        QStringLiteral("снять всё окно (тулбар, схема, статусбар) в PNG и выйти"),
        QStringLiteral("файл"));
    parser.addOption(winShotOpt);
    QCommandLineOption hideBlocksOpt(QStringLiteral("hide-blocks"),
        QStringLiteral("скрыть подключение: без блоков схем, УТР компактно "
                       "(для снимков и проверки)"));
    parser.addOption(hideBlocksOpt);
    QCommandLineOption configOpt(QStringLiteral("config"),
        QStringLiteral("Единый конфигурационный файл (сеть, схема перегона, "
                       "цепи, индикация, архив, оформление)"),
        QStringLiteral("файл"));
    parser.addOption(configOpt);
    QCommandLineOption themeOpt(QStringLiteral("theme"),
        QStringLiteral("тема оформления снимка: dark или light"),
        QStringLiteral("тема"));
    parser.addOption(themeOpt);
    QCommandLineOption recordOpt(QStringLiteral("record"),
        QStringLiteral("автоматическая запись архива из сети N секунд "
                       "без участия оператора (0 — до остановки)"),
        QStringLiteral("сек"));
    parser.addOption(recordOpt);
    QCommandLineOption pbTestOpt("playback-test",
        QStringLiteral("автотест воспроизведения: открыть файл архива, "
                       "перемотать и проиграть на максимальной скорости"),
        QStringLiteral("файл"));
    parser.addOption(pbTestOpt);
    parser.addPositionalArgument(
        QStringLiteral("схема"),
        QStringLiteral("файл JSON со схемой перегона (как позиционный "
                       "аргумент)"));
    parser.process(app);

    // Явно заданная тема (для снимков и проверки светлого оформления)
    if (parser.isSet(themeOpt)) {
        lightTheme = parser.value(themeOpt).compare(
            QStringLiteral("light"), Qt::CaseInsensitive) == 0;
        Theme::setLight(lightTheme);
        applyStyle(app, lightTheme);
    }

    MainWindow w(parser.isSet(configOpt)
                 ? parser.value(configOpt) : QString());

    // systemctl stop/restart (SIGTERM), Ctrl+C (SIGINT), SIGHUP: штатное
    // закрытие — как закрытие окна (архив дописывается с индексом, сеть
    // закрывается, реле выключается в деструкторе)
    installQuitSignals([&w, &app]() {
        qInfo("Получен сигнал остановки — штатное завершение");
        w.close();
        app.quit();
    });

    // «Скрыть подключение» ключом командной строки (для снимков)
    if (parser.isSet(hideBlocksOpt))
        w.setHideBlocks(true);

    QString schemeArg = parser.value(schemeOpt);
    if (schemeArg.isEmpty() && !parser.positionalArguments().isEmpty())
        schemeArg = parser.positionalArguments().first();
    if (!schemeArg.isEmpty())
        w.loadSchemeFromArg(schemeArg);

    // Режим снимка: демо-данные и сохранение PNG без открытия окна
    if (parser.isSet(renderOpt)) {
        const QString sizeStr = parser.value(renderSizeOpt);
        int rw = 2800, rh = 1900;
        if (!sizeStr.isEmpty()) {
            const int x = sizeStr.indexOf('x');
            if (x > 0) {
                rw = sizeStr.left(x).toInt();
                rh = sizeStr.mid(x + 1).toInt();
                if (rw < 200) rw = 2800;
                if (rh < 100) rh = 1900;
            }
        }
        if (parser.isSet(renderMiniOpt))
            w.setViewKindForRender(SchemeView::ViewKind::Connections);
        if (parser.isSet(renderFullOpt))
            w.setViewKindForRender(SchemeView::ViewKind::Mnemo);
        if (parser.isSet(renderCompactOpt))
            w.setCompactForRender(true);
        if (parser.isSet(renderRowsOpt))
            w.setRowsForRender(parser.value(renderRowsOpt).toInt());
        injectDemoData(w.appState());
        const QImage img = w.renderSchemeToImage(QSize(rw, rh));
        const QString out = parser.value(renderOpt);
        if (img.save(out))
            qInfo("Снимок мнемосхемы сохранён: %s",
                  QDir::toNativeSeparators(out).toUtf8().constData());
        else
            qWarning("Не удалось сохранить снимок %s",
                     QDir::toNativeSeparators(out).toUtf8().constData());
        return 0;
    }

    // Снимок всего окна: тулбар + мнемосхема + статусбар (для проверки
    // оформления без запуска полноценного сеанса)
    if (parser.isSet(winShotOpt)) {
        const QString out = parser.value(winShotOpt);
        injectDemoData(w.appState());
        {
            // размер окна — из --render-size (по умолчанию 1500x900)
            int ww = 1500, wh = 900;
            const QString sz = parser.value(renderSizeOpt);
            const int xi = sz.indexOf('x');
            if (xi > 0) {
                ww = qMax(400, sz.left(xi).toInt());
                wh = qMax(300, sz.mid(xi + 1).toInt());
            }
            w.resize(ww, wh);
        }
        w.show();
        QTimer::singleShot(2500, &app, [&w, &app, out]() {
            const QPixmap pm = w.grab();
            if (pm.save(out))
                qInfo("Снимок окна сохранён: %s",
                      QDir::toNativeSeparators(out).toUtf8().constData());
            else
                qWarning("Не удалось сохранить снимок окна");
            app.quit();
        });
        return app.exec();
    }

    // Автотест воспроизведения архива: открыть, перемотать к середине,
    // проиграть на ×50 и завершиться по достижении конца файла.
    if (parser.isSet(pbTestOpt)) {
        const QString file = parser.value(pbTestOpt);
        QString err;
        auto *pb = w.appState()->playback();
        if (!pb->open(file, &err)) {
            qWarning("Не удалось открыть архив: %s", err.toUtf8().constData());
            return 1;
        }
        qInfo("Архив открыт: %s, записи %lld...%lld",
             qPrintable(file),
             (long long)pb->minTime(), (long long)pb->maxTime());
        quint64 lastPrint = 0;
        QObject::connect(pb, &PlaybackDriver::positionChanged,
                         &w, [&](quint64 wallMs) {
            if (wallMs - lastPrint >= 1000 || wallMs == pb->maxTime()) {
                lastPrint = wallMs;
                qInfo("  позиция: %s",
                      QDateTime::fromMSecsSinceEpoch(qint64(wallMs))
                          .toString(QStringLiteral("HH:mm:ss.zzz"))
                          .toUtf8().constData());
            }
        });
        pb->seekTo(pb->minTime() + (pb->duration() / 2));
        qInfo("Перемотка к середине выполнена, старт ×50");
        pb->setSpeed(50.0);
        pb->play();
        // Завершение по концу файла (или по сигналу закрытия)
        QObject::connect(pb, &PlaybackDriver::stopped, &app,
                         &QCoreApplication::quit, Qt::QueuedConnection);
        QObject::connect(pb, &PlaybackDriver::reachedEnd, &app,
                         &QCoreApplication::quit, Qt::QueuedConnection);
        // страховка по времени (даже ×50 может занять долго)
        QTimer::singleShot(120000, &app, &QCoreApplication::quit);
        return app.exec();
    }

    // Режим автоматической записи архива из сети
    if (parser.isSet(recordOpt)) {
        const int secs = parser.value(recordOpt).toInt();
        w.startAutoRecord();
        if (secs > 0)
            QTimer::singleShot(secs * 1000, &app, &QCoreApplication::quit);
    } else {
        w.show();
    }
    return app.exec();
}
