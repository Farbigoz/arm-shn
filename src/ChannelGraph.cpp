#include "ChannelGraph.h"
#include "Theme.h"
#include "UtrItem.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollBar>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtGlobal>

#include <algorithm>
#include <cmath>

// ---------------------------------------------------------------------------
// Вспомогательные функции
// ---------------------------------------------------------------------------
namespace {

// «Красивый» верх автомасштаба
double niceCeil(double v)
{
    static const double steps[] = { 0.2, 0.5, 1, 2, 5, 10, 20, 50, 100, 200,
                                    400, 600, 800, 1000, 1500, 2000, 3000,
                                    4000, 6000, 10000 };
    for (double s : steps)
        if (v <= s) return s;
    return v * 1.2;
}

// Шаг горизонтальной сетки времени — «красивый», ~8 делений на окно
qint64 niceTimeStep(qint64 windowMs)
{
    static const qint64 steps[] = { 10000, 15000, 30000, 60000, 120000,
                                    300000, 600000, 900000, 1800000 };
    for (qint64 s : steps)
        if (windowMs / s <= 8) return s;
    return 3600000;
}

// Верхняя граница высоты строки параметров у цепей без АЦП (И/ОИ,
// ЗС/ОЗС): строки растягиваются на высоту окна, но не шире этого —
// чтобы на большом окне ячейки не стали чрезмерными
constexpr qreal kRowHMax = 96.0;

// Идентификаторы строк параметров. Порядок — как в строке канала
// мнемосхемы: сначала НАПРАВЛЕНИЕ, затем НАПРЯЖЕНИЕ (поменяны местами
// по замечанию оператора), после них — шунт/балласт, статус и режим.
enum ParamRow {
    PrDir = 0,   // направление работы
    PrVolt,      // напряжение (датчики PVS/NVS)
    PrPol,       // полярность напряжения
    PrShnt,      // шунт
    PrBlst,      // балласт
    PrStatus,    // статус (HAL_STATUS)
    PrSetup      // режим (SETUP)
};

// Цепи, снабжённые измерителем тока (АЦП), — как в самом УТР
inline bool channelMetered(int ch)
{
    return ch == utr::ChKOk || ch == utr::ChNOn;
}

// Состав строк параметров канала — повторяет состав ячеек строки
// канала мнемосхемы: у К/ОК все строки; у Н/ОН нет балласта; у И/ОИ
// и ЗС/ОЗС — только направление и напряжение (+ полярность, статус
// и режим): измерителя тока, шунта и балласта в этих цепях нет.
QVector<int> paramRowsForChannel(int ch)
{
    QVector<int> rows;
    rows << PrDir << PrVolt << PrPol;
    if (channelMetered(ch))
        rows << PrShnt;
    if (ch == utr::ChKOk)
        rows << PrBlst;
    rows << PrStatus << PrSetup;
    return rows;
}

const char *paramRowLabel(int row)
{
    switch (row) {
        case PrDir:    return "Направл.";
        case PrVolt:   return "Напряж.";
        case PrPol:    return "Полярн.";
        case PrShnt:   return "Шунт";
        case PrBlst:   return "Балласт";
        case PrStatus: return "Статус";
        case PrSetup:  return "Режим";
    }
    return "";
}

// Краткая подпись статуса для ячейки строки параметров
QString statusShortName(int s)
{
    switch (s) {
        case utr::StUnkn:   return QStringLiteral("?");
        case utr::StNone:   return QStringLiteral("нет");
        case utr::StPosU:   return QStringLiteral("+U");
        case utr::StNegU:   return QStringLiteral("\u2212U");
        case utr::StPosILo: return QStringLiteral("+i");
        case utr::StNegILo: return QStringLiteral("\u2212i");
        case utr::StPosIHi: return QStringLiteral("+I");
        case utr::StNegIHi: return QStringLiteral("\u2212I");
    }
    return QString::number(s);
}

// Краткая подпись режима (SETUP) для ячейки строки параметров
QString setupShortName(int s)
{
    switch (s) {
        case utr::SuShnt:    return QStringLiteral("ШНТ");
        case utr::SuPos:     return QStringLiteral("+U");
        case utr::SuNeg:     return QStringLiteral("\u2212U");
        case utr::SuPosBlst: return QStringLiteral("+U\u0411");
        case utr::SuNegBlst: return QStringLiteral("\u2212U\u0411");
    }
    return QStringLiteral("\u2014");
}

// Значок внутри ячейки строки параметров — тот же язык мнемографики,
// что и на схеме (знак напряжения/стрелка/резистор/подписи)
QString polarityText(int p);   // определена ниже по файлу
void drawParamGlyph(QPainter &p, int row, const utr::ChannelData &c,
                    const QRectF &rc)
{
    const QColor gc = Theme::TextDark;   // тёмный значок на цветном фоне
    switch (row) {
        case PrDir: // Направл. — стрелка влево/вправо
            if (rc.width() >= 18)
                UtrItem::drawDirection(&p, rc.adjusted(1, 2, -1, -2),
                                       c.direction(), gc);
            break;
        case PrVolt: // Напряж. — знак полярности (+/−/×/•)
            if (rc.width() >= 16)
                UtrItem::drawVoltageSign(&p, rc.adjusted(1, 2, -1, -2),
                                         c.polarity() == 2 ? Theme::Err : gc,
                                         c.polarity());
            break;
        case PrPol: // Полярн. — знак «+»/«−»/«±!»
            if (rc.width() >= 14) {
                QFont f = Theme::fontSmall();
                f.setBold(true);
                p.setFont(f);
                p.setPen(gc);
                p.drawText(rc, Qt::AlignCenter, polarityText(c.polarity()));
            }
            break;
        case PrShnt: // Шунт — вертикальный резистор (повёрнут на 90°)
            if (rc.width() >= 12)
                UtrItem::drawResistor(&p, rc.adjusted(0, 2, 0, -2),
                                      true, gc, gc, true);
            break;
        case PrBlst: // Балласт — горизонтальный резистор
            if (rc.width() >= 14)
                UtrItem::drawResistor(&p, rc.adjusted(0, 2, 0, -2),
                                      true, gc, gc);
            break;
        case PrStatus: // Статус — краткая подпись
            if (rc.width() >= 22) {
                QFont f = Theme::fontTiny();
                f.setBold(true);
                p.setFont(f);
                p.setPen(gc);
                p.drawText(rc, Qt::AlignCenter, statusShortName(c.halStatus));
            }
            break;
        case PrSetup: // Режим — краткая подпись
            if (rc.width() >= 26) {
                QFont f = Theme::fontTiny();
                f.setBold(true);
                p.setFont(f);
                p.setPen(gc);
                p.drawText(rc, Qt::AlignCenter, setupShortName(c.setup));
            }
            break;
    }
}

// Цвет ячейки строки параметров (QColor() — пустой, ячейки нет)
QColor paramRowColor(int row, const utr::ChannelData &c, bool alive)
{
    if (!alive)
        return QColor();
    switch (row) {
        case PrDir: // Направл. — направление работы канала
            if (c.direction() == utr::DirRecv) return Theme::Info;
            if (c.direction() == utr::DirTran) return Theme::Fiber;
            return QColor();
        case PrVolt: // Напряж. — напряжение на линии (датчики PVS/NVS)
            if (c.hasVoltage()) return Theme::Fiber;
            return QColor();
        case PrPol: // Полярн. — полярность напряжения
            switch (c.polarity()) {
                case 1:  return Theme::Ok;     // +
                case -1: return Theme::Info;    // −
                case 2:  return Theme::Err;     // ±! противоречие датчиков
            }
            return QColor();
        case PrShnt: // Шунт
            return c.shnt ? Theme::Brown : QColor();
        case PrBlst: // Балласт
            return c.blst ? Theme::Brown : QColor();
        case PrStatus: // Статус — измеренный статус канала (HAL_STATUS)
            switch (c.halStatus) {
                case utr::StPosU:  case utr::StNegU:  return Theme::Ok;
                case utr::StPosILo: case utr::StNegILo: return Theme::Info;
                case utr::StPosIHi: case utr::StNegIHi: return Theme::Brown;
                case utr::StUnkn: return Theme::Muted;
            }
            return QColor();
        case PrSetup: // Режим — режим работы (SETUP)
            switch (c.setup) {
                case utr::SuShnt: return Theme::Fiber;
                case utr::SuPos:  case utr::SuNeg:  return Theme::Info;
                case utr::SuPosBlst: case utr::SuNegBlst: return Theme::Brown;
            }
            return QColor();
    }
    return QColor();
}

QString polarityText(int p)
{
    switch (p) {
        case 1:  return QStringLiteral("+");
        case -1: return QStringLiteral("\u2212");
        case 2:  return QStringLiteral("\u00B1!");
    }
    return QStringLiteral("нет");
}

QString directionText(utr::Direction d)
{
    if (d == utr::DirRecv) return QStringLiteral("считыв.");
    if (d == utr::DirTran) return QStringLiteral("формир.");
    return QStringLiteral("нет");
}

} // namespace

