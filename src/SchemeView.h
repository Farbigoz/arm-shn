#pragma once

// Мнемосхема перегона: станции, сигнальные установки с двумя УТР и
// кольцо ВОЛС (HSR). Линейные цепи ЧКАБ на мнемосхеме не показываются —
// соединение объектов перегона только по оптике. Порты ВОЛС обозначены
// жёлтыми квадратами «1» (слева) и «2» (справа). Станции и сигнальные
// установки выделены пунктирными рамками; кубики внутренних схем —
// узкие, чтобы схема оставалась компактной.
//
// Топология ВОЛС (по схеме перегона):
//   Ст. Новая (ВОЛС 2) → С/У № 10 УТР 1 (ВОЛС 1);
//   внутри С/У: УТР 1 (ВОЛС 2) → УТР 2 (ВОЛС 1) — прямая оптика;
//   С/У № 2 УТР 2 (ВОЛС 2) → Ст. Маккавеево (ВОЛС 1);
//   Ст. Маккавеево (ВОЛС 2) → Ст. Новая (ВОЛС 1) — отдельная линия ВОЛС
//   между станциями, минуя сигнальные установки.
//
// Компоновка «змейкой»: объекты раскладываются по рядам (слева направо,
// максимум ~2500 пкс на ряд), что приближает пропорции сцены к пропорциям
// окна и делает режим «По размеру» читаемым.
//
// Масштабирование: Ctrl + колесо мыши (вокруг курсора).

#include "AppState.h"
#include "SchemeConfig.h"

#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QMap>
#include <QPointF>

class QGraphicsItem;
class QGraphicsScene;
class QGraphicsRectItem;
class QGraphicsEllipseItem;
class QPainter;
class UtrItem;
class UtrMiniItem;
class QMouseEvent;

class SchemeView : public QGraphicsView {
    Q_OBJECT
public:
    // Тип реле «Схемы смены направления» (Раунд 42; public — тест
    // relay_test читает rl.kind без тест-хака единого unit)
    enum RelayKind { KindDir, KindPol };
    explicit SchemeView(QWidget *parent = nullptr);

    // Полная перестройка схемы по конфигурации.
    void rebuild(const SchemeConfig &cfg, AppState *state);
    // Обновить один УТР (создать, если он не из схемы — в ряд
    // «неконфигурированные»).
    void onUtrChanged(int module);
    void refreshAll();

    void setArmOnline(bool online);

    // «Скрыть подключение»: без блоков схем увязки/извещения/смены
    // направления, УТР расположены компактно (в одну линию внутри объекта)
    void setCompact(bool on);
    bool isCompact() const { return m_compact; }

    // Вид отображения схемы перегона:
    //  * Мнемосхема полная — обычный вид: УТР целиком с диагностикой
    //    каналов и блоки внутренних схем (свернуто кнопкой «Скрыть
    //    подключение»);
    //  * Мнемосхема упрощенная — компактный вид: УТР миниатюрные
    //    (название, «в сети/нет данных», порты ВОЛС, адрес) и блоки
    //    внутренних схем, без диагностики каналов; кольцо ВОЛС на
    //    виду у всей раскладки; легенда — отдельным рядом ниже.
    enum class ViewKind { Mnemo, Connections };
    void setViewKind(ViewKind kind);
    ViewKind viewKind() const { return m_viewKind; }

    // Число рядов компоновки (0 — автоматически «змейка», 1..N — заданное).
    // Изменение перестраивает схему; используется горячими клавишами
    // Ctrl+ / Ctrl- (выбор сохраняется между сеансами — см. MainWindow).
    void setRows(int rows);
    int rows() const { return m_cfg.rows; }

    void zoomIn();
    void zoomOut();
    void zoomFit();

    // Область мини-легенды в координатах сцены (автопроверка: легенда
    // всегда должна быть внутри sceneRect, иначе она недостижима
    // прокруткой при увеличении схемы).
    QRectF legendRect() const { return m_legendRect; }

    // Сохранение/восстановление вида схемы (масштаб и центр просмотра) —
    // при перезапуске приложения мнемосхема открывается в том же виде,
    // в котором её оставил оператор (настройки QSettings).
    void saveViewState() const;
    // Масштаб «по окну»: включён — схема целиком вписывается в окно при
    // любом изменении размера и перестройке; ручное приближение (+/−,
    // Ctrl+колесо) его выключает, кнопка «домик» — включает снова
    bool autoFit() const { return m_autoFit; }
    void restoreViewState();

