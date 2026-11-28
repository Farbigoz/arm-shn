#pragma once

// Панель «Диагностика УТР»: полная телеметрия выбранного устройства
// (все 4 канала, контроль двух процессоров, FSM, счётчики) и обмены
// FSFB/2 — как выбранного УТР (по IP устройства), так и общий список.

#include "AppState.h"

#include <QDockWidget>
#include <QList>

class QComboBox;
class QLabel;
class QTableWidget;
class QTimer;
class QVBoxLayout;
class QWidget;

class DetailsPanel : public QDockWidget {
    Q_OBJECT
public:
    explicit DetailsPanel(AppState *state, QWidget *parent = nullptr);

    void selectModule(int module);

private slots:
    void onUtrChanged(int module);
    void onStatsChanged();
    void refresh();
    void onComboActivated(int idx);

private:
    QWidget *buildUi();
    QString boolLed(bool v, const QString &onText,
                    const QString &offText) const;
    void rebuildSelector();
    // Секция «Обмены FSFB/2 этого УТР»: сообщения, где отправитель или
    // получатель дейтаграммы — IP выбранного устройства.
    // Отложенное обновление сводки: refresh() строит богатый текст по
    // 6+ подписям, на живых УТР данные приходят десятками дейтаграммов
    // в секунду — перерисовка на каждом сигнале тормозила приложение.
    void scheduleRefresh();

    AppState *m_state;
    QComboBox *m_selector = nullptr;
    QLabel *m_summary = nullptr;
    QLabel *m_channels[utr::ChCount] = {};
    QTimer *m_deferredRefresh = nullptr;  // коалесценция перерисовок
    int m_selected = -1;
};