// ---------------------------------------------------------------------------
// SeriesPlot
// ---------------------------------------------------------------------------
SeriesPlot::SeriesPlot(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(340);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMouseTracking(true);
}

void SeriesPlot::configure(GraphIndicator ind, const SchemeSettings *settings,
                          int channel)
{
    m_ind = ind;
    m_settings = settings;
    m_channel = channel;
    update();
}

void SeriesPlot::setData(const QVector<GraphRawSample> *data, qint64 windowMs)
{
    m_data = data;
    m_windowMs = windowMs > 0 ? windowMs : 300000;
    update();
}

void SeriesPlot::setFollow(bool on)
{
    m_follow = on;
    update();
}

// Правый край окна при выключенном слежении (полоса прокрутки)
void SeriesPlot::setViewEndMs(qint64 endMs)
{
    m_follow = false;
    m_viewEndMs = endMs;
    update();
}

qint64 SeriesPlot::viewEndMs() const
{
    if (m_follow || !m_data || m_data->isEmpty())
        return (m_data && !m_data->isEmpty()) ? m_data->last().t : 0;
    return m_viewEndMs;
}

double SeriesPlot::valueOf(const utr::ChannelData &c, bool cpuB) const
{
    const int raw = cpuB ? c.adcB : c.adcA;
    return m_ind == GraphIndicator::Current ? raw * m_settings->adcToMa
                                             : double(raw);
}

QString SeriesPlot::valueUnit() const
{
    return m_ind == GraphIndicator::Current ? QStringLiteral("мА")
                                            : QStringLiteral("ед");
}

double SeriesPlot::Geom::xOf(qint64 t) const
{
    const double rel = double(tEnd - t) / double(windowMs);
    return plot.right() - rel * plot.width();
}

qreal SeriesPlot::Geom::rowTop(int row) const
{
    return rows.top() + row * rowH;
}

// Время в позиции x (обратная задача к xOf) — для зума вокруг курсора
qint64 SeriesPlot::timeAt(const Geom &g, double x) const
{
    const double rel = (g.plot.right() - x) / g.plot.width();
    return g.tEnd - qint64(rel * double(m_windowMs));
}

void SeriesPlot::computeGeom(Geom &g) const
{
    g.rc = rect().adjusted(0, 0, -1, -1);
    const int nRows = paramRowsForChannel(m_channel).size();
    if (channelMetered(m_channel)) {
        // Низ: подписи времени + строки параметров (состав — по каналу) +
        // легенда серий + статистика
        const int bottomExtra = 24 + int(nRows * kRowH) + 24 + 22 + 6;
        g.plot = g.rc.adjusted(78, 46, -16, -bottomExtra);
        g.rows = QRectF(g.plot.left(), g.plot.bottom() + 24,
                        g.plot.width(), nRows * kRowH);
        g.rowH = kRowH;
    } else {
        // Цепь без АЦП (И/ОИ, ЗС/ОЗС): главное поле кривой НЕ показывается
        // (данных в этих цепях нет) — вместо него строки дискретных
        // параметров занимают всё окно. Полоса нулевой высоты сверху —
        // ось времени; прямоугольник plot сохраняет привязку координат X
        // (зум, панорама, перекрестие работают по всей ширине).
        const qreal left = g.rc.left() + 78, top = g.rc.top() + 46;
        const qreal w = g.rc.width() - 78 - 16;
        g.plot = QRectF(left, top, w, 0);
        const qreal statsArea = 22 + 6;      // строка статистики снизу
        const qreal avail = g.rc.bottom() - statsArea - (top + 24);
        g.rowH = qBound(kRowH, qreal(avail) / nRows, kRowHMax);
        g.rows = QRectF(left, top + 24, w, g.rowH * nRows);
    }
    g.tEnd = viewEndMs();
    g.windowMs = m_windowMs;
}