    // Перекрасить схему после смены темы оформления
    void retheme();

protected:
    // Ctrl + колесо мыши — масштабирование вокруг курсора
    void wheelEvent(QWheelEvent *ev) override;
    void resizeEvent(QResizeEvent *ev) override;
    // Двойной щелчок по УТР — сигнал для открытия графиков АЦП
    void mouseDoubleClickEvent(QMouseEvent *ev) override;
    // Щелчок по строке канала УТР — сигнал для открытия графика канала
    void mousePressEvent(QMouseEvent *ev) override;

signals:
    void utrSelected(int module);    // одинарный щелчок
    void utrActivated(int module);   // двойной щелчок
    void channelActivated(int module, int channel); // щелчок по каналу
    void legendActivated();          // двойной щелчок по легенде — окно легенды

private slots:
    void onSelectionChanged();

private:
    // v1.0.5 (П3): высота пунктирной рамки объекта упрощённой
    // мнемосхемы — единый расчёт (раскладка рядов, рамки, замыкающая
    // линия, легенда, низ сцены); прежде формула дублировалась с
    // расхождениями — рамки рядов накладывались при нескольких рядах
    static qreal miniFrameH(bool compact, const SchemeConfig &cfg);

    // Геометрия одного объекта (группы «станция» / «сигнальная установка»)
    struct ObjectGeom {
        qreal x = 0;         // левый край группы
        qreal width = 0;
        int   row = 0;         // ряд компоновки
        QList<qreal> utrX;   // x-координаты УТР в группе
        bool arm = false;     // станция с АРМ
        bool blocksLeft = false; // блоки станционных схем слева от УТР
    };

    // Узел цепочки ВОЛС: один УТР
    struct Node {
        UtrItem *item = nullptr;
        qreal x = 0, y = 0;        // левый верхний угол УТР
        int row = 0;
        int objIdx = -1;           // индекс объекта (станция / С/У)
    };

    // Ряд объектов
    struct RowGeom {
        qreal top = 0;
        qreal laneY = 0;           // дорожка кольца ВОЛС ряда
        qreal wrapY = 0;          // дорожка перехода на следующий ряд
        qreal bottomY = 0;         // нижняя дорожка (последний ряд)
        QList<int> objects;        // индексы объектов (по x слева направо)
        QList<qreal> wantX;      // финальные x-координаты объектов
        qreal right = 0;           // правый край ряда
    };

    qreal drawStationOrPoint(const SchemeObject &obj, const ObjectGeom &g,
                            qreal rowTop);
    // Вид «Схема с подключениями»: компактная раскладка, мини-УТР и ВОЛС
    void rebuildConnections();
    // Полная мнемосхема в одну линию (rows = 1): блоки схем под УТР
    void rebuildLinear(const SchemeConfig &cfg, bool mini);
    void scaleDecorFrom(int before, const QPointF &org, qreal k);
    // Раунд 39: возвращает фактическую высоту колонны блоков
    // (минимальную по содержимому) — дорожки ВОЛС привязываются к ней
    qreal drawInnerBlocks(const QStringList &blocks, const QRectF &rc,
                          const SchemeObject &obj);
    QGraphicsItem *drawCrossBox(const QString &label, const QPointF &center);

    // Раунд 44 (П2): линия ВОЛС между УТР a (порт 2, выход) и УТР b
    // (порт 1, вход) + её элемент на сцене (перекраска при диагностике
    // портов: мёртвый порт — линия КРАСНАЯ). Раунд 45: храним НОРМУ —
    // базовый цвет и исходную подсказку: диагностика возвращает линию
    // к норме, когда порт оживает (прежний «базовый = текущий цвет
    // пера» заливал красный навсегда до пересборки сцены)
    struct FiberLink {
        QGraphicsPathItem *item = nullptr;
        int moduleA = 0, moduleB = 0;   // УТР концов (a — выход, b — вход)
        QColor baseColor;               // цвет нормы (жёлтый Fiber)
        QString baseTip;                // подсказка без диагностики
    };
    QList<FiberLink> m_fiberLinks;

    // Обновить цвет линий ВОЛС по состоянию портов (HSR lane TTL)
    void updateFiberHealth();
    // Раунд 53: blockCenterX — X центра мини-блока АРМ (полная
    // схема: под УТР станции; −1 — по точке отвода, упрощенная)
    void drawArmColumn(const QPointF &crossCenter, qreal colTop,
                       qreal blockCenterX = -1.0);
    void drawLegend(const QPointF &topLeft);
    void addLegendText(QGraphicsItem *parent, qreal x, qreal y,
                       const QString &text);
    QGraphicsItem *drawMiniUtrScene(const QPointF &topLeft, QGraphicsItem *parent);
    QGraphicsItem *drawMiniChannelScene(const QPointF &topLeft,
                                       QGraphicsItem *parent);
    void ensureUnconfiguredRow();
    void updateRelayLamps();   // обновить реле Н/Ж по данным AppState
    // Шапка перегона: направление (Н/ОН С/У, как лампы Ч/Н) и контроль
    // перегона (УТР передаёт по К/ОК) — справа от названия перегона
    void drawPeregonHeader(const QPointF &topLeft);
    void updatePeregonHeader();
    QGraphicsRectItem *m_hdrDirBox = nullptr;
    QGraphicsSimpleTextItem *m_hdrDirText = nullptr;
    QGraphicsRectItem *m_hdrCtlBox = nullptr;
    QGraphicsSimpleTextItem *m_hdrCtlText = nullptr;

