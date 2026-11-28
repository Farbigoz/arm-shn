#pragma once

// Окно «График канала УТР» — инструмент анализа работы одной линейной цепи:
// открывается щелчком по строке канала на мнемосхеме (или двойным щелчком
// по УТР). Строится ход тока (мА) или АЦП (ед) — две серии: измерения
// процессоров A и B; пороговые линии ±АЦП В/Н.
//
// Под графиком — строки дискретных параметров канала, выровненные по той
// же оси времени. Порядок и состав — как в строке канала мнемосхемы
// (повторяет сам УТР): Направл., Напряж., Полярн., затем — Шунт (К/ОК,
// Н/ОН), Балласт (К/ОК), Статус и Режим; у Н/ОН нет строки балласта, у
// И/ОИ и ЗС/ОЗС — только направление и напряжение (+ полярность,
// статус и режим). В ячейках рисуются ЗНАЧКИ как на мнемосхеме:
// стрелка направления (влево/вправо), знак напряжения (+/−/×),
// резистор шунта, рельс балласта, краткие подписи статуса и режима.
// Каналы без измерителя тока (И/ОИ, ЗС/ОЗС) не имеют показателей
// «Ток, мА» / «АЦП, ед» — список показателей для них отключается, а
// ГЛАВНОЕ ПОЛЕ КРИВОЙ (где раньше рисовался ход АЦП) НЕ ПОКАЗЫВАЕТСЯ:
// измерений в этих цепях нет, окно занимают строки дискретных параметров
// (ось времени сверху, статистика внизу).
// Внизу — строка статистики (сейчас/мин/ср/макс, число точек,
// диапазон окна).
//
// Навигация по истории: буфер до 61 минуты.
//   * колесо мыши — МАСШТАБ по времени (вокруг курсора; при слежении —
//     вокруг правого края);
//   * перетаскивание (панорама) — сдвиг окна по истории;
//   * двойной щелчок — СБРОС: окно 5 минут и слежение за свежими данными;
//   * полоса прокрутки — тот же сдвиг окна;
//   * перекрестие с подсказкой — значения в точке наведения.
//
// Окно работает и в оперативном режиме, и при воспроизведении архива:
// сэмплы берутся из AppState по сигналу utrChanged (время — часы
// приложения: онлайн или архивное).

#include "AppState.h"
#include "TelemetryTypes.h"

#include <QDialog>
#include <QVector>

// Высота строки дискретных параметров под графиком (у цепей с АЦП)
constexpr qreal kRowH = 24.0;

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QScrollBar;
class QToolButton;
class QTimer;

// Сырой сэмпл: снимок канала на момент прихода телеметрии. Значения
// показателей извлекаются при отрисовке — смена показателя пересчитывает
// весь буфер, не теряя историю.
struct GraphRawSample {
    qint64 t = 0;              // время, мс (часы AppState)
    utr::ChannelData ch;       // снимок канала
    bool alive = false;        // УТР активно (TTL)
};

// Показатель главной кривой
enum class GraphIndicator {
    Current = 0,   // ток, мА
    Adc            // АЦП, ед
};

// График анализа канала (см. комментарий выше).
class SeriesPlot : public QWidget {
    Q_OBJECT
public:
    explicit SeriesPlot(QWidget *parent = nullptr);

    // Показатель (мА/АЦП), настройки (пороги АЦП, пересчёт в мА) и канал
    // (от канала зависит состав строк параметров под графиком)
    void configure(GraphIndicator ind, const SchemeSettings *settings,
                   int channel);
    // Буфер сэмплов (владелец — окно) и окно наблюдения
    void setData(const QVector<GraphRawSample> *data, qint64 windowMs);

    void setFollow(bool on);
    bool follow() const { return m_follow; }
    // Правый край окна наблюдения (мс); при слежении — время последнего
    // сэмпла. Используется полосой прокрутки.
    qint64 viewEndMs() const;
    // Явно задать правый край окна (выключает слежение; полоса прокрутки)
    void setViewEndMs(qint64 endMs);

signals:
    // Пользователь листает историю перетаскиванием — включил или выключил
    // слежение (окно синхронизирует галку «Слежение»)
    void followChanged(bool on);
    // Колесо мыши — масштаб по времени: окно графика изменилось
    void windowZoomChanged(qint64 windowMs);
    // Двойной щелчок — сброс вида (окно 5 мин + слежение)
    void viewResetRequested();

protected:
    void paintEvent(QPaintEvent *ev) override;
    void mouseMoveEvent(QMouseEvent *ev) override;
    void mousePressEvent(QMouseEvent *ev) override;
    void mouseReleaseEvent(QMouseEvent *ev) override;
    void mouseDoubleClickEvent(QMouseEvent *ev) override;
    void leaveEvent(QEvent *ev) override;
    void wheelEvent(QWheelEvent *ev) override;

private:
    // Геометрия отрисовки: общая ось X для кривой и строк параметров.
    // У цепей без АЦП (И/ОИ, ЗС/ОЗС) поле кривой схлопнуто в нулевую
    // полосу НАД строками параметров (ось времени) — сам прямоугольник
    // plot используется как привязка координат X (зум, панорама,
    // перекрестие продолжают работать по всей ширине окна).
    struct Geom {
        QRectF rc;             // весь виджет
        QRectF plot;           // поле главной кривой (без АЦП — ось сверху)
        QRectF rows;           // зона строк параметров
        qreal rowH = kRowH;    // высота строки параметров (без АЦП — крупнее)
        qint64 tEnd = 0;       // время правого края окна
        qint64 windowMs = 300000;
        double xOf(qint64 t) const;         // время → x
        qreal rowTop(int row) const;        // верх строки параметров
    };

