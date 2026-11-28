#include "LegendWindow.h"
#include "UtrItem.h"

#include <QCloseEvent>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>

// ---------------------------------------------------------------------------
// LegendCanvas
// ---------------------------------------------------------------------------
LegendCanvas::LegendCanvas(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(980, 2060);
}

void LegendCanvas::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.fillRect(rect(), Theme::Bg);

    // Заголовок
    QFont tf = Theme::fontTitle();
    p.setFont(tf);
    p.setPen(Theme::Text);
    p.drawText(QPointF(24, 44),
               QStringLiteral("Обозначения мнемосхемы — подробное описание"));

    qreal y = 92;
    paintUtrSection(p, y);        y += 320;
    // Шаг раздела «Внутри каждого канала»: блоки состояний и длинные
    // описания (в том числе состав ячеек по каналам) — с запасом,
    // чтобы подписи не наезжали друг на друга.
    paintChannelSection(p, y);     y += 750;
    paintFiberSection(p, y);       y += 226;
    paintCurrentSection(p, y);     y += 150;
    // Разделу «Отказы и предупреждения» нужно 28 + 7×24 = 196 пикселей
    // (заголовок + 7 строк описания); шаг 170 загонял последнюю строку
    // под заголовок «Управление» — текст наезжал друг на друга
    // (замечание оператора).
    paintFailSection(p, y);       y += 208;
    paintControlsSection(p, y);
}

// Раздел «УТР» — состав мнемографического элемента
void LegendCanvas::paintUtrSection(QPainter &p, qreal y)
{
    QFont sf = Theme::fontBig();
    p.setFont(sf);
    p.setPen(Theme::Text);
    p.drawText(QPointF(24, y), QStringLiteral("Мнемографический элемент «УТР»"));

    // Миниатюра УТР (как на мнемосхеме): строка ПИТ с батареей,
    // четыре канала, порты 1/2
    const double bx = 24, by = y + 18;
    const double w = 120, h = 190;
    p.setBrush(Theme::Panel);
    p.setPen(QPen(Theme::Frame, 1.4));
    p.drawRoundedRect(QRectF(bx, by, w, h), 6, 6);
    // строка ПИТ ±24 В — батарея с клеммой (как в элементе УТР)
    {
        p.setBrush(Theme::ChanBg);
        p.setPen(QPen(Theme::Grid, 1));
        p.drawRoundedRect(QRectF(bx + 10, by + 6, w - 20, 18), 3, 3);
        UtrItem::drawBattery(&p, QRectF(bx + 13, by + 9, 20, 13),
                             Theme::Ok, 1);
        QFont pitf = Theme::fontTiny();
        p.setFont(pitf);
        p.setPen(Theme::TextDim);
        p.drawText(QPointF(bx + 40, by + 18),
                   QStringLiteral("ПИТ ±24 В"));
    }
    for (int i = 0; i < 4; ++i) {
        p.setBrush(Theme::ChanBg);
        p.setPen(QPen(Theme::Grid, 1));
        p.drawRoundedRect(QRectF(bx + 10, by + 30 + i * 36, w - 20, 26), 3, 3);
        // мини-индикация внутри строки канала (тот же язык знаков, что на схеме;
        // порядок — направление, затем напряжение — как в строке канала).
        // Состав — как в самом УТР: К/ОК и Н/ОН — ток и шунт, И/ОИ и ЗС/ОЗС —
        // только направление и напряжение (балласта в миниатюре нет —
        // показан в образце строки ниже)
        UtrItem::drawDirection(&p, QRectF(bx + 14, by + 36 + i * 36, 20, 16),
                               i == 2 ? utr::DirTran : utr::DirNone,
                               i == 2 ? Theme::Fiber : Theme::Muted);
        UtrItem::drawVoltageSign(&p, QRectF(bx + 38, by + 38 + i * 36, 16, 12),
                                 i == 1 ? Theme::Ok : Theme::Muted,
                                 i == 1 ? 1 : 0);
        if (i == 0 || i == 1) {   // ток — только К/ОК и Н/ОН
            p.setBrush(i == 1 ? Theme::Info : QColor(0x2c, 0x34, 0x3e));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(QRectF(bx + 62, by + 37 + i * 36, 30, 16), 3, 3);
        }
        if (i == 0 || i == 1)   // шунт — только К/ОК и Н/ОН (вертикальный)
            UtrItem::drawResistor(&p, QRectF(bx + 96, by + 36 + i * 36, 12, 16),
                                  i == 0, Theme::Fiber, Theme::IconOff, true);
    }
    // порты ВОЛС
    for (int side = 0; side < 2; ++side) {
        const QRectF pr(side == 0 ? bx - 9 : bx + w - 3, by + h / 2 - 8, 18, 18);
        p.setBrush(Theme::Fiber);
        p.setPen(QPen(Theme::PortEdge, 1.2));
        p.drawRect(pr);
        QFont pf = Theme::fontSmall();
        pf.setBold(true);
        p.setFont(pf);
        p.setPen(Theme::TextDark);
        p.drawText(pr, Qt::AlignCenter, QString::number(side + 1));
    }

    // Описание состава УТР
    QFont bf = Theme::fontNorm();
    p.setFont(bf);
    p.setPen(Theme::TextDim);
    qreal ty = y + 34;
    const char *lines[] = {
        "корпус УТР: заголовок с именем (например «УТР 1»), адресом и IP;",
        "зелёная точка в заголовке — данные приходят; серая — нет;",
        "зелёная батарея с клеммой — строка ПИТ ±24 В (питание от поста "
        "ЭЦ); в",
        "строках каналов напряжение — только знак, без корпуса батареи;",
        "четыре строки каналов (К/ОК, Н/ОН, И/ОИ, ЗС/ОЗС) — работа",
        "каждой линейной цепи (состав строки — в следующем разделе);",
        "жёлтые квадраты 1 / 2 — порты ВОЛС: 1 — слева, 2 — справа;",
        "свечение вокруг порта — оптика живая; magenta квадрат — данные",
        "по этому порту не приходят дольше TTL (как «НЕТ ДАННЫХ»);",
        "внизу корпуса: контроль двух процессоров (2 CPU), FSM и FSFB/2,",
        "счётчики принятых пакетов и потерянных строк телеметрии;",
        "magenta (фиолетовый) корпус и надпись «НЕТ ДАННЫХ» — телеметрия",
        "не приходила дольше TTL (по умолчанию 5 с, задаётся в конфиге).",
    };
    for (const char *s : lines) {
        p.drawText(QPointF(200, ty), QString::fromUtf8(s));
        ty += 22;
    }
}

