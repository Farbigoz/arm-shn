// Геометрия мнемосхемы (регрессия «легенда недостижима при увеличении»):
//   1) мини-легенда на схеме ВСЕГДА внутри sceneRect — полосы прокрутки
//      не выходят за границы сцены, и торчащая за них легенда была бы
//      недостижима даже прокруткой при увеличении схемы (замечание
//      оператора). Проверяется для всех раскладок: автоматически
//      («змейка»), 1 ряд, 3 ряда и режим «скрыть подключение»;
//   2) крупный снимок элемента УТР — у строки «ПИТ ±24 В» значок
//      батареи с клеммой (возвращён по замечанию оператора), в каналах
//      напряжения — только знаки без корпуса.

#include "AppState.h"
#include "SchemeConfig.h"
#include "SchemeView.h"
#include "TelemetryTypes.h"
#include "Theme.h"
#include "UtrItem.h"

#include <QApplication>
#include <QDateTime>
#include <QImage>
#include <QPainter>
#include <QRectF>

#include <cstdio>

static int g_failed = 0;
#define CHECK(cond, msg)                                        \
    do {                                                        \
        if (!(cond)) {                                          \
            qWarning("ОШИБКА: %s (строка %d)", msg, __LINE__);  \
            ++g_failed;                                         \
        }                                                       \
    } while (false)

// Одна проверка: построить схему с заданным числом рядов и убедиться,
// что легенда целиком внутри sceneRect (и по горизонтали, и по вертикали).
static void checkLegendInside(SchemeView &view, AppState &state,
                              int rows, bool compact, const char *tag)
{
    SchemeConfig cfg = SchemeConfig::defaultScheme();
    if (rows > 0)
        cfg.rows = rows;
    state.setScheme(cfg);
    view.setCompact(compact);        // при смене — перестройка
    view.rebuild(cfg, &state);

    const QRectF sr = view.scene()->sceneRect();
    const QRectF lr = view.legendRect();
    // v1.2: легенда на схеме не рисуется (отдельное окно «Вид →
    // Легенда обозначений…») — область легенды пуста
    const bool inside = lr.isNull();
    printf("%-28s sceneRect [%.0f..%.0f x %.0f..%.0f], "
           "legend [%.0f..%.0f x %.0f..%.0f] — %s\n",
           tag, sr.left(), sr.right(), sr.top(), sr.bottom(),
           lr.left(), lr.right(), lr.top(), lr.bottom(),
           inside ? "легенды на схеме нет (окно)" : "ЛЕГЕНДА НА СХЕМЕ!");
    CHECK(inside, "легенда — в отдельном окне, не на схеме");
}

// Крупный снимок элемента УТР с живыми данными (батарея у ПИТ, знаки
// и резисторы в каналах) — для визуальной проверки.
static void renderUtrCloseup(const QString &outPath)
{
    UtrItem item(1, QStringLiteral("УТР 1"), true);
    utr::UtrData d;
    d.module = 1;
    d.lastUpdateMs = quint64(QDateTime::currentMSecsSinceEpoch());
    d.packets = 1482;
    // К/ОК: положительное напряжение, считывает, малый ток, шунт
    d.ch[utr::ChKOk].pvsA = true;
    d.ch[utr::ChKOk].state = 1;
    d.ch[utr::ChKOk].adcA = -72;
    d.ch[utr::ChKOk].hasAdc = true;
    d.ch[utr::ChKOk].halStatus = utr::StPosU;
    d.ch[utr::ChKOk].ethStatus = utr::StPosU;
    d.ch[utr::ChKOk].setup = utr::SuShnt;
    d.ch[utr::ChKOk].shnt = true;
    // Н/ОН: отрицательное, формирует, большой ток
    d.ch[utr::ChNOn].nvsA = true;
    d.ch[utr::ChNOn].state = 8;
    d.ch[utr::ChNOn].adcA = 415;
    d.ch[utr::ChNOn].hasAdc = true;
    d.ch[utr::ChNOn].halStatus = utr::StNegIHi;
    d.ch[utr::ChNOn].ethStatus = utr::StNegIHi;
    // И/ОИ: покой
    // ЗС/ОЗС: положительное, балласт
    d.ch[utr::ChZsOzs].pvsA = true;
    d.ch[utr::ChZsOzs].rawPvs = true;
    d.ch[utr::ChZsOzs].setup = utr::SuPosBlst;
    d.ch[utr::ChZsOzs].blst = true;
    for (int i = 0; i < utr::ChCount; ++i)
        d.ch[i].devTime = 3600u * 1000u * 7u + 42u * 60u * 1000u;

    SchemeSettings s;
    item.setUtrData(d, true, s);

    const double scale = 2.6;
    QImage img(int((UtrItem::W + 60) * scale),
               int((UtrItem::H + 10) * scale),
               QImage::Format_ARGB32);
    img.fill(Theme::Bg);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.scale(scale, scale);
    p.translate(30, 2);
    item.paint(&p, nullptr, nullptr);
    p.end();
    if (img.save(outPath))
        printf("снимок УТР крупно: %s\n", qPrintable(outPath));
    else
        qWarning("не удалось сохранить %s", qPrintable(outPath));
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-GeomTest"));
    Theme::setLight(false);

    const QString out = app.arguments().value(
        1, QStringLiteral("/home/z/my-project/render_utr_battery.png"));

    SchemeView view;
    AppState state;
    checkLegendInside(view, state, 0, false, "авто (змейка):");
    checkLegendInside(view, state, 1, false, "1 ряд:");
    checkLegendInside(view, state, 3, false, "3 ряда:");
    checkLegendInside(view, state, 0, true,  "скрыть подключение:");

    renderUtrCloseup(out);

    if (g_failed == 0) {
        printf("SCHEME GEOM: OK\n");
        return 0;
    }
    printf("SCHEME GEOM: FAILED (%d)\n", g_failed);
    return 1;
}