// ---------------------------------------------------------------------------
// Отрисовка
// ---------------------------------------------------------------------------
void SeriesPlot::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    Geom g;
    computeGeom(g);
    const QRectF rc = g.rc;
    const QRectF plot = g.plot;
    // Цепь с измерителем тока (К/ОК, Н/ОН) — поле с кривой АЦП/тока;
    // цепь без АЦП (И/ОИ, ЗС/ОЗС) — поле НЕ показывается, окно занято
    // строками дискретных параметров
    const bool metered = channelMetered(m_channel);

    p.fillRect(rc, Theme::Bg);
    if (metered) {
        p.setPen(QPen(Theme::Frame, 1));
        p.setBrush(Theme::PlotBg);
        p.drawRect(plot);
    }

    // Заголовок: показатель (у цепей без измерителя тока — постоянная
    // подсказка, что кривой нет)
    QFont tf = Theme::fontNorm();
    tf.setBold(true);
    p.setFont(tf);
    p.setPen(Theme::Text);
    p.drawText(QPointF(plot.left() + 6, plot.top() - 12),
               !channelMetered(m_channel)
                   ? QStringLiteral("Дискретные параметры (цепь без АЦП)")
                   : (m_ind == GraphIndicator::Current
                          ? QStringLiteral("Ток, мА")
                          : QStringLiteral("АЦП, ед")));

    if (!m_data || m_data->isEmpty()) {
        p.setFont(Theme::fontNorm());
        p.setPen(Theme::Muted);
        p.drawText(metered ? plot : QRectF(g.rows), Qt::AlignCenter,
                   QStringLiteral("нет данных телеметрии"));
        return;
    }

    const qint64 tEnd = g.tEnd;
    const qint64 tFrom = tEnd - m_windowMs;

    // Видимые сэмплы
    int firstVis = -1;
    for (int i = 0; i < m_data->size(); ++i)
        if ((*m_data)[i].t >= tFrom) { firstVis = i; break; }
    if (firstVis < 0)
        firstVis = m_data->size();
    const int lastIdx = m_data->size() - 1;

    // Есть ли данные АЦП в окне
    bool anyAdc = false;
    for (int i = firstVis; i <= lastIdx; ++i)
        if ((*m_data)[i].ch.hasAdc) { anyAdc = true; break; }

    // Пороги АЦП в единицах показателя
    const double adcToMa = m_settings ? m_settings->adcToMa : 0.1;
    const double hi = m_ind == GraphIndicator::Current
        ? (m_settings ? m_settings->adcHi : 300) * adcToMa
        : double(m_settings ? m_settings->adcHi : 300);
    const double lo = m_ind == GraphIndicator::Current
        ? (m_settings ? m_settings->adcLo : 50) * adcToMa
        : double(m_settings ? m_settings->adcLo : 50);

    double yMin = -1, yMax = 1;
    if (anyAdc) {
        double peak = hi;   // пороги всегда видны на графике
        for (int i = firstVis; i <= lastIdx; ++i) {
            if (!(*m_data)[i].ch.hasAdc) continue;
            peak = std::max(peak, std::fabs(valueOf((*m_data)[i].ch, false)));
            peak = std::max(peak, std::fabs(valueOf((*m_data)[i].ch, true)));
        }
        const double top = niceCeil(peak * 1.15);
        yMin = -top;
        yMax = top;
    }

    auto yOf = [&plot, yMin, yMax](double v) {
        return plot.bottom() - (v - yMin) / (yMax - yMin) * plot.height();
    };

    // --- Горизонтальная сетка и подписи Y -----------------------------------
    p.setFont(Theme::fontSmall());
    if (anyAdc) {
        const double span = yMax - yMin;
        double step = span / 6;
        const double mag = std::pow(10.0, std::floor(std::log10(step)));
        const double norm = step / mag;
        if (norm < 1.5)       step = mag;
        else if (norm < 3.5)  step = 2 * mag;
        else if (norm < 7.5)  step = 5 * mag;
        else                  step = 10 * mag;
        const double y0 = std::ceil(yMin / step) * step;
        const int dec = std::max(0, int(std::ceil(-std::log10(step))));
        for (double v = y0; v <= yMax + 1e-9; v += step) {
            const double y = yOf(v);
            if (y < plot.top() - 1 || y > plot.bottom() + 1)
                continue;
            p.setPen(QPen(std::fabs(v) < step / 2 ? Theme::Line : Theme::Grid,
                          1, std::fabs(v) < step / 2 ? Qt::SolidLine
                                                     : Qt::DotLine));
            p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
            p.setPen(Theme::TextDim);
            p.drawText(QRectF(rc.left() + 2, y - 10, 70, 20),
                       Qt::AlignVCenter | Qt::AlignRight,
                       QString::number(v, 'f', dec));
        }

        // Пороговые линии АЦП В/Н (пунктир, подпись слева)
        const struct { double v; const char *name; } thr[] = {
            { hi, "В" }, { lo, "Н" }, { -lo, "Н" }, { -hi, "В" },
        };
        for (const auto &t : thr) {
            const double y = yOf(t.v);
            if (y < plot.top() || y > plot.bottom())
                continue;
            p.setPen(QPen(Theme::Line, 1, Qt::DashLine));
            p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
            p.setPen(Theme::TextDim);
            p.drawText(QPointF(plot.left() + 6, y - 3),
                       QStringLiteral("%1 %2")
                           .arg(QString::fromUtf8(t.name),
                                QString::number(std::fabs(t.v), 'f', 1)));
        }
    }

    // --- Вертикальная сетка времени (общая для кривой и строк) --------------
    {
        const qint64 step = niceTimeStep(m_windowMs);
        p.setFont(Theme::fontSmall());
        for (qint64 t = tEnd - tEnd % step; t > tFrom; t -= step) {
            const double x = g.xOf(t);
            if (x < plot.left())
                continue;
            p.setPen(QPen(Theme::Grid, 1, Qt::DotLine));
            p.drawLine(QPointF(x, plot.top()),
                       QPointF(x, g.rows.bottom() + 4));
            p.setPen(Theme::TextDim);
            p.drawText(QRectF(x - 44, plot.bottom() + 4, 88, 18),
                       Qt::AlignHCenter | Qt::AlignTop,
                       QDateTime::fromMSecsSinceEpoch(t)
                           .toString(QStringLiteral("HH:mm:ss")));
        }
    }

    // --- Серии A и B -----------------------------------------------------------
    const QColor colA = Theme::Info;
    const QColor colB = Theme::Fiber;
    if (anyAdc) {
        for (int pass = 0; pass < 2; ++pass) {
            const bool cpuB = pass == 1;
            QPainterPath path;
            bool started = false;
            for (int i = firstVis; i <= lastIdx; ++i) {
                const GraphRawSample &s = (*m_data)[i];
                if (!s.ch.hasAdc)
                    continue;
                const double x = g.xOf(s.t);
                const double y = yOf(valueOf(s.ch, cpuB));
                if (!started) { path.moveTo(x, y); started = true; }
                else path.lineTo(x, y);
            }
            QPen pen(cpuB ? colB : colA, cpuB ? 1.8 : 2.6);
            if (cpuB)
                pen.setStyle(Qt::DashLine);
            p.setPen(pen);
            p.drawPath(path);
        }
    } else if (metered) {
        // поле кривой показывается только у цепей с АЦП — у И/ОИ и ЗС/ОЗС
        // поля нет вовсе (окно занято строками параметров)
        p.setFont(Theme::fontNorm());
        p.setPen(Theme::Muted);
        p.drawText(plot, Qt::AlignCenter,
                   QStringLiteral("канал не снабжён АЦП\n"
                                   "(измерения не поступают)"));
    }

    // Текущее значение — крупно в правом верхнем углу (только у цепей
    // с измерителем тока)
    if (channelMetered(m_channel)) {
        const GraphRawSample &sm = (*m_data)[lastIdx];
        if (sm.ch.hasAdc) {
            QFont vf = Theme::fontBig();
            vf.setBold(true);
            p.setFont(vf);
            p.setPen(colA);
            p.drawText(QPointF(plot.right() - 340, plot.top() - 12),
                       QStringLiteral("сейчас A %1 · B %2 %3")
                           .arg(valueOf(sm.ch, false), 0, 'f', 1)
                           .arg(valueOf(sm.ch, true), 0, 'f', 1)
                           .arg(valueUnit()));
        } else {
            QFont vf = Theme::fontBig();
            vf.setBold(true);
            p.setFont(vf);
            p.setPen(Theme::Muted);
            p.drawText(QPointF(plot.right() - 340, plot.top() - 12),
                       QStringLiteral("сейчас: —"));
        }
    }

    // --- Строки дискретных параметров ----------------------------------------
    drawParamRows(p, g, firstVis, lastIdx);

    // --- Легенда серий и окно (только у цепей с измерителем тока) ----
    if (channelMetered(m_channel)) {
        QFont sf = Theme::fontSmall();
        p.setFont(sf);
        qreal lx = plot.left() + 4;
        const qreal ly = g.rows.bottom() + 14;
        p.setPen(QPen(colA, 2.6));
        p.drawLine(QPointF(lx, ly - 4), QPointF(lx + 18, ly - 4));
        p.setPen(Theme::TextDim);
        p.drawText(QPointF(lx + 24, ly), QStringLiteral("роль A"));
        lx += 24 + QFontMetrics(sf)
                      .horizontalAdvance(QStringLiteral("роль A")) + 14;
        p.setPen(QPen(colB, 1.8, Qt::DashLine));
        p.drawLine(QPointF(lx, ly - 4), QPointF(lx + 18, ly - 4));
        p.setPen(Theme::TextDim);
        p.drawText(QPointF(lx + 24, ly), QStringLiteral("роль B"));
        lx += 24 + QFontMetrics(sf)
                      .horizontalAdvance(QStringLiteral("роль B")) + 14;
        p.setPen(Theme::TextDim);
        p.drawText(QPointF(lx, ly),
                   QStringLiteral("пороги: В \u00B1%1 · Н \u00B1%2 · "
                                   "окно %3 мин")
                       .arg(hi, 0, 'f', 1)
                       .arg(lo, 0, 'f', 1)
                       .arg(m_windowMs / 60000));
    }

    // --- Статистика ------------------------------------------------------------
    drawStats(p, g, firstVis, lastIdx);

    // Перекрестие с подсказкой
    if (m_hoverX >= 0)
        drawCrosshair(p, g);

    // Признак потери связи: у цепей с АЦП — внизу поля кривой,
    // у цепей без АЦП (поля нет) — справа от заголовка, над строками
    if (!(*m_data)[lastIdx].alive) {
        QFont af = Theme::fontSmall();
        af.setBold(true);
        p.setFont(af);
        p.setPen(Theme::Magenta);
        if (metered) {
            p.drawText(QRectF(plot), Qt::AlignHCenter | Qt::AlignBottom,
                       QStringLiteral("данные не приходят (TTL)"));
        } else {
            p.drawText(QRectF(plot.left() + 300, plot.top() - 22,
                              plot.width() - 300, 20),
                       Qt::AlignRight | Qt::AlignVCenter,
                       QStringLiteral("данные не приходят (TTL)"));
        }
    }
}