// Раздел «Канал УТР» — индикация внутри каждого канала, все состояния
void LegendCanvas::paintChannelSection(QPainter &p, qreal y)
{
    QFont sf = Theme::fontBig();
    p.setFont(sf);
    p.setPen(Theme::Text);
    p.drawText(QPointF(24, y), QStringLiteral("Внутри каждого канала (строка канала)"));

    // Образец строки канала в укрупнённом виде — как в элементе УТР
    const double rowY = y + 18, rowH = 64;
    const QRectF rc(24, rowY, 730, rowH);
    p.setBrush(Theme::ChanBg);
    p.setPen(QPen(Theme::Grid, 1));
    p.drawRoundedRect(rc, 4, 4);

    QFont nf = Theme::fontNorm();
    nf.setBold(true);
    p.setFont(nf);
    p.setPen(Theme::Text);
    p.drawText(QPointF(rc.left() + 10, rowY + 20),
               QStringLiteral("К/ОК"));

    // 1) Направление (первое в строке — поменяно местами с напряжением
    //    по замечанию оператора)
    const QRectF cD(rc.left() + 10, rowY + 26, 96, 30);
    p.setBrush(Theme::CellBg);
    p.setPen(QPen(Theme::Grid, 1));
    p.drawRoundedRect(cD, 3, 3);
    UtrItem::drawDirection(&p, cD.adjusted(6, 5, -6, -5), utr::DirRecv,
                           Theme::Info);

    // 2) Напряжение — знак полярности (при отсутствии — серая точка)
    const QRectF cU(cD.right() + 12, rowY + 26, 96, 30);
    p.setBrush(Theme::CellBg);
    p.setPen(QPen(Theme::Grid, 1));
    p.drawRoundedRect(cU, 3, 3);
    UtrItem::drawVoltageSign(&p, cU.adjusted(6, 5, -6, -5), Theme::Ok, 1);

    // 3) Ток, мА
    const QRectF cI(cU.right() + 12, rowY + 26, 130, 30);
    p.setBrush(Theme::Info);
    p.setPen(QPen(Theme::Info, 1.2));
    p.drawRoundedRect(cI, 3, 3);
    QFont vf = Theme::fontNorm();
    vf.setBold(true);
    p.setFont(vf);
    p.setPen(Theme::TextDark);
    p.drawText(cI.adjusted(0, -2, 0, 0), Qt::AlignCenter,
               QStringLiteral("−7.4 мА"));

    // 4) Шунт — резистор, повёрнутый на 90° (вертикальный зигзаг)
    const QRectF cS(cI.right() + 12, rowY + 26, 96, 30);
    p.setBrush(Theme::CellBg);
    p.setPen(QPen(Theme::Grid, 1));
    p.drawRoundedRect(cS, 3, 3);
    UtrItem::drawResistor(&p, cS.adjusted(10, 4, -10, -4), true,
                          Theme::Fiber, Theme::IconOff, true);

    // 5) Балласт — горизонтальный резистор
    const QRectF cB(cS.right() + 12, rowY + 26, 96, 30);
    p.setBrush(Theme::CellBg);
    p.setPen(QPen(Theme::Grid, 1));
    p.drawRoundedRect(cB, 3, 3);
    UtrItem::drawResistor(&p, cB.adjusted(4, 8, -4, -8), true,
                          Theme::Fiber, Theme::IconOff);

    // Номера позиций над ячейками (порядок — как в строке канала)
    QFont cf = Theme::fontSmall();
    cf.setBold(true);
    p.setFont(cf);
    p.setPen(Theme::Fiber);
    p.drawText(cD, Qt::AlignHCenter | Qt::AlignTop, QStringLiteral("1"));
    p.drawText(cU, Qt::AlignHCenter | Qt::AlignTop, QStringLiteral("2"));
    p.drawText(cI, Qt::AlignHCenter | Qt::AlignTop, QStringLiteral("3"));
    p.drawText(cS, Qt::AlignHCenter | Qt::AlignTop, QStringLiteral("4"));
    p.drawText(cB, Qt::AlignHCenter | Qt::AlignTop, QStringLiteral("5"));

    // Состояния батареи (полярность) и направления — крупно
    const double sy = rowY + rowH + 16;
    p.setFont(Theme::fontNorm());
    p.setPen(Theme::Text);
    p.drawText(QPointF(24, sy + 14), QStringLiteral("Состояния:"));

    // 1) знак напряжения: «+», «−», «×» (противоречие), нет
    {
        const double bx = 130;
        p.setFont(Theme::fontSmall());
        p.setPen(Theme::TextDim);
        p.drawText(QPointF(bx, sy - 6), QStringLiteral("полярность:"));
        const int pol[] = { 1, -1, 2, 0 };
        const char *cap[] = { "«+» пол.", "«−» отр.", "«×» противор.",
                              "нет напр." };
        for (int i = 0; i < 4; ++i) {
            const QRectF cell(bx + i * 108, sy + 4, 92, 34);
            p.setBrush(Theme::CellBg);
            p.setPen(QPen(Theme::Grid, 1));
            p.drawRoundedRect(cell, 3, 3);
            // при отсутствии напряжения точка — СЕРАЯ (как покой у направления)
            UtrItem::drawVoltageSign(&p, cell.adjusted(4, 4, -4, -4),
                                     pol[i] == 2 ? Theme::Err
                                     : pol[i] == 0 ? Theme::Muted : Theme::Ok,
                                     pol[i]);
            QFont f2 = Theme::fontTiny();
            p.setFont(f2);
            p.setPen(Theme::TextDim);
            p.drawText(QPointF(cell.left() + 4, cell.bottom() + 13),
                       QString::fromUtf8(cap[i]));
        }
    }
    // 2) направление: влево «считывает», вправо «формирует», покой
    {
        const double bx = 130;
        const double byy = sy + 72;
        p.setFont(Theme::fontSmall());
        p.setPen(Theme::TextDim);
        p.drawText(QPointF(bx, byy - 6), QStringLiteral("направление:"));
        const utr::Direction dirs[] = { utr::DirRecv, utr::DirTran,
                                        utr::DirNone };
        const char *cap[] = { "влево — считывает", "вправо — формирует",
                              "точка — покой" };
        const QColor cols[] = { Theme::Info, Theme::Fiber, Theme::Muted };
        for (int i = 0; i < 3; ++i) {
            const QRectF cell(bx + i * 140, byy + 4, 124, 34);
            p.setBrush(Theme::CellBg);
            p.setPen(QPen(Theme::Grid, 1));
            p.drawRoundedRect(cell, 3, 3);
            UtrItem::drawDirection(&p, cell.adjusted(4, 4, -4, -4),
                                   dirs[i], cols[i]);
            QFont f2 = Theme::fontTiny();
            p.setFont(f2);
            p.setPen(Theme::TextDim);
            p.drawText(QPointF(cell.left() + 4, cell.bottom() + 13),
                       QString::fromUtf8(cap[i]));
        }
    }

    // 3) красная точка на одной линии с именем канала — расхождение 2 CPU
    {
        const double bx = 130;
        const double byy = sy + 150;
        p.setFont(Theme::fontSmall());
        p.setPen(Theme::TextDim);
        p.drawText(QPointF(bx, byy - 6),
                   QStringLiteral("контроль двух процессоров:"));
        const QRectF cell(bx, byy + 4, 230, 26);
        p.setBrush(Theme::ChanBg);
        p.setPen(QPen(Theme::Grid, 1));
        p.drawRoundedRect(cell, 3, 3);
        QFont nf = Theme::fontSmall();
        nf.setBold(true);
        p.setFont(nf);
        p.setPen(Theme::Text);
        p.drawText(QPointF(cell.left() + 8, cell.top() + 18),
                   QStringLiteral("К/ОК"));
        p.setBrush(Theme::Err);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(cell.right() - 10, cell.top() + 10), 3, 3);
        p.setFont(Theme::fontTiny());
        p.setPen(Theme::TextDim);
        p.drawText(QPointF(cell.right() + 10, cell.top() + 12),
                   QStringLiteral("красная точка на одной линии с"));
        p.drawText(QPointF(cell.right() + 10, cell.top() + 25),
                   QStringLiteral("именем канала — расхождение A/B"));
        p.drawText(QPointF(cell.right() + 10, cell.top() + 38),
                   QStringLiteral("(HAL не равен ETH этого канала)"));
    }

    // Описания элементов (длинные строки — с переносом)
    QFont bf = Theme::fontNorm();
    p.setFont(bf);
    qreal ty = sy + 216;
    const char *lines[] = {
        "1. Направление работы канала: стрелка влево — «считывает» "
        "(приём кода), вправо — «формирует»,",
        "     точка — покой. Цвет: синий — считывает, жёлтый — формирует.",
        "2. Напряжение в линии — знак: «+» положительная полярность, "
        "«−» отрицательная, «×» противоречие",
        "     датчиков PVS/NVS, СЕРАЯ точка — напряжения нет. Знак "
        "краснеет при противоречии.",
        "3. Ток, мА — значение тока АЦП процессора A (только цепи К/ОК "
        "и Н/ОН). Цвет фона — ступень по режиму SETUP из диагностики:",
        "     тёмный — режим «нет», синий — шунт/балласт (малый ток), "
        "коричневый — формирование +/− (большой ток).",
        "4. Шунт — резистор, повёрнутый на 90° (вертикальный зигзаг): "
        "яркий — наложен на рельсовую",
        "     цепь (или режим «шунт»); только цепи К/ОК и Н/ОН.",
        "5. Балласт — горизонтальный резистор (зигзаг): яркий — "
        "подключено балластное сопротивление",
        "     (или режим «балласт»); только цепь К/ОК.",
        "Состав ячеек — как в самом УТР: у К/ОК — все пять; у Н/ОН нет "
        "балласта; у И/ОИ и ЗС/ОЗС",
        "     нет измерителя тока, шунта и балласта — только направление "
        "и напряжение.",
        "Тот же состав — в панели диагностики, всплывающих подсказках "
        "и строках параметров графика",
        "     канала (у И/ОИ и ЗС/ОЗС график показывает только "
        "направление и напряжение).",
        "Красная точка на одной линии с именем канала — расхождение "
        "процессоров A/B по этому каналу",
        "     (HAL не равен ETH); при расхождении любого канала обводка "
        "заголовка УТР краснеет.",
        "Подпись «линия не активна» — цепь отключена в конфигурационном "
        "файле (рисуется серой,",
        "     график недоступен).",
    };
    for (const char *s2 : lines) {
        p.setPen(Theme::TextDim);
        p.drawText(QPointF(24, ty), QString::fromUtf8(s2));
        ty += 22;
    }
}

