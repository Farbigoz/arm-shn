// Автотест сохранения/восстановления компоновки панелей (журнал,
// диагностика, архив) и кнопок-переключателей (п.1):
//   1) скрытие/показ панелей кнопками тулбара;
//   2) компоновка (видимость панелей) сохраняется при закрытии окна
//      и восстанавливается при следующем запуске.

#include "MainWindow.h"
#include "AppState.h"
#include "SchemeView.h"
#include "UtrItem.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDockWidget>
#include <QGraphicsScene>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSet>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>

#include <cstdio>

static QDockWidget *dockOf(MainWindow *w, const char *name)
{
    const auto docks = w->findChildren<QDockWidget *>();
    for (QDockWidget *d : docks)
        if (d->objectName() == QLatin1String(name))
            return d;
    return nullptr;
}

static QToolButton *btnByTooltip(MainWindow *w, const QString &tip)
{
    const auto btns = w->findChildren<QToolButton *>();
    for (QToolButton *b : btns)
        if (b->toolTip().contains(tip))
            return b;
    return nullptr;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-LayoutTest"));

    if (app.arguments().size() < 2) {
        qWarning("usage: layout_test <config.json> [config-playback.json]");
        return 2;
    }
    QSettings().clear();   // чистый старт

    bool ok = true;

    // --- Сеанс 1: переключить панели и закрыть окно ---------------------
    {
        MainWindow w(app.arguments().at(1));
        w.show();
        app.processEvents();

        QDockWidget *journal = dockOf(&w, "dockJournal");
        QDockWidget *details = dockOf(&w, "dockDetails");
        QDockWidget *playback = dockOf(&w, "dockPlayback");
        QDockWidget *archLog = dockOf(&w, "dockJournalArchive");
        if (!journal || !details || !playback || !archLog) {
            qWarning("ОШИБКА: не найдены док-панели (journal=%p details=%p "
                     "playback=%p archLog=%p)",
                     (void *)journal, (void *)details,
                     (void *)playback, (void *)archLog);
            return 3;
        }

        // Кнопки-переключатели существуют и отражают видимость
        QToolButton *bJournal = btnByTooltip(&w, QStringLiteral("Журнал"));
        QToolButton *bDiag = btnByTooltip(&w, QStringLiteral("Диагностика"));
        QToolButton *bArchive = btnByTooltip(&w, QStringLiteral("архива"));
        if (!bJournal || !bDiag || !bArchive) {
            qWarning("ОШИБКА: не найдены кнопки-переключатели");
            return 4;
        }
        if (!bJournal->isCheckable() || !bDiag->isCheckable()
            || !bArchive->isCheckable()) {
            qWarning("ОШИБКА: кнопки не являются переключателями");
            ok = false;
        }
        if (!bJournal->isChecked() || !bDiag->isChecked()) {
            qWarning("ОШИБКА: исходное состояние кнопок неверно "
                     "(журнал=%d диагностика=%d)",
                     int(bJournal->isChecked()), int(bDiag->isChecked()));
            ok = false;
        }

        // Переключения: закрыть журнал, открыть архив
        bJournal->click();      // закрыть журнал
        bArchive->click();     // открыть архив
        app.processEvents();
        if (!journal->isHidden()) {
            qWarning("ОШИБКА: журнал не закрылся кнопкой");
            ok = false;
        }
        if (bJournal->isChecked()) {
            qWarning("ОШИБКА: кнопка журнала осталась нажатой");
            ok = false;
        }
        if (playback->isHidden()) {
            qWarning("ОШИБКА: архив не открылся кнопкой");
            ok = false;
        }
        if (!bArchive->isChecked()) {
            qWarning("ОШИБКА: кнопка архива не нажалась");
            ok = false;
        }
        qInfo("сеанс 1: журнал закрыт кнопкой, архив открыт кнопкой — ок");

        // Закрытие окна сохраняет компоновку
        w.close();   // → closeEvent → saveState
        app.processEvents();
        if (!QSettings().contains(QStringLiteral("window/state"))) {
            qWarning("ОШИБКА: компоновка не сохранена (window/state)");
            ok = false;
        }
    }

    // --- Сеанс 2: компоновка восстановлена --------------------------------
    {
        MainWindow w(app.arguments().at(1));
        w.show();
        app.processEvents();

        QDockWidget *journal = dockOf(&w, "dockJournal");
        QDockWidget *playback = dockOf(&w, "dockPlayback");
        QToolButton *bJournal = btnByTooltip(&w, QStringLiteral("Журнал"));
        QToolButton *bArchive = btnByTooltip(&w, QStringLiteral("архива"));

        if (!journal->isHidden()) {
            qWarning("ОШИБКА: журнал не восстановлен скрытым");
            ok = false;
        } else {
            qInfo("сеанс 2: журнал скрыт (компоновка восстановлена)");
        }
        if (playback->isHidden()) {
            qWarning("ОШИБКА: панель архива не восстановлена видимой");
            ok = false;
        } else {
            qInfo("сеанс 2: панель архива видима (компоновка восстановлена)");
        }
        if (bJournal && bJournal->isChecked()) {
            qWarning("ОШИБКА: кнопка журнала не синхронизирована (нажата)");
            ok = false;
        }
        if (bArchive && !bArchive->isChecked()) {
            qWarning("ОШИБКА: кнопка архива не синхронизирована (не нажата)");
            ok = false;
        }

        // Повторное открытие журнала кнопкой
        if (bJournal) {
            bJournal->click();
            app.processEvents();
            if (journal->isHidden()) {
                qWarning("ОШИБКА: журнал не открылся повторно");
                ok = false;
            }
        }
        w.close();
    }

    // --- Сеанс 3: журнал архива при воспроизведении ------------------------
    if (app.arguments().size() >= 3) {
        MainWindow w(app.arguments().at(2));
        w.show();
        app.processEvents();
        QDockWidget *archLog = dockOf(&w, "dockJournalArchive");
        if (!archLog) {
            qWarning("ОШИБКА: журнал архива не найден");
            return 6;
        }
        if (!archLog->isHidden()) {
            qWarning("ОШИБКА: журнал архива виден до воспроизведения");
            ok = false;
        }
        // Открыть воспроизведение через панель архива (первый файл)
        const auto trees = w.findChildren<QTreeWidget *>();
        QTreeWidget *tree = trees.isEmpty() ? nullptr : trees.first();
        if (!tree) {
            qWarning("ОШИБКА: дерево архива не найдено");
            return 7;
        }
        QTreeWidgetItem *first = nullptr;
        for (int i = 0; i < tree->topLevelItemCount() && !first; ++i)
            for (int k = 0; k < tree->topLevelItem(i)->childCount(); ++k) {
                QTreeWidgetItem *c = tree->topLevelItem(i)->child(k);
                if (!c->data(0, Qt::UserRole).isNull()) { first = c; break; }
            }
        if (first) {
            tree->setCurrentItem(first);
            // Двойной щелчок по элементу дерева — itemActivated
            emit tree->itemActivated(first, 0);
            app.processEvents();
            if (w.appState()->isPlaybackMode()) {
                if (archLog->isHidden()) {
                    qWarning("ОШИБКА: журнал архива не открылся при "
                             "воспроизведении");
                    ok = false;
                } else {
                    qInfo("сеанс 3: журнал архива открыт автоматически");
                }
                // События воспроизведения — во втором журнале, а не в основном
                const auto logs = w.findChildren<QPlainTextEdit *>();
                QString archText, mainText;
                for (QPlainTextEdit *e : logs) {
                    if (e->parentWidget()
                        && e->parentWidget()->objectName()
                               == QLatin1String("dockJournalArchive"))
                        archText = e->toPlainText();
                    else if (e->parentWidget()
                             && e->parentWidget()->objectName()
                                    == QLatin1String("dockJournal"))
                        mainText = e->toPlainText();
                }
                if (!archText.contains(QStringLiteral(
                        "Воспроизведение архива начато"))) {
                    qWarning("ОШИБКА: сообщение о начале воспроизведения "
                             "не попало в журнал архива");
                    ok = false;
                } else {
                    qInfo("сеанс 3: события воспроизведения — в журнале "
                          "архива");
                }
                if (mainText.contains(QStringLiteral(
                        "Воспроизведение архива начато"))) {
                    qWarning("ОШИБКА: события воспроизведения попали "
                             "в основной журнал");
                    ok = false;
                }
                // Запись при этом продолжается
                if (!w.appState()->isRecording()) {
                    qWarning("ОШИБКА: запись остановлена при воспроизведении "
                             "(MainWindow)");
                    ok = false;
                } else {
                    qInfo("сеанс 3: запись продолжается при воспроизведении");
                }
                w.appState()->playback()->close();
                app.processEvents();
                // Вместе с архивом закрывается и его журнал
                if (!archLog->isHidden()) {
                    qWarning("ОШИБКА: журнал архива не закрылся вместе "
                             "с архивом");
                    ok = false;
                } else {
                    qInfo("сеанс 3: журнал архива закрыт вместе с архивом");
                }
            } else {
                qWarning("ПРОПУСК: воспроизведение не началось "
                         "(пустой архив?)");
            }
        } else {
            qInfo("ПРОПУСК сеанса 3: в архиве нет файлов");
        }
        w.close();
    }

    // --- Сеанс 4: «Скрыть подключение» и щелчок по УТР ----------------------
    {
        MainWindow w(app.arguments().at(1));
        w.show();
        app.processEvents();

        auto *view = w.findChild<SchemeView *>();
        if (!view) {
            qWarning("ОШИБКА: мнемосхема не найдена");
            return 8;
        }

        // Кнопка «Скрыть подключение»: без блоков схем, УТР компактно
        QToolButton *bHide = btnByTooltip(&w, QStringLiteral("Скрыть подключение"));
        if (!bHide) {
            qWarning("ОШИБКА: кнопка «Скрыть подключение» не найдена");
            ok = false;
        } else {
            if (bHide->isChecked() || view->isCompact()) {
                qWarning("ОШИБКА: исходно подключение должно быть видно");
                ok = false;
            }
            bHide->click();
            app.processEvents();
            if (!view->isCompact()) {
                qWarning("ОШИБКА: режим компактной схемы не включился");
                ok = false;
            } else {
                qInfo("сеанс 4: «Скрыть подключение» — компактный режим включён");
            }
        }

        // Щелчок по корпусу УТР — открыть диагностику (каналы — графики)
        UtrItem *utr = nullptr;
        const auto sceneItems = view->scene()->items();
        for (QGraphicsItem *gi : sceneItems)
            if (auto *u = dynamic_cast<UtrItem *>(gi)) { utr = u; break; }
        if (!utr) {
            qWarning("ОШИБКА: УТР на схеме не найдены");
            ok = false;
        } else {
            QDockWidget *details = dockOf(&w, "dockDetails");
            if (details) details->close();
            app.processEvents();
            // Точка в заголовке УТР (не строка канала)
            const QPointF scenePos = utr->mapToScene(QPointF(100, 20));
            const QPoint vpos = view->viewport()->mapFromGlobal(
                view->mapToGlobal(view->mapFromScene(scenePos)));
            const QPointF globalPos = QPointF(
                view->viewport()->mapToGlobal(vpos));
            QMouseEvent press(QEvent::MouseButtonPress, QPointF(vpos),
                              globalPos, Qt::LeftButton, Qt::LeftButton,
                              Qt::NoModifier);
            QApplication::sendEvent(view->viewport(), &press);
            QMouseEvent release(QEvent::MouseButtonRelease, QPointF(vpos),
                                globalPos, Qt::LeftButton, Qt::NoButton,
                                Qt::NoModifier);
            QApplication::sendEvent(view->viewport(), &release);
            app.processEvents();
            if (!details || details->isHidden()) {
                qWarning("ОШИБКА: диагностика не открылась щелчком по УТР");
                ok = false;
            } else {
                // Выбран именно тот УТР, по которому щёлкнули
                QComboBox *sel = details->findChild<QComboBox *>();
                if (!sel || sel->currentData().toInt() != utr->module()) {
                    qWarning("ОШИБКА: в диагностике выбран не тот УТР "
                             "(ожидался %d, выбран %d)",
                             utr->module(),
                             sel ? sel->currentData().toInt() : -1);
                    ok = false;
                } else {
                    qInfo("сеанс 4: щелчок по УТР (адр %d) открыл диагностику",
                          utr->module());
                }
            }
        }
        w.close();
    }

    // --- Сеанс 5: состояние «Скрыть подключение» восстановлено ----------
    {
        MainWindow w(app.arguments().at(1));
        w.show();
        app.processEvents();
        auto *view = w.findChild<SchemeView *>();
        QToolButton *bHide =
            btnByTooltip(&w, QStringLiteral("Скрыть подключение"));
        if (view && bHide && (!view->isCompact() || !bHide->isChecked())) {
            qWarning("ОШИБКА: состояние «Скрыть подключение» не восстановлено");
            ok = false;
        } else if (view && bHide) {
            qInfo("сеанс 5: «Скрыть подключение» восстановлено из настроек");
        }
        QSettings().remove(QStringLiteral("ui/hide_blocks"));
        w.close();
    }

    // --- Сеанс 6: ряды перегона (Ctrl+ / Ctrl-) и сохранение -------------
    {
        MainWindow w(app.arguments().at(1));
        w.show();
        app.processEvents();
        auto *view = w.findChild<SchemeView *>();
        if (!view) {
            qWarning("ОШИБКА: мнемосхема не найдена (сеанс 6)");
            ok = false;
        } else {
            // Число различных высот УТР — оценка числа занятых рядов
            const auto utrRowCount = [&]() {
                QSet<qreal> ys;
                const auto items = view->scene()->items();
                for (QGraphicsItem *gi : items)
                    if (auto *u = dynamic_cast<UtrItem *>(gi))
                        ys.insert(u->y());
                return ys.size();
            };
            const int rows0 = view->rows();
            qInfo("сеанс 6: исходно рядов %d (0 — авто), занято высот %d",
                  rows0, int(utrRowCount()));

            // Действие меню с горячей клавишей Ctrl+ существует и работает
            QAction *aMore = nullptr;
            const auto acts = w.findChildren<QAction *>();
            for (QAction *a : acts)
                if (a->text().contains(QStringLiteral("Больше рядов"))) {
                    aMore = a;
                    break;
                }
            if (!aMore) {
                qWarning("ОШИБКА: действие «Больше рядов перегона» не найдено");
                ok = false;
            } else {
                const bool hasCtrlPlus = [&aMore]() {
                    for (const QKeySequence &s : aMore->shortcuts())
                        if (s.toString(QKeySequence::NativeText)
                                .contains(QLatin1Char('+')))
                            return true;
                    return false;
                }();
                if (!hasCtrlPlus) {
                    qWarning("ОШИБКА: у «Больше рядов» нет горячей клавиши Ctrl+");
                    ok = false;
                }
                aMore->trigger();   // Ctrl+ → рядов больше
                app.processEvents();
                if (view->rows() != rows0 + 1) {
                    qWarning("ОШИБКА: Ctrl+ не увеличил число рядов (%d)",
                             view->rows());
                    ok = false;
                } else {
                    qInfo("сеанс 6: Ctrl+ → рядов %d", view->rows());
                }
            }

            // Один ряд — все УТР на одной высоте
            w.setRowsOverride(1);
            app.processEvents();
            if (view->rows() != 1 || utrRowCount() != 1) {
                qWarning("ОШИБКА: при 1 ряде УТР не в одну линию "
                         "(рядов %d, высот %d)",
                         view->rows(), int(utrRowCount()));
                ok = false;
            } else {
                qInfo("сеанс 6: 1 ряд — все УТР в одну линию");
            }

            // Три ряда — высот больше одной
            w.setRowsOverride(3);
            app.processEvents();
            if (view->rows() != 3 || utrRowCount() < 2) {
                qWarning("ОШИБКА: 3 ряда не разложились (высот %d)",
                         int(utrRowCount()));
                ok = false;
            } else {
                qInfo("сеанс 6: 3 ряда — занято высот %d", int(utrRowCount()));
            }

            // Сохранение: QSettings scheme/rows = 3
            if (QSettings().value(QStringLiteral("scheme/rows")).toInt() != 3) {
                qWarning("ОШИБКА: число рядов не сохранено (scheme/rows)");
                ok = false;
            }
        }
        w.close();
    }

    // --- Сеанс 7: число рядов восстановлено после перезапуска -----------
    {
        MainWindow w(app.arguments().at(1));
        w.show();
        app.processEvents();
        auto *view = w.findChild<SchemeView *>();
        if (!view || view->rows() != 3) {
            qWarning("ОШИБКА: число рядов не восстановлено после перезапуска "
                     "(rows=%d)", view ? view->rows() : -1);
            ok = false;
        } else {
            qInfo("сеанс 7: рядов восстановлено — 3");
        }
        QSettings().remove(QStringLiteral("scheme/rows"));
        w.close();
    }

    QSettings().clear();
    printf(ok ? "LAYOUT TEST: OK\n" : "LAYOUT TEST: FAILED\n");
    return ok ? 0 : 1;
}