// Строки параметров: подписи слева, цветные ячейки по оси времени.
// Состав строк — по типу цепи (как в самом УТР): у К/ОК — все; у Н/ОН
// нет балласта; у И/ОИ и ЗС/ОЗС — только направление и напряжение
// (+ полярность, статус и режим).
void SeriesPlot::drawParamRows(QPainter &p, const Geom &g,
                               int firstVis, int lastIdx) const
{
    p.save();

    const QVector<int> rows = paramRowsForChannel(m_channel);

    // Подписи строк и лёгкие разделители (высота строки — от канала:
    // без АЦП строки крупнее, на всю высоту окна)
    p.setFont(Theme::fontTiny());
    for (int r = 0; r < rows.size(); ++r) {
        const qreal top = g.rowTop(r);
        p.setPen(QPen(Theme::Grid, 1, Qt::DotLine));
        p.drawLine(QPointF(g.rows.left(), top),
                   QPointF(g.rows.right(), top));
        p.setPen(Theme::TextDim);
        p.drawText(QRectF(g.rc.left() + 2, top + 2, 72, g.rowH - 2),
                   Qt::AlignVCenter | Qt::AlignRight,
                   QString::fromUtf8(paramRowLabel(rows[r])));
    }
    p.setPen(QPen(Theme::Grid, 1, Qt::DotLine));
    p.drawLine(QPointF(g.rows.left(), g.rows.bottom()),
               QPointF(g.rows.right(), g.rows.bottom()));

    // Ячейки: каждая занимает интервал от своего сэмпла до следующего;
    // внутри ячейки — значок мнемографики (стрелка, знак напряжения,
    // резистор, рельс, подписи), если ячейка достаточно широка
    for (int r = 0; r < rows.size(); ++r) {
        const int rowId = rows[r];
        const qreal top = g.rowTop(r);
        for (int i = firstVis; i <= lastIdx; ++i) {
            const GraphRawSample &s = (*m_data)[i];
            const double x0 = g.xOf(s.t);
            const double x1 = (i < lastIdx) ? g.xOf((*m_data)[i + 1].t)
                                            : g.plot.right();
            if (x1 <= g.rows.left())
                continue;
            const QColor col = paramRowColor(rowId, s.ch, s.alive);
            if (!col.isValid())
                continue;
            const double xa = std::max(x0, g.rows.left());
            const double xb = std::min(x1, g.rows.right());
            if (xb - xa <= 0.05)
                continue;
            const QRectF cell(xa, top + 3, xb - xa - 0.5, g.rowH - 6);
            p.fillRect(cell, col);
            drawParamGlyph(p, rowId, s.ch, cell);
        }
    }
    p.restore();
}

// Строка статистики под строками параметров
void SeriesPlot::drawStats(QPainter &p, const Geom &g,
                           int firstVis, int lastIdx) const
{
    QString text;
    bool anyAdc = false;
    double lo = 0, hi = 0, sum = 0;
    int nAdc = 0;
    for (int i = firstVis; i <= lastIdx; ++i) {
        if (!(*m_data)[i].ch.hasAdc) continue;
        anyAdc = true;
        const double v = valueOf((*m_data)[i].ch, false);   // статистика по роли A
        if (nAdc == 0) { lo = hi = v; }
        lo = std::min(lo, v);
        hi = std::max(hi, v);
        sum += v;
        ++nAdc;
    }
    int points = 0;
    for (int i = firstVis; i <= lastIdx; ++i)
        if ((*m_data)[i].alive) ++points;

    const GraphRawSample &sm = (*m_data)[lastIdx];
    const QString indName = m_ind == GraphIndicator::Current
        ? QStringLiteral("ток мА") : QStringLiteral("АЦП ед");
    if (anyAdc && sm.ch.hasAdc) {
        text = QStringLiteral(
            "%1: сейчас A %2 · B %3 · мин %4 · ср %5 · макс %6 · "
            "точек %7 · диапазон %8 с · роль A")
            .arg(indName)
            .arg(valueOf(sm.ch, false), 0, 'f', 1)
            .arg(valueOf(sm.ch, true), 0, 'f', 1)
            .arg(lo, 0, 'f', 1)
            .arg(nAdc ? sum / nAdc : 0.0, 0, 'f', 1)
            .arg(hi, 0, 'f', 1)
            .arg(points)
            .arg(m_windowMs / 1000);
    } else if (anyAdc) {
        text = QStringLiteral(
            "%1: мин %2 · ср %3 · макс %4 · точек %5 · диапазон %6 с · роль A")
            .arg(indName)
            .arg(lo, 0, 'f', 1)
            .arg(nAdc ? sum / nAdc : 0.0, 0, 'f', 1)
            .arg(hi, 0, 'f', 1)
            .arg(points)
            .arg(m_windowMs / 1000);
    } else {
        text = QStringLiteral(
            "канал не снабжён АЦП — показана только дискретная индикация · "
            "точек %1 · диапазон %2 с")
            .arg(points)
            .arg(m_windowMs / 1000);
    }

    QFont sf = Theme::fontSmall();
    p.setFont(sf);
    p.setPen(Theme::Text);
    // У цепей с АЦП под строками — легенда серий (роль A/B), поэтому
    // статистика ниже; без АЦП легенды нет — статистика сразу под строками
    p.drawText(QPointF(g.plot.left() + 4,
                        g.rows.bottom() + (channelMetered(m_channel) ? 36 : 20)),
               text);
}