// Раздел линий ВОЛС и кросса
void LegendCanvas::paintFiberSection(QPainter &p, qreal y)
{
    QFont sf = Theme::fontBig();
    p.setFont(sf);
    p.setPen(Theme::Text);
    p.drawText(QPointF(24, y), QStringLiteral("Линии ВОЛС и порты"));

    struct Item { int kind; QString text; };
    const Item items[] = {
        { 0, QStringLiteral("кольцо ВОЛС (HSR) между объектами перегона") },
        { 1, QStringLiteral("прямая оптика УТР 1 — УТР 2 внутри сигнальной "
                            "установки") },
        { 2, QStringLiteral("отдельная линия ВОЛС станция — станция "
                            "(мимо сигнальных установок)") },
        { 3, QStringLiteral("О/В — оптический кросс (муфта на линии)") },
        { 4, QStringLiteral("жёлтый квадрат с номером — порт ВОЛС УТР: "
                            "1 — слева, 2 — справа;") },
        { -1, QStringLiteral("свечение — связь есть, magenta — данных по "
                             "порту нет дольше TTL") },
    };
    qreal ty = y + 28;
    for (const Item &it : items) {
        switch (it.kind) {
            case 0:
                p.setPen(QPen(Theme::Fiber, 3));
                p.drawLine(QPointF(30, ty - 10), QPointF(86, ty - 10));
                break;
            case 1:
                p.setPen(QPen(Theme::Fiber, 3, Qt::DashLine));
                p.drawLine(QPointF(30, ty - 10), QPointF(86, ty - 10));
                break;
            case 2:
                p.setPen(QPen(Theme::Fiber, 3, Qt::DotLine));
                p.drawLine(QPointF(30, ty - 10), QPointF(86, ty - 10));
                break;
            case 3: {
                p.setBrush(Theme::CrossBg);
                p.setPen(QPen(Theme::Fiber, 1.4));
                p.drawRect(QRectF(38, ty - 19, 40, 18));
                break;
            }
            case 4: {
                p.setBrush(Theme::Fiber);
                p.setPen(QPen(Theme::PortEdge, 1.2));
                p.drawRect(QRectF(44, ty - 20, 26, 26));
                QFont pf = Theme::fontSmall();
                pf.setBold(true);
                p.setFont(pf);
                p.setPen(Theme::TextDark);
                p.drawText(QRectF(44, ty - 20, 26, 26), Qt::AlignCenter,
                           QStringLiteral("1"));
                break;
            }
        }
        QFont bf = Theme::fontNorm();
        p.setFont(bf);
        p.setPen(Theme::TextDim);
        p.drawText(QPointF(108, ty), it.text);
        ty += 30;
    }
}