    QGraphicsScene *m_scene = nullptr;
    AppState *m_state = nullptr;
    SchemeConfig m_cfg;
    QMap<int, UtrItem *> m_items;
    // Миниатюрные УТР вида «Схема с подключениями» (той же адресации,
    // что m_items — по номеру УТР)
    QMap<int, UtrMiniItem *> m_miniItems;
    QList<QGraphicsItem *> m_decor;      // всё, кроме УТР
    QList<QGraphicsItem *> m_armItems;  // колонна АРМ (индикация связи)
    QGraphicsEllipseItem *m_armLed = nullptr;
    QGraphicsRectItem *m_armBox = nullptr;
    // Раунд 55 (П1): рамка станции с АРМ в упрощенной — блок АРМ
    // клампится внутрь неё (при узком зазоре между объектами
    // точка отвода у края станции, блок вылезал за рамку)
    QRectF m_armFrame;
    // Раунд 56 (П2): низ модуля УТР станции с АРМ (координаты
    // сцены) — отвод АРМ идёт по зоне ПОД УТР, не сквозь модуль
    qreal m_armUtrBottom = 0;
    // Раунд 57 (П2): центр мини-УТР станции с АРМ — блок АРМ
    // упрощенной схемы ставится ПОД ним
    qreal m_armMiniUtrX = 0;
    QGraphicsItem *m_unconfiguredHeader = nullptr;
    // Блок «Схема смены направления» на С/У: реле Н (канал Н/ОН) и Ж
    // (канал К/ОК) — состояние из диагностики udiag этой С/У.
    // Раунд 47 (П2): Ж (К/ОК) — вверху блока, пара Ч/Н (Н/ОН) — ниже.
    // Раунд 47 (П3): реле Ж читает УТР2 каждой С/У (чётный индекс
    // цепочки), направление Ч/Н — УТР1 (первый УТР).
    // Раунд 42 (П1/П2): реле «Схемы смены направления»:
    //  * KindDir — пара направлений Ч/Н (Н/ОН/STATE: 7..12=tran →
    //    Ч ЖЁЛТЫЙ, 1..6=recv → Н ЗЕЛЁНЫЙ, прочее — оба серые);
    //  * KindPol — реле полярности К/ОК (К_ОК/STATE УТР2:
    //    recv_pos_i_lo (state 3/9) → ЗЕЛЁНЫЙ, любое
    //    другое → КРАСНЫЙ, нет данных — серый)
    struct RelayLamp {
        QGraphicsEllipseItem *lamp = nullptr;   // круг-лампа реле
        QGraphicsSimpleTextItem *txt = nullptr; // буква «Ч»/«Н»/«Ж»
        QGraphicsRectItem *box = nullptr;      // общий блок
        int utrModule = 0;                       // УТР-источник данных
        int channel = 0;                         // канал (Н/ОН или К/ОК)
        RelayKind kind = KindDir;                // тип реле (Раунд 42)
        bool oddIndex = false;                   // нечётный индекс УТР (Раунд 42)
    };
    QList<RelayLamp> m_relayLamps;
public:
    // Доступ автотеста (мини-УТР вида «Схема с подключениями»)
    const QMap<int, UtrMiniItem *> &miniItems() const { return m_miniItems; }
    // Доступ автотеста (обычные УТР мнемосхемы)
    const QMap<int, UtrItem *> &items() const { return m_items; }
    // Доступ автотеста test_relay (лампы Н/Ж «Схемы смены направления»)
    const QList<RelayLamp> &relayLamps() const { return m_relayLamps; }
    void forceRelayUpdate() { updateRelayLamps(); }
private:
    qreal m_unconfiguredY = 0;
    bool m_autoFit = true;
    void fitScene();
    // Схема для перестройки: текущая схема AppState (не устаревшая копия)
    // с выбранным оператором числом рядов
    SchemeConfig currentCfg() const;
    int m_unconfiguredCount = 0;
    bool m_compact = false;    // «скрыть подключение»
    ViewKind m_viewKind = ViewKind::Mnemo;  // вид отображения схемы
    QRectF m_legendRect;       // область легенды (двойной щелчок — окно легенды)