// Перекрестие: вертикаль на ближайшем сэмпле + маркеры серий
void SeriesPlot::drawCrosshair(QPainter &p, const Geom &g) const
{
    const int idx = nearestSample(g);
    if (idx < 0)
        return;
    const double x = g.xOf((*m_data)[idx].t);
    if (x < g.plot.left() || x > g.plot.right())
        return;
    p.setPen(QPen(Theme::Text, 1, Qt::DashLine));
    p.drawLine(QPointF(x, g.plot.top()), QPointF(x, g.rows.bottom()));

    // Маркеры на кривых A/B
    const utr::ChannelData &c = (*m_data)[idx].ch;
    if (c.hasAdc) {
        double yMin = -1, yMax = 1;
        // масштаб тот же, что и у кривой: пересчитаем по видимым данным
        double peak = 0;
        const qint64 tFrom = g.tEnd - m_windowMs;
        for (int i = 0; i < m_data->size(); ++i) {
            if ((*m_data)[i].t < tFrom) continue;
            if (!(*m_data)[i].ch.hasAdc) continue;
            peak = std::max(peak, std::fabs(valueOf((*m_data)[i].ch, false)));
            peak = std::max(peak, std::fabs(valueOf((*m_data)[i].ch, true)));
        }
        const double hi = m_ind == GraphIndicator::Current
            ? m_settings->adcHi * m_settings->adcToMa : double(m_settings->adcHi);
        peak = std::max(peak, hi);
        const double top = niceCeil(peak * 1.15);
        yMin = -top; yMax = top;
        auto yOf = [&g, yMin, yMax](double v) {
            return g.plot.bottom()
                 - (v - yMin) / (yMax - yMin) * g.plot.height();
        };
        const QPointF pa(x, yOf(valueOf(c, false)));
        const QPointF pb(x, yOf(valueOf(c, true)));
        p.setPen(QPen(Theme::Info, 2));
        p.setBrush(Theme::Bg);
        p.drawEllipse(pa, 4, 4);
        p.setPen(QPen(Theme::Fiber, 2));
        p.drawEllipse(pb, 3, 3);
    }
    // время под перекрестием
    p.setFont(Theme::fontTiny());
    p.setPen(Theme::TextDim);
    p.drawText(QRectF(x - 52, g.plot.bottom() + 4, 104, 14),
               Qt::AlignHCenter | Qt::AlignTop,
               QDateTime::fromMSecsSinceEpoch((*m_data)[idx].t)
                   .toString(QStringLiteral("HH:mm:ss.zzz")));
}

// Текст подсказки перекрестия. Состав — по типу цепи (как в самом
// УТР): шунт/балласт указываются только у цепей, где они есть;
// направление — перед напряжением (как в строке канала).
QString SeriesPlot::crosshairText(const Geom &g) const
{
    const int idx = nearestSample(g);
    if (idx < 0)
        return QString();
    const GraphRawSample &s = (*m_data)[idx];
    const utr::ChannelData &c = s.ch;
    const QString indName = m_ind == GraphIndicator::Current
        ? QStringLiteral("ток, мА") : QStringLiteral("АЦП, ед");
    QString head = QDateTime::fromMSecsSinceEpoch(s.t)
                       .toString(QStringLiteral("dd.MM.yyyy HH:mm:ss.zzz"));
    if (!s.alive)
        head += QStringLiteral("  (нет данных)");
    QString vals;
    if (channelMetered(m_channel)) {
        vals = c.hasAdc
                   ? QStringLiteral("%1: A %2 · B %3")
                         .arg(indName)
                         .arg(valueOf(c, false), 0, 'f', 1)
                         .arg(valueOf(c, true), 0, 'f', 1)
                   : QStringLiteral("АЦП: —");
    }
    QString text = head;
    if (!vals.isEmpty())
        text += QStringLiteral("\n%1").arg(vals);
    text += QStringLiteral(
        "\nнаправл.: %1 · напряж.: %2\nполярн.: %3 · статус: %4\nрежим: %5")
        .arg(directionText(c.direction()))
        .arg(c.hasVoltage() ? QStringLiteral("есть") : QStringLiteral("нет"))
        .arg(polarityText(c.polarity()))
        .arg(utr::statusName(c.halStatus))
        .arg(utr::setupName(c.setup));
    if (channelMetered(m_channel))
        text += QStringLiteral(" · шунт: %1")
                    .arg(c.shnt ? QStringLiteral("есть")
                                : QStringLiteral("нет"));
    if (m_channel == utr::ChKOk)
        text += QStringLiteral(" · балласт: %1")
                    .arg(c.blst ? QStringLiteral("есть")
                                : QStringLiteral("нет"));
    return text;
}

// Ближайший сэмпл к позиции перекрестия
int SeriesPlot::nearestSample(const Geom &g) const
{
    if (!m_data || m_data->isEmpty() || m_hoverX < 0)
        return -1;
    const qint64 tFrom = g.tEnd - m_windowMs;
    int best = -1;
    double bestDx = 1e18;
    for (int i = 0; i < m_data->size(); ++i) {
        if ((*m_data)[i].t < tFrom) continue;
        const double dx = std::fabs(g.xOf((*m_data)[i].t) - m_hoverX);
        if (dx < bestDx) { bestDx = dx; best = i; }
    }
    return best;
}

void SeriesPlot::mouseMoveEvent(QMouseEvent *ev)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const QPointF pos = ev->position();
    const QPoint gpos = ev->globalPosition().toPoint();
#else
    const QPointF pos = QPointF(ev->pos());
    const QPoint gpos = ev->globalPos();
#endif
    Geom g;
    computeGeom(g);

    // Панорама: перетаскивание сдвигает окно наблюдения по истории
    if (m_dragging) {
        if (m_data && m_data->size() >= 2) {
            const qint64 t0 = m_data->first().t;
            const qint64 tN = m_data->last().t;
            const qint64 dt = qint64(double(pos.x() - m_dragStartX)
                                      / g.plot.width() * double(m_windowMs));
            qint64 end = m_dragStartEndMs - dt;   // вправо — в прошлое
            if (end > tN) end = tN;
            if (end < t0 + m_windowMs) end = t0 + m_windowMs;
            const bool wasFollow = m_follow;
            if (end >= tN) {
                m_follow = true;
            } else {
                m_follow = false;
                m_viewEndMs = end;
            }
            if (wasFollow != m_follow)
                emit followChanged(m_follow);
            update();
        }
        ev->accept();
        return;
    }

    if (pos.x() >= g.plot.left() - 8 && pos.x() <= g.plot.right() + 8) {
        // над полем графика — курсор «панорама» и перекрестие с подсказкой
        setCursor(Qt::OpenHandCursor);
        m_hoverX = int(pos.x());
        update();
        const QString tip = crosshairText(g);
        if (!tip.isEmpty())
            QToolTip::showText(gpos, tip, this);
    } else if (m_hoverX >= 0) {
        setCursor(Qt::ArrowCursor);
        m_hoverX = -1;
        update();
    } else {
        setCursor(Qt::ArrowCursor);
    }
}