// Раздел цветовых ступеней тока
void LegendCanvas::paintCurrentSection(QPainter &p, qreal y)
{
    QFont sf = Theme::fontBig();
    p.setFont(sf);
    p.setPen(Theme::Text);
    p.drawText(QPointF(24, y), QStringLiteral("Ступени тока"));

    struct { QColor c; QString text; } items[] = {
        { Theme::Muted,  QStringLiteral("ток: нет — |АЦП| ниже порога Н "
                                         "(по умолчанию 50 ед. = 5 мА)") },
        { Theme::Info,   QStringLiteral("ток: малый — между порогами Н и В "
                                         "(50..300 ед. = 5..30 мА)") },
        { Theme::Brown,  QStringLiteral("ток: большой — выше порога В "
                                         "(300 ед. = 30 мА и выше)") },
    };
    qreal ty = y + 28;
    for (const auto &it : items) {
        p.setBrush(it.c);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRectF(30, ty - 14, 34, 16), 3, 3);
        QFont bf = Theme::fontNorm();
        p.setFont(bf);
        p.setPen(Theme::TextDim);
        p.drawText(QPointF(78, ty), it.text);
        ty += 28;
    }
    p.setFont(Theme::fontSmall());
    p.setPen(Theme::Muted);
    p.drawText(QPointF(78, ty + 4), QStringLiteral(
        "значения порогов и пересчёт АЦП→мА задаются в конфигурационном "
        "файле (секция display)"));
}

