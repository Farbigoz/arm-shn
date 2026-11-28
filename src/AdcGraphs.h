#pragma once

// Окно «Графики АЦП»: ход тока по каналам выбранного УТР. Крупные графики
// с автоматическим масштабом по вертикали (интересный диапазон виден
// целиком, а не в сжатом ±2048), подписями времени под осью и окном
// наблюдения 1/5/15/60 минут. АЦП в прошивке УТР снабжены только каналы
// К/ОК и Н/ОН — для них и строятся графики.
// Работает и в оперативном режиме, и при воспроизведении архива —
// сэмплы берутся из состояния AppState по сигналу utrChanged.

#include "AppState.h"
#include "TelemetryTypes.h"

#include <QDialog>
#include <QVector>

class QCheckBox;
class QComboBox;
class QLabel;
class QTimer;

class ChannelPlot : public QWidget {
    Q_OBJECT
public:
    struct Sample {
        qint64 t = 0;   // время, мс (часы AppState)
        int a = 0;      // АЦП A
        int b = 0;      // АЦП B
        bool has = false;
        bool alive = false;
    };

    ChannelPlot(const QString &title, QWidget *parent = nullptr);

    void setTitle(const QString &title) { m_title = title; update(); }

    void setData(const QVector<Sample> *data, const SchemeSettings *s,
                 qint64 windowMs);

protected:
    void paintEvent(QPaintEvent *ev) override;

private:
    QString m_title;
    const QVector<Sample> *m_data = nullptr;
    const SchemeSettings *m_settings = nullptr;
    qint64 m_windowMs = 300000;
};

class AdcGraphs : public QDialog {
    Q_OBJECT
public:
    explicit AdcGraphs(AppState *state, QWidget *parent = nullptr);

    // Выбрать УТР (и подписать окно).
    void selectModule(int module);
    // Обновить оформление после смены темы
    void retheme();
    // Перечитать имена линейных цепей из конфигурации
    void refreshChannelTitles();

private slots:
    void onUtrChanged(int module);
    void onSelectorActivated(int idx);
    void onWindowChanged(int idx);
    void onTick();
    void clearCurrent();

private:
    void rebuildSelector();
    void repopulate(bool keepSelection);

    AppState *m_state;
    QComboBox *m_selector = nullptr;
    QComboBox *m_windowBox = nullptr;
    QLabel *m_head = nullptr;
    QLabel *m_note = nullptr;
    QLabel *m_hint = nullptr;
    ChannelPlot *m_plots[utr::ChCount] = {};
    QCheckBox *m_pauseCheck = nullptr;

    // Буферы сэмплов на каждый УТР и канал
    struct UtrBuffers {
        QVector<ChannelPlot::Sample> ch[utr::ChCount];
    };
    QMap<int, UtrBuffers> m_buffers;
    int m_selected = -1;
    qint64 m_windowMs = 300000;
    QTimer *m_timer = nullptr;
};