void SeriesPlot::leaveEvent(QEvent *)
{
    if (m_hoverX >= 0) {
        m_hoverX = -1;
        update();
    }
}

void SeriesPlot::mousePressEvent(QMouseEvent *ev)
{
    if (ev->button() == Qt::LeftButton) {
        // Начало панорамы (перетаскивание графика по истории)
        m_dragging = true;
        m_hoverX = -1;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        m_dragStartX = int(ev->position().x());
#else
        m_dragStartX = ev->pos().x();
#endif
        m_dragStartEndMs = viewEndMs();
        setCursor(Qt::ClosedHandCursor);
        ev->accept();
        return;
    }
    QWidget::mousePressEvent(ev);
}

void SeriesPlot::mouseReleaseEvent(QMouseEvent *ev)
{
    if (ev->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        setCursor(Qt::ArrowCursor);
        ev->accept();
        return;
    }
    QWidget::mouseReleaseEvent(ev);
}

// Двойной щелчок — СБРОС вида: окно 5 минут и слежение за свежими данными
void SeriesPlot::mouseDoubleClickEvent(QMouseEvent *ev)
{
    ev->accept();
    emit viewResetRequested();
}

// Колесо мыши — МАСШТАБ по времени. Зум держит под курсором то же время
// (при включённом слежении правый край остаётся на свежих данных —
// масштаб меняется вокруг правого края). Панорамирование истории —
// перетаскиванием или полосой прокрутки.
void SeriesPlot::wheelEvent(QWheelEvent *ev)
{
    if (!m_data || m_data->size() < 2) {
        ev->ignore();
        return;
    }
    const int delta = ev->angleDelta().y();
    if (delta == 0) {
        ev->ignore();
        return;
    }
    Geom g;
    computeGeom(g);
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    const double x = ev->position().x();
#else
    const double x = double(ev->pos().x());
#endif

    // Новое окно: шаг ×1.25, ограничения 10 с .. 60 мин
    qint64 w = (delta > 0) ? qint64(m_windowMs / 1.25)
                           : qint64(m_windowMs * 1.25);
    w = qBound<qint64>(qint64(10000), w, qint64(3600000));
    if (w == m_windowMs) {
        ev->accept();
        return;
    }

    if (!m_follow) {
        // Держим время под курсором на месте
        const qint64 tCursor = timeAt(g, x);
        const double rel = qBound(0.0, double(g.tEnd - tCursor)
                                        / double(m_windowMs), 1.0);
        qint64 end = tCursor + qint64(rel * double(w));
        const qint64 t0 = m_data->first().t;
        const qint64 tN = m_data->last().t;
        if (end > tN) end = tN;
        if (end < t0 + w) end = t0 + w;
        if (end >= tN) {
            m_follow = true;
            emit followChanged(m_follow);
        } else {
            m_viewEndMs = end;
        }
    }
    m_windowMs = w;
    update();
    emit windowZoomChanged(w);
    ev->accept();
}

// ---------------------------------------------------------------------------
// ChannelGraphWindow
// ---------------------------------------------------------------------------
ChannelGraphWindow::ChannelGraphWindow(AppState *state, int module,
                                       int channel, QWidget *parent)
    : QDialog(parent)
    , m_state(state)
    , m_module(module)
    , m_channel(channel)
{
    setWindowTitle(QStringLiteral("График канала УТР"));
    setModal(false);
    resize(1120, 780);

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(10, 10, 10, 10);
    lay->setSpacing(8);

    // Ряд 1: кнопки каналов + «Диагностика УТР»
    auto *row1 = new QHBoxLayout();
    row1->setSpacing(6);
    auto *chGroup = new QButtonGroup(this);
    chGroup->setExclusive(true);
    for (int i = 0; i < utr::ChCount; ++i) {
        auto *b = new QToolButton(this);
        b->setToolButtonStyle(Qt::ToolButtonTextOnly);
        b->setCheckable(true);
        b->setAutoRaise(false);
        b->setMinimumHeight(30);
        b->setMinimumWidth(72);
        connect(b, &QToolButton::clicked, this,
                &ChannelGraphWindow::onChannelButton);
        chGroup->addButton(b);
        m_chButtons[i] = b;
        row1->addWidget(b);
    }
    row1->addStretch(1);
    m_btnDiag = new QPushButton(
        QStringLiteral("Диагностика УТР"), this);
    m_btnDiag->setToolTip(
        QStringLiteral("Открыть панель диагностики этого УТР"));
    connect(m_btnDiag, &QPushButton::clicked, this,
            &ChannelGraphWindow::onDiagnosticsClicked);
    row1->addWidget(m_btnDiag);
    lay->addLayout(row1);

    // Ряд 2: УТР, показатель, окно, слежение, очистка
    auto *row2 = new QHBoxLayout();
    row2->setSpacing(8);
    m_utrBox = new QComboBox(this);
    m_utrBox->setMinimumWidth(280);
    m_utrBox->setToolTip(QStringLiteral("УТР"));
    connect(m_utrBox, QOverload<int>::of(&QComboBox::activated),
            this, &ChannelGraphWindow::onSelectorActivated);
    row2->addWidget(m_utrBox);

    m_indBox = new QComboBox(this);
    m_indBox->setMinimumWidth(150);
    m_indBox->setToolTip(QStringLiteral("Показатель для построения графика"));
    connect(m_indBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ChannelGraphWindow::onIndicatorChanged);
    row2->addWidget(m_indBox);

    m_windowBox = new QComboBox(this);
    m_windowBox->setToolTip(QStringLiteral("Окно наблюдения графика"));
    m_windowBox->addItem(QStringLiteral("1 мин"), qint64(60000));
    m_windowBox->addItem(QStringLiteral("5 мин"), qint64(300000));
    m_windowBox->addItem(QStringLiteral("15 мин"), qint64(900000));
    m_windowBox->addItem(QStringLiteral("60 мин"), qint64(3600000));
    m_windowBox->setCurrentIndex(1);
    connect(m_windowBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ChannelGraphWindow::onWindowChanged);
    row2->addWidget(m_windowBox);

    m_followCheck = new QCheckBox(QStringLiteral("Слежение"), this);
    m_followCheck->setChecked(true);
    m_followCheck->setToolTip(QStringLiteral(
        "Следить за текущим временем: правый край окна — самое свежее "
        "время. Снимите галочку (или прокрутите полосу) для просмотра "
        "истории"));
    connect(m_followCheck, &QCheckBox::toggled, this,
            &ChannelGraphWindow::onFollowToggled);
    row2->addWidget(m_followCheck);

    m_btnClear = new QPushButton(QStringLiteral("Очистить"), this);
    connect(m_btnClear, &QPushButton::clicked, this, &ChannelGraphWindow::clearData);
    row2->addWidget(m_btnClear);
    row2->addStretch(1);
    lay->addLayout(row2);

    m_head = new QLabel(this);
    m_head->setTextFormat(Qt::RichText);
    QFont hf = Theme::fontNorm();
    hf.setBold(true);
    m_head->setFont(hf);
    lay->addWidget(m_head);

    m_plot = new SeriesPlot(this);
    lay->addWidget(m_plot, 1);
    connect(m_plot, &SeriesPlot::followChanged, this,
            &ChannelGraphWindow::onPlotFollowChanged);
    // Колесо — масштаб, двойной щелчок — сброс вида
    connect(m_plot, &SeriesPlot::windowZoomChanged, this,
            &ChannelGraphWindow::onPlotWindowZoom);
    connect(m_plot, &SeriesPlot::viewResetRequested, this,
            &ChannelGraphWindow::onPlotViewReset);

    // Полоса прокрутки истории
    m_hbar = new QScrollBar(Qt::Horizontal, this);
    m_hbar->setToolTip(QStringLiteral(
        "Прокрутка истории канала (влево — раньше). При прокрутке "
        "«Слежение» отключается"));
    connect(m_hbar, &QScrollBar::valueChanged, this,
            &ChannelGraphWindow::onScrollMoved);
    lay->addWidget(m_hbar);

    connect(m_state, &AppState::utrChanged, this, &ChannelGraphWindow::onUtrChanged);
    connect(m_state, &AppState::schemeChanged, this, [this]() {
        rebuildUtrSelector();
        rebuildChannelButtons();
    });
    // v1.0.5 (П4): вход в воспроизведение архива / закрытие архива —
    // история графика строится ЗАНОВО по данным файла. Прежние точки
    // (живой приём до открытия архива) оставались на графике: время
    // новых точек — архивное, получался «разрыв» и график выглядел
    // пустым (точки .umrec при прогоне не долетали — quiet-режим).
    // Теперь: сброс истории + засев первой точкой текущего состояния
    connect(m_state, &AppState::displayReset, this, [this]() {
        clearData();
        if (m_state->hasUtr(m_module))
            appendSample(m_state->utr(m_module));
    });

    m_timer = new QTimer(this);
    m_timer->setInterval(200);
    connect(m_timer, &QTimer::timeout, this, &ChannelGraphWindow::onTick);
    m_timer->start();

    rebuildChannelButtons();
    rebuildIndicatorList();
    rebuildUtrSelector();
}