    void computeGeom(Geom &g) const;
    double valueOf(const utr::ChannelData &c, bool cpuB) const;
    QString valueUnit() const;
    void drawParamRows(QPainter &p, const Geom &g, int firstVis, int lastIdx) const;
    void drawStats(QPainter &p, const Geom &g, int firstVis, int lastIdx) const;
    void drawCrosshair(QPainter &p, const Geom &g) const;
    QString crosshairText(const Geom &g) const;
    int nearestSample(const Geom &g) const;
    // Время в позиции курсора (для зума вокруг курсора и панорамы)
    qint64 timeAt(const Geom &g, double x) const;

    GraphIndicator m_ind = GraphIndicator::Current;
    const SchemeSettings *m_settings = nullptr;
    int m_channel = 0;             // канал — от него зависит состав строк
    const QVector<GraphRawSample> *m_data = nullptr;
    qint64 m_windowMs = 300000;
    bool m_follow = true;
    qint64 m_viewEndMs = 0;        // правый край при выключенном слежении
    int m_hoverX = -1;             // перекрестие (x в пикселях), −1 — нет
    bool m_dragging = false;       // панорама перетаскиванием
    int m_dragStartX = 0;          // x начала перетаскивания
    qint64 m_dragStartEndMs = 0;   // правый край окна на начале перетаскивания
};

// Окно графика одного канала УТР
class ChannelGraphWindow : public QDialog {
    Q_OBJECT
public:
    ChannelGraphWindow(AppState *state, int module, int channel,
                       QWidget *parent = nullptr);

    void setModule(int module);
    void setChannel(int channel);

    int module() const { return m_module; }
    int channel() const { return m_channel; }

    void retheme();

signals:
    // «Диагностика УТР» — открыть панель диагностики этого УТР
    void diagnosticsRequested(int module);

private slots:
    void onUtrChanged(int module);
    void onSelectorActivated(int idx);
    void onChannelButton();
    void onIndicatorChanged(int idx);
    void onWindowChanged(int idx);
    void onFollowToggled(bool on);
    void onPlotFollowChanged(bool on);
    void onPlotWindowZoom(qint64 windowMs);   // колесо — масштаб
    void onPlotViewReset();                   // двойной щелчок — сброс
    void onScrollMoved(int value);
    void onTick();
    void clearData();
    void onDiagnosticsClicked();

private:
    void rebuildUtrSelector();
    void rebuildChannelButtons();
    // Пересборка списка показателей (с сохранением выбора)
    void rebuildIndicatorList();
    // Применение показателя к графику
    void applyIndicator();
    void appendSample(const utr::UtrData &d);
    void updateScrollRange();
    void updateHead();
    // Установка окна наблюдения (из списка, зума или сброса) с синхронизацией
    // выпадающего списка (нестандартное значение показывается отдельной
    // строкой «≈ N мин»)
    void setWindowMs(qint64 ms);
    void syncWindowCombo();
    QString utrTitle(int module) const;
    QString chName(int ch) const;   // имя цепи с учётом конфигурации

    AppState *m_state;
    QComboBox *m_utrBox = nullptr;
    QToolButton *m_chButtons[utr::ChCount] = {};
    QPushButton *m_btnDiag = nullptr;
    QComboBox *m_indBox = nullptr;
    QComboBox *m_windowBox = nullptr;
    QCheckBox *m_followCheck = nullptr;
    QPushButton *m_btnClear = nullptr;
    QLabel *m_head = nullptr;
    SeriesPlot *m_plot = nullptr;
    QScrollBar *m_hbar = nullptr;

    QVector<GraphRawSample> m_raw;   // история (до 61 мин)
    int m_module = -1;
    int m_channel = 0;
    int m_keepIndKind = int(GraphIndicator::Current);  // последний выбранный показатель
    qint64 m_windowMs = 300000;
    QTimer *m_timer = nullptr;
    bool m_dirty = false;   // пришли новые данные с последней отрисовки
};
