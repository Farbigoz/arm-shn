// Автотест Раунда 36 (замечания оператора):
//   1) Блок «Схема смены направления» — ЕДИНЫЙ: отдельный одноимённый
//      блок убран; на С/У он с реле Н/Ж (как была «Схема направления»),
//      переименование старых конфигов работает;
//   2) Названия блоков НЕ обрезаются: подпись блока разбивается на
//      строки по словам — текст читается целиком (ранее «Схема …вления»);
//   3) Вид «Мнемосхема упрощенная»: миниатюрные УТР — по числу УТР
//      схемы, состояние «в сети/нет данных», порты ВОЛС; блоки
//      внутренних схем рисуются и в этом виде (Раунд 37), а с Раунда 38 —
//      с той же геометрией (между УТР, BlocksTopOff..BlocksBotOff) и с
//      реле Н/Ж, как в полной; раскладка рядов учитывает «rows» (меню
//      «Вид» — больше/меньше рядов перегона); легенда — отдельным
//      рядом НИЖЕ перегона (не поверх рисунка), в границах sceneRect;
//   4) Копирование архива на USB: выборка часовых файлов по промежутку
//      (дата и время) — час берётся при пересечении с периодом,
//      соседние часы вне периода не берутся; журнал — по дням.
#include "ArchiveCopyDialog.h"
#include "AppState.h"
#include "SchemeConfig.h"
#include "SchemeView.h"
#include "TelemetryTypes.h"
#include "Theme.h"
#include "UtrMiniItem.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGraphicsSimpleTextItem>
#include <QRectF>
#include <QTemporaryDir>

#include <cstdio>

static int g_failed = 0;
static void check(const char *what, bool ok)
{
    printf("  %-58s %s\n", what, ok ? "OK" : "FAIL");
    if (!ok) ++g_failed;
}

// Часы архива за период — статическая функция отбора из диалога
// реализована приватно; проверяем через файлы: создаём каталоги
// и файлы часов, открываем диалог, меняем период, смотрим summary.
// Для этого теста нужна только выборка collectFiles — вынесем
// проверку через поведение диалога (текст «файлов: N»).