void ChannelGraphWindow::rebuildChannelButtons()
{
    const SchemeSettings &st = m_state->settings();
    for (int i = 0; i < utr::ChCount; ++i) {
        m_chButtons[i]->setText(st.channelName(i));
        m_chButtons[i]->setEnabled(st.channelActive(i));
        m_chButtons[i]->setToolTip(st.channelActive(i)
            ? QStringLiteral("Канал линейной цепи")
            : QStringLiteral("Цепь не активна (конфигурация)"));
    }
    // текущий канал мог стать неактивным — выбрать первый активный
    if (!st.channelActive(m_channel)) {
        for (int i = 0; i < utr::ChCount; ++i)
            if (st.channelActive(i)) { setChannel(i); break; }
    } else {
        m_chButtons[m_channel]->setChecked(true);
    }
}

void ChannelGraphWindow::rebuildUtrSelector()
{
    const int keep = m_module;
    m_utrBox->blockSignals(true);
    m_utrBox->clear();
    for (const SchemeObject &o : m_state->scheme().objects)
        for (const UtrDesc &u : o.utrs)
            m_utrBox->addItem(QStringLiteral("%1 — %2 (адр %3)")
                                  .arg(o.name, u.label).arg(u.module),
                              u.module);
    m_utrBox->blockSignals(false);
    m_module = keep;
    const int idx = m_utrBox->findData(keep);
    if (idx >= 0)
        m_utrBox->setCurrentIndex(idx);
    // Показатели зависят от канала — пересобрать и применить
    rebuildIndicatorList();
    applyIndicator();
    updateHead();
}

QString ChannelGraphWindow::utrTitle(int module) const
{
    for (const SchemeObject &o : m_state->scheme().objects)
        for (const UtrDesc &u : o.utrs)
            if (u.module == module)
                return QStringLiteral("%1, %2 (адр %3)")
                    .arg(o.name, u.label).arg(u.module);
    return QStringLiteral("УТР (адр %1) — вне схемы").arg(module);
}

void ChannelGraphWindow::setModule(int module)
{
    m_module = module;
    const int idx = m_utrBox->findData(module);
    if (idx >= 0)
        m_utrBox->setCurrentIndex(idx);
    m_raw.clear();
    m_plot->setData(&m_raw, m_windowMs);
    updateScrollRange();
    updateHead();
}

void ChannelGraphWindow::setChannel(int channel)
{
    if (channel < 0 || channel >= utr::ChCount)
        return;
    m_channel = channel;
    for (int i = 0; i < utr::ChCount; ++i)
        m_chButtons[i]->setChecked(i == channel);
    m_raw.clear();
    m_plot->setData(&m_raw, m_windowMs);
    rebuildIndicatorList();
    applyIndicator();
    updateScrollRange();
    updateHead();
}

// Список показателей: только ток (мА) и АЦП (ед) — и только у цепей
// с измерителем тока (К/ОК, Н/ОН); у И/ОИ и ЗС/ОЗС измерителя нет —
// список пуст и отключён, прочие параметры канала показаны строками
// под графиком
void ChannelGraphWindow::rebuildIndicatorList()
{
    const int keepKind = m_keepIndKind;
    m_indBox->blockSignals(true);
    m_indBox->clear();
    if (channelMetered(m_channel)) {
        m_indBox->setEnabled(true);
        m_indBox->setToolTip(QStringLiteral("Показатель для построения графика"));
        m_indBox->addItem(QStringLiteral("Ток, мА"),
                          int(GraphIndicator::Current));
        m_indBox->addItem(QStringLiteral("АЦП, ед"),
                          int(GraphIndicator::Adc));
        const int idx = m_indBox->findData(keepKind);
        m_indBox->setCurrentIndex(idx >= 0 ? idx : 0);
    } else {
        m_indBox->setEnabled(false);
        m_indBox->setToolTip(QStringLiteral(
            "У этой цепи нет измерителя тока (АЦП) — график строится только "
            "по дискретным параметрам (направление, напряжение)"));
    }
    m_indBox->blockSignals(false);
}

void ChannelGraphWindow::applyIndicator()
{
    const int kind = m_indBox->currentData().toInt();
    m_plot->configure(kind == int(GraphIndicator::Adc) ? GraphIndicator::Adc
                                                       : GraphIndicator::Current,
                      &m_state->settings(), m_channel);
    m_plot->setData(&m_raw, m_windowMs);
}

// Отображаемое имя линейной цепи — с учётом конфигурации приложения
QString ChannelGraphWindow::chName(int ch) const
{
    return m_state->settings().channelName(ch);
}

void ChannelGraphWindow::onUtrChanged(int module)
{
    if (module != m_module)
        return;
    if (m_utrBox->findData(module) < 0)
        rebuildUtrSelector();
    if (m_state->hasUtr(m_module))
        appendSample(m_state->utr(m_module));
}

void ChannelGraphWindow::appendSample(const utr::UtrData &d)
{
    GraphRawSample rs;
    rs.t = qint64(m_state->nowMs());
    rs.ch = d.ch[m_channel];
    rs.alive = m_state->isAlive(d);
    m_raw.append(rs);
    // окно до 60 минут + запас
    while (!m_raw.isEmpty() && rs.t - m_raw.first().t > 3660000)
        m_raw.removeFirst();
    m_dirty = true;
}