// Раздел отказов и предупреждений
void LegendCanvas::paintFailSection(QPainter &p, qreal y)
{
    QFont sf = Theme::fontBig();
    p.setFont(sf);
    p.setPen(Theme::Text);
    p.drawText(QPointF(24, y), QStringLiteral("Отказы и предупреждения"));

    struct { QColor c; bool frame; QString text; } items[] = {
        { Theme::Magenta, false, QStringLiteral(
            "фиолетовый корпус, «НЕТ ДАННЫХ» — телеметрия УТР не приходила "
            "дольше TTL;") },
        { QColor(),       false, QStringLiteral(
            "проверьте питание УТР, ВОЛС или медиаконвертер. При "
            "воспроизведении архива это") },
        { QColor(),       false, QStringLiteral(
            "означает молчание модуля в записи (между полными снимками — "
            "норма).") },
        { Theme::Err, true, QStringLiteral(
            "красная обводка заголовка УТР и красная точка у канала — "
            "расхождение процессоров A/B;") },
        { QColor(),      false, QStringLiteral(
            "когда расхождение исчезает, обводка возвращается к обычной.") },
        { Theme::Info,   true, QStringLiteral(
            "жёлтые предупреждения FSFB/2 в панели диагностики — потеря "
            "или повреждение пакетов") },
        { QColor(),      false, QStringLiteral(
            "канала обмена (контроль по SEQ, CRC и таймаутам ответов).") },
    };
    qreal ty = y + 28;
    for (const auto &it : items) {
        if (it.c.isValid()) {
            if (it.frame) {
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(it.c, 1.6));
                p.drawRoundedRect(QRectF(28, ty - 16, 38, 18), 3, 3);
            } else {
                p.setBrush(it.c);
                p.setPen(Qt::NoPen);
                p.drawRoundedRect(QRectF(30, ty - 14, 34, 16), 3, 3);
            }
        }
        QFont bf = Theme::fontNorm();
        p.setFont(bf);
        p.setPen(Theme::TextDim);
        p.drawText(QPointF(78, ty), it.text);
        ty += 24;
    }
}