static void mkHour(const QString &root, const char *day, const char *hour,
                   const char *sub, qint64 size)
{
    QString rel = QLatin1String(day) + QLatin1Char('/') + QLatin1String(hour);
    if (sub && *sub)
        rel = QLatin1String(sub) + QLatin1Char('/') + rel;
    QDir d(root);
    d.mkpath(QFileInfo(QDir(root), rel).absolutePath());
    QFile f(QDir(root).filePath(rel));
    if (!f.open(QIODevice::WriteOnly))
        return;
    QByteArray b(size, '@');
    f.write(b);
    f.close();
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(false);
    app.setStyle(QStringLiteral("Fusion"));

    // --- 1) Блок «Схема смены направления»: единственный, с реле -------
    SchemeConfig cfg = SchemeConfig::defaultScheme();
    for (const SchemeObject &obj : cfg.objects) {
        int cnt = obj.innerBlocks.count(
            QStringLiteral("Схема смены направления"));
        if (obj.type == SchemeObject::SignalPoint) {
            check("С/У: блок «Схема смены направления» ровно один", cnt == 1);
        } else {
            check("станция: блок «Схема смены направления» ровно один",
                  cnt == 1);
        }
    }
    AppState state;
    state.setScheme(cfg);
    SchemeView view;
    view.rebuild(cfg, &state);
    // Реле Н/Ж — на блоке «Схема смены направления» (была «Схема
    // направления»): 5 С/У × 2 реле
    check("реле созданы только на С/У (5 × Ч+Н+Ж = 15)", view.relayLamps().size() == 15);

    // --- 2) Названия блоков не обрезаются ----------------------------------
    // Подписи блоков: перенос по словам, полное имя читается.
    // Ищем все текстовые элементы-подписи блоков на сцене.
    {
        const auto items = view.scene()->items();
        int full = 0, ellipsis = 0;
        for (QGraphicsItem *it : items) {
            auto *t = dynamic_cast<QGraphicsSimpleTextItem *>(it);
            if (!t)
                continue;
            const QString text = t->text();
            if (text.contains(QStringLiteral("Схема"))) {
                // полный текст (возможно, с переносом строки)
                if (text == QStringLiteral("Схема смены направления")
                    || text == QStringLiteral("Схемы извещения")
                    || text == QStringLiteral("Схема увязки кодовой АБ с ЭЦ")
                    || text.contains(QLatin1Char('\n')))
                    ++full;
                if (text.contains(QStringLiteral("…"))
                    || text == QStringLiteral("Схема"))
                    ++ellipsis;
            }
        }
        check("подписи блоков «Схема смены направления» — целиком "
              "(с переносом)", full >= 7);
        check("обрезанных подписей (…) нет", ellipsis == 0);
    }

    // --- 3) Вид «Мнемосхема упрощенная» ---------------------------------------
    view.setViewKind(SchemeView::ViewKind::Connections);
    check("вид переключён", view.viewKind()
          == SchemeView::ViewKind::Connections);
    {
        int expect = 0;
        for (const SchemeObject &obj : cfg.objects)
            expect += obj.utrs.size();
        check("мини-УТР по числу УТР схемы",
              view.miniItems().size() == expect);
        // Раунд 37: в упрощенном виде БЛОКИ схем тоже рисуются
        // (колонны, как в полной мнемосхеме)
        int blockLabels = 0;
        for (QGraphicsItem *it : view.scene()->items()) {
            auto *t = dynamic_cast<QGraphicsSimpleTextItem *>(it);
            if (t && (t->text().contains(QStringLiteral("Схема"))
                      || t->text().contains(QStringLiteral("Схемы"))))
                ++blockLabels;
        }
        check("блоки схем рисуются и в упрощенном виде",
              blockLabels >= 7);
        // Раунд 38: реле Н/Ж в упрощенном виде — ТАК ЖЕ, как в полной
        check("реле Н/Ж создаются и в упрощенном виде (как в полной)",
              view.relayLamps().size() == 15);
        // Легенда — ниже перегона: правый край легенды левее правого
        // края СЦЕНЫ, верх легенды ниже последнего ряда объектов
        // (проверка «не поверх рисунка» — по пересечению с мини-УТР)
        {
            const QRectF lr = view.legendRect();
            bool overlap = false;
            for (auto it = view.miniItems().begin();
                 it != view.miniItems().end(); ++it) {
                const UtrMiniItem *m = it.value();
                const QRectF card(m->x(), m->y(),
                                  UtrMiniItem::W, UtrMiniItem::H);
                if (lr.intersects(card))
                    overlap = true;
            }
            check("легенда не накладывается на мини-УТР", !overlap);
        }
        // Состояние мини-УТР: без данных — «нет данных», у живого —
        // «в сети» (проверим состояние после refreshAll с живым УТР)
        bool anyAlive = false;
        for (auto it = view.miniItems().begin();
             it != view.miniItems().end(); ++it)
            anyAlive = anyAlive || it.value()->isAlive();
        check("мини-УТР: до данных все «нет данных»",
              view.miniItems().size() > 0 && !anyAlive);
        // Легенда в границах сцены
        const QRectF sr = view.scene()->sceneRect();
        const QRectF lr = view.legendRect();
        check("легенда в границах сцены (мини-вид)",
              !lr.isNull() && sr.left() <= lr.left()
              && lr.right() <= sr.right() && sr.top() <= lr.top()
              && lr.bottom() <= sr.bottom());
    }
    // Раунд 38: в упрощенном виде настраивается и число рядов перегона
    view.setViewKind(SchemeView::ViewKind::Connections);
    view.setRows(3);
    check("упрощенный вид: setRows применён", view.rows() == 3);
    {
        // рамок объектов должно стать больше (7 объектов по 3 рядам)
        int frames = 0;
        for (QGraphicsItem *it : view.scene()->items())
            if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it))
                if (pi->pen().style() == Qt::DashLine)
                    ++frames;
        check("упрощенный вид: 3 ряда — рамок объектов больше (>=3)",
              frames >= 3);
    }

    // Обратно в ПОЛНУЮ мнемосхему: реле Н/Ж снова создаются
    view.setViewKind(SchemeView::ViewKind::Mnemo);
    view.setRows(0);   // авто-раскладка, как было
    {
        check("возврат в полную мнемосхему: реле снова созданы",
              view.relayLamps().size() == 15);
    }

    // --- 4) Копирование архива: выборка по промежутку -----------------------
    QTemporaryDir dir;
    check("временный каталог создан", dir.isValid());
    {
        // Архив: 19.11 — часы 10..14 (umrec с меткой 10h), журнал 19.11
        const QString root = dir.path();
        mkHour(root, "2026-11-19", "10h.utrar", nullptr, 100);
        mkHour(root, "2026-11-19", "11h.utrar", nullptr, 100);
        mkHour(root, "2026-11-19", "12h.utrar", nullptr, 100);
        mkHour(root, "2026-11-19", "13h.utrar", nullptr, 100);
        mkHour(root, "2026-11-19", "14h.utrar", nullptr, 100);
        mkHour(root, "2026-11-19", "10h.umrec", "umrec", 200);
        mkHour(root, "2026-11-19", "10h.umrec.marks.json", "umrec", 50);
        mkHour(root, "2026-11-20", "09h.utrar", nullptr, 100);
        QDir(root).mkpath(QStringLiteral("journal"));
        {
            QFile j(QDir(root).filePath(
                QStringLiteral("journal/journal-2026-11-19.log")));
            j.open(QIODevice::WriteOnly);
            j.write(QByteArray(300, 'j'));
            j.close();
        }

        // Период 11:30 — 13:30 19.11: часы 11,12,13 (не 10 и не 14),
        // umrec 10h — вне (10-й час), журнал 19.11 — внутри
        ArchiveCopyDialog dlg(root);
        dlg.setFromTo(QDateTime(QDate(2026, 11, 19), QTime(11, 30)),
                      QDateTime(QDate(2026, 11, 19), QTime(13, 30)));
        const int n = dlg.selectedFileCount();
        check("за 11:30–13:30: 3 файла архива + журнал (4)", n == 4);
        check("список файлов диалога не пуст", n > 0);

        // Тот же период на день позже: только журнал нет → 0
        dlg.setFromTo(QDateTime(QDate(2026, 11, 21), QTime(0, 0)),
                      QDateTime(QDate(2026, 11, 21), QTime(23, 0)));
        check("за период без данных: 0 файлов",
              dlg.selectedFileCount() == 0);

        // Целые сутки 19.11: 5 utrar + 2 umrec-файла + журнал = 8
        dlg.setFromTo(QDateTime(QDate(2026, 11, 19), QTime(0, 0)),
                      QDateTime(QDate(2026, 11, 19), QTime(23, 59)));
        check("за сутки 19.11: 8 файлов (5+2+журнал)",
              dlg.selectedFileCount() == 8);
    }

    if (g_failed == 0) {
        printf("ROUND36: OK\n");
        return 0;
    }
    printf("ROUND36: FAILED (%d)\n", g_failed);
    return 1;
}