void ChannelGraphWindow::onSelectorActivated(int idx)
{
    const QVariant v = m_utrBox->itemData(idx);
    if (!v.isValid())
        return;
    m_module = v.toInt();
    m_raw.clear();
    m_plot->setData(&m_raw, m_windowMs);
    updateScrollRange();
    updateHead();
}

void ChannelGraphWindow::onChannelButton()
{
    for (int i = 0; i < utr::ChCount; ++i)
        if (m_chButtons[i] == sender()) {
            setChannel(i);
            return;
        }
}

void ChannelGraphWindow::onIndicatorChanged(int)
{
    // Запоминаем выбранный показатель — он восстанавливается при возврате
    // с цепи без АЦП (И/ОИ, ЗС/ОЗС), где список показателей отключён
    const QVariant v = m_indBox->currentData();
    if (v.isValid())
        m_keepIndKind = v.toInt();
    applyIndicator();
}

void ChannelGraphWindow::onWindowChanged(int idx)
{
    const qint64 ms = m_windowBox->itemData(idx).toLongLong();
    if (ms <= 0)
        return;
    m_windowMs = ms;
    m_plot->setData(&m_raw, m_windowMs);
    updateScrollRange();
}

// Колесо мыши над графиком — масштаб по времени: синхронизируем окно,
// выпадающий список (нестандартное значение — строкой «≈ N мин»)
// и полосу прокрутки
void ChannelGraphWindow::onPlotWindowZoom(qint64 windowMs)
{
    setWindowMs(windowMs);
}

// Двойной щелчок по графику — сброс вида: окно 5 минут + слежение
void ChannelGraphWindow::onPlotViewReset()
{
    setWindowMs(300000);
    m_plot->setFollow(true);
    if (!m_followCheck->isChecked()) {
        QSignalBlocker b(m_followCheck);
        m_followCheck->setChecked(true);
    }
    updateScrollRange();
}

// Общая установка окна наблюдения (список / зум / сброс)
void ChannelGraphWindow::setWindowMs(qint64 ms)
{
    if (ms < 10000)
        ms = 10000;
    if (ms > 3600000)
        ms = 3600000;
    m_windowMs = ms;
    m_plot->setData(&m_raw, m_windowMs);
    syncWindowCombo();
    updateScrollRange();
}

// Подпись нестандартного окна наблюдения для выпадающего списка
static QString windowMsLabel(qint64 ms)
{
    if (ms < 60000) {
        return QStringLiteral("%1 \u0441").arg(int((ms + 500) / 1000));
    } else if (ms < 3600000) {
        const double m = double(ms) / 60000.0;
        const QString num = (std::fabs(m - std::round(m)) < 0.05)
            ? QString::number(int(std::round(m)))
            : QString::number(m, 'f', 1);
        return QStringLiteral("%1 \u043C\u0438\u043D").arg(num);
    }
    return QStringLiteral("%1 \u0447")
        .arg(QString::number(double(ms) / 3600000.0, 'f', 1));
}

// Синхронизация выпадающего списка окна с текущим значением
void ChannelGraphWindow::syncWindowCombo()
{
    QSignalBlocker b(m_windowBox);
    // убрать строку «≈ …», если она есть (первый элемент — не «1 мин»)
    if (m_windowBox->count() > 4
        && m_windowBox->itemData(0).toLongLong() != 60000)
        m_windowBox->removeItem(0);
    const int exact = m_windowBox->findData(qint64(m_windowMs));
    if (exact >= 0) {
        m_windowBox->setCurrentIndex(exact);
        return;
    }
    // нестандартное окно (зум колесом) — первой строкой «≈ N …»
    m_windowBox->insertItem(
        0, QStringLiteral("\u2248 %1").arg(windowMsLabel(m_windowMs)),
        qint64(m_windowMs));
    m_windowBox->setCurrentIndex(0);
}

void ChannelGraphWindow::onFollowToggled(bool on)
{
    m_plot->setFollow(on);
    if (on)
        updateScrollRange();
}

// Синхронизация галки «Слежение» с графиком (колесо мыши)
void ChannelGraphWindow::onPlotFollowChanged(bool on)
{
    QSignalBlocker b(m_followCheck);
    m_followCheck->setChecked(on);
    updateScrollRange();
}

void ChannelGraphWindow::onScrollMoved(int value)
{
    if (m_raw.size() < 2)
        return;
    const qint64 t0 = m_raw.first().t;
    m_plot->setViewEndMs(t0 + m_windowMs + value);
    // прокрутка пользователем — выключаем слежение без эха
    if (m_followCheck->isChecked()) {
        QSignalBlocker b(m_followCheck);
        m_followCheck->setChecked(false);
    }
}

void ChannelGraphWindow::updateScrollRange()
{
    if (m_raw.size() < 2) {
        m_hbar->setRange(0, 0);
        m_hbar->setEnabled(false);
        return;
    }
    const qint64 t0 = m_raw.first().t;
    const qint64 tN = m_raw.last().t;
    const qint64 span = tN - t0;
    if (span <= m_windowMs) {
        m_hbar->setRange(0, 0);
        m_hbar->setEnabled(false);
        return;
    }
    m_hbar->blockSignals(true);
    m_hbar->setRange(0, int(span - m_windowMs));
    m_hbar->setPageStep(int(m_windowMs / 2));
    m_hbar->setSingleStep(qMax(1, int(m_windowMs / 10)));
    m_hbar->setEnabled(true);
    const qint64 end = m_plot->viewEndMs();
    m_hbar->setValue(int(end - (t0 + m_windowMs)));
    m_hbar->blockSignals(false);
}

void ChannelGraphWindow::onTick()
{
    if (m_dirty) {
        m_dirty = false;
        m_plot->update();
        updateScrollRange();
    }
    updateHead();
}

void ChannelGraphWindow::clearData()
{
    m_raw.clear();
    m_plot->setData(&m_raw, m_windowMs);
    updateScrollRange();
}

void ChannelGraphWindow::onDiagnosticsClicked()
{
    emit diagnosticsRequested(m_module);
}

void ChannelGraphWindow::updateHead()
{
    if (m_state->hasUtr(m_module)) {
        const utr::UtrData d = m_state->utr(m_module);
        const QString ip = m_state->settings().utrIps.value(
            m_module, QStringLiteral("10.250.0.%1").arg(m_module));
        m_head->setText(QStringLiteral(
            "<b>%1</b> — %2<br>наработка %3 · пакетов %4 · потеряно строк %5")
            .arg(utrTitle(m_module))
            .arg(ip)
            .arg(utr::uptimeString(d.maxDevTime()))
            .arg(d.packets)
            .arg(d.seqLost));
    } else {
        m_head->setText(QStringLiteral("<b>%1</b> — телеметрия не поступала")
                            .arg(utrTitle(m_module)));
    }
    setWindowTitle(QStringLiteral("График — %1 — %2")
                      .arg(utrTitle(m_module), chName(m_channel)));
}

void ChannelGraphWindow::retheme()
{
    applyIndicator();   // цвета серий пересчитываются из текущей темы
}