    // Раунд 55 (П1): блок АРМ — ШИРИНА КАК УТР. Раунд 56 (П1):
    // «АРМ сделай такой же высоты как и на Мнемосхема полная» —
    // высота ЕДИНАЯ 66 в обоих видах; ширина: упрощенная 100
    // (мини-УТР), полная 200 (УТР)
    static constexpr qreal ArmBoxWMini  = 100;
    static constexpr qreal ArmBoxHMini  = 66;
    static constexpr qreal ArmBoxWFull  = 200;
    static constexpr qreal ArmBoxHFull  = 66;

    // --- Константы компоновки (offset от верха ряда) -----------------------
    static constexpr qreal NameOff        = 6;    // имена объектов
    static constexpr qreal UtrOff         = 56;   // верх УТР
    static constexpr qreal BlocksTopOff   = 76;   // верх блоков схем
    // Низ блоков схем: блок «Схема смены направления» с реле Н/Ж —
    // двухстрочное название (перенос по словам) + 2 реле с подписями
    // каналов ≈ 200 пкс; прочие блоки меньше. 200 достаточно всем.
    static constexpr qreal BlocksBotOff   = 620;  // низ блоков схем
    static constexpr qreal DipOff         = 660;  // прямая оптика УТР1-УТР2 (ниже блоков)
    static constexpr qreal LaneOff        = 730;  // дорожка кольца ряда
    static constexpr qreal WrapOff        = 1030; // дорожка перехода ряда
    static constexpr qreal BottomOff      = 840;  // нижняя дорожка
    static constexpr qreal RowAdvance     = 1130; // шаг рядов
    static constexpr qreal ObjGap         = 64;   // зазор между объектами
    static constexpr qreal StationBlocksW = 120;  // кубики схем — узкие
    static constexpr qreal PointBlocksW   = 110;
    static constexpr qreal InnerGap       = 64;   // УТР ↔ блоки внутри С/У
    // Раунд 54 (П2): упрощенная мнемосхема — блоки схем НИЖЕ прямой
    // оптики УТР1—УТР2 (порты мини-УТР на MiniUtrOff+PortY=100;
    // блоки — от низа мини-УТР +24). В полной мнемосхеме блоки по-
    // прежнему между УТР от BlocksTopOff (там оптика огибает их).
    static constexpr qreal MiniBlocksTopOff = 164; // верх блоков (мини)
    static constexpr qreal TitleH         = 90;   // заголовок сцены
    static constexpr qreal MarginL        = 60;   // левое поле сцены
    static constexpr qreal MarginR        = 170;  // правое поле (повороты ВОЛС)
    static constexpr qreal CrossW         = 40;   // О/В кросс
    static constexpr qreal CrossH         = 22;
    static constexpr qreal FramePad       = 8;    // отступ пунктирной рамки
    // Раунд 57 (П3): «Размеры блоков станции и С/У по содержимому»
    // — рамка объекта по ФАКТИЧЕСКОМУ содержимому (контент до
    // top+569: УТР 56+436=492, колонка блоков 76+493=569; запас
    // 15 → 584), ОДИНАКОВАЯ у станций и С/У. Дорожки ВОЛС
    // (LaneOff 730, WrapOff 1030) — НИЖЕ рамок, в свободном поле
    // между рядами: линии НЕ проходят по блокам (замечание Р57:
    // в Р56 дорожки были зажаты внутрь рамок и шли по ним)
    static constexpr qreal FrameH         = 584;  // высота рамки объекта
    static constexpr int   MaxRowWidth    = 2700; // порог переноса на ряд
    static constexpr qreal CompactUtrGap   = 48;   // зазор УТР-УТР без блоков
    // --- Вид «Мнемосхема упрощенная» (миниатюрные УТР + блоки) ------------
    // Вертикальные смещения от верха ряда — блоки схем ГЕОМЕТРИЯ как
    // в полной (BlocksTopOff..BlocksBotOff, Раунд 38), мини-УТР выше
    // блоков; дорожки ВОЛС — те же смещения, что в полной схеме
    static constexpr qreal MiniUtrOff     = 56;   // верх мини-УТР (84 высота)
    static constexpr qreal MiniLaneOff    = LaneOff;    // дорожка кольца ряда
    static constexpr qreal MiniWrapOff     = WrapOff;   // дорожка перехода ряда
    static constexpr qreal MiniBottomOff   = BottomOff; // нижняя дорожка
    static constexpr qreal MiniRowAdvance  = RowAdvance; // шаг рядов
    static constexpr qreal MiniObjGap      = ObjGap;   // зазор между объектами
    static constexpr qreal MiniFrameH      = FrameH;  // высота рамки объекта
    static constexpr int   MiniMaxRowWidth = 3200; // порог переноса на ряд
};