// Раздел «Управление» — мышь и горячие клавиши
void LegendCanvas::paintControlsSection(QPainter &p, qreal y)
{
    QFont sf = Theme::fontBig();
    p.setFont(sf);
    p.setPen(Theme::Text);
    p.drawText(QPointF(24, y), QStringLiteral("Управление (мышь и клавиши)"));

    QFont bf = Theme::fontNorm();
    p.setFont(bf);
    qreal ty = y + 28;
    const char *lines[] = {
        "Щелчок по корпусу УТР — панель диагностики этого УТР.",
        "Щелчок по строке канала — окно графика канала (мА/АЦП и параметры).",
        "Двойной щелчок по УТР — график канала К/ОК.",
        "Ctrl + колесо мыши — масштаб мнемосхемы вокруг курсора;",
        "     кнопки панели «+», «домик», «−» — приблизить, по размеру, "
        "отдалить.",
        "Ctrl+ / Ctrl- — больше / меньше рядов перегона; Ctrl+0 — "
        "автоматическая раскладка.",
        "     Выбранное число рядов запоминается и действует после "
        "перезапуска.",
        "График канала: колесо мыши — масштаб по времени (вокруг курсора);",
        "     перетаскивание — панорама истории; двойной щелчок — сброс "
        "(окно 5 мин, слежение).",
        "Архив: щелчок по дорожке ползунка — переход в точку; время — "
        "в подсказке ползунка;",
        "     кнопка «Перейти» — к заданному времени (автоматически "
        "открывается нужный часовой файл).",
        "Двойной щелчок по легенде на схеме — это окно подробной легенды.",
    };
    for (const char *s : lines) {
        p.setPen(Theme::TextDim);
        p.drawText(QPointF(24, ty), QString::fromUtf8(s));
        ty += 22;
    }
}

// ---------------------------------------------------------------------------
// SchemeLegendWindow
// ---------------------------------------------------------------------------
SchemeLegendWindow::SchemeLegendWindow(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Легенда обозначений мнемосхемы"));
    setModal(false);
    setAttribute(Qt::WA_DeleteOnClose);
    // Окно УМЕНЬШАЕМОЕ: содержимое прокручивается, начальный размер меньше
    // полной высоты легенды — полосы прокрутки появляются сразу
    resize(1000, 800);
    setSizeGripEnabled(true);

    auto *scroll = new QScrollArea(this);
    auto *canvas = new LegendCanvas(scroll);
    scroll->setWidget(canvas);
    // Фиксированная ширина содержимого: по вертикали прокрутка, по
    // горизонтали — полоса при узком окне
    scroll->setWidgetResizable(false);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->addWidget(scroll);
}

void SchemeLegendWindow::closeEvent(QCloseEvent *ev)
{
    // Окно уничтожается (WA_DeleteOnClose) — MainWindow удалит его из карты
    QDialog::closeEvent(ev);
}
