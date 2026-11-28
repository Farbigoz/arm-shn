#include "AdcGraphs.h"
#include "Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QGridLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

// ---------------------------------------------------------------------------
// ChannelPlot — крупный график одного канала
// ---------------------------------------------------------------------------
ChannelPlot::ChannelPlot(const QString &title, QWidget *parent)
    : QWidget(parent), m_title(title)
{
    setMinimumHeight(220);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void ChannelPlot::setData(const QVector<Sample> *data,
                          const SchemeSettings *s, qint64 windowMs)
{
    m_data = data;
    m_settings = s;
    m_windowMs = windowMs > 0 ? windowMs : 300000;
    update();
}

void ChannelPlot::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    // Поля: слева — подписи АЦП, снизу — подписи времени, сверху — заголовок
    const QRectF rc = rect().adjusted(0, 0, -1, -1);
    const QRectF plot = rc.adjusted(64, 40, -14, -30);

    p.fillRect(rc, Theme::Bg);
    p.setPen(QPen(Theme::Frame, 1));
    p.setBrush(Theme::PlotBg);
    p.drawRect(plot);

    // Заголовок канала
    QFont tf = Theme::fontNorm();
    tf.setBold(true);
    p.setFont(tf);
    p.setPen(Theme::Text);
    p.drawText(QPointF(plot.left() + 6, plot.top() - 12), m_title);

    const qint64 tNow = [&]() {
        if (m_data && !m_data->isEmpty())
            return m_data->last().t;
        return qint64(0);
    }();

    // Пустые данные — сообщение и выход
    const bool empty = !m_data || m_data->isEmpty()
        || std::none_of(m_data->begin(), m_data->end(),
                        [](const Sample &s) { return s.has; });
    if (empty) {
        QFont mf = Theme::fontNorm();
        p.setFont(mf);
        p.setPen(Theme::Muted);
        p.drawText(plot, Qt::AlignCenter,
                   QStringLiteral("нет измерений АЦП"));
        return;
    }

    // --- Автомасштаб по вертикали ------------------------------------------
    // Пик видимых сэмплов (с запасом), но не меньше порога большого тока:
    // интересный диапазон растягивается на всю высоту графика.
    const qint64 tFrom = tNow - m_windowMs;
    double peak = 0;
    int lastA = 0, lastB = 0;
    qint64 lastT = 0;
    double minV = 0, maxV = 0;
    bool have = false;
    for (const Sample &s : *m_data) {
        if (s.t < tFrom)
            continue;
        if (!s.has)
            continue;
        peak = qMax(peak, double(qAbs(s.a)));
        peak = qMax(peak, double(qAbs(s.b)));
        if (!have || s.a < minV) minV = s.a;
        if (!have || s.a > maxV) maxV = s.a;
        have = true;
        lastA = s.a;
        lastB = s.b;
        lastT = s.t;
    }
    if (m_settings)
        peak = qMax(peak, double(m_settings->adcHi));
    peak *= 1.2;
    double yMax = 400.0;
    const double nice[] = { 400, 500, 600, 800, 1000, 1200, 1500, 2048 };
    for (double v : nice) {
        if (peak <= v) { yMax = v; break; }
    }

    auto yOf = [&plot, yMax](double v) {
        return plot.center().y() - (v / yMax) * (plot.height() / 2 - 6);
    };
    auto xOf = [&plot, tNow, this](qint64 t) {
        const double rel = double(tNow - t) / double(m_windowMs);
        return plot.right() - rel * plot.width();
    };

    // --- Сетка, оси, подписи -------------------------------------------------
    p.setFont(Theme::fontSmall());
    QList<QPair<int, QString>> marks;
    marks << qMakePair(0, QStringLiteral("0"));
    if (m_settings) {
        marks << qMakePair(m_settings->adcLo,
                           QString::number(m_settings->adcLo))
              << qMakePair(m_settings->adcHi,
                           QString::number(m_settings->adcHi))
              << qMakePair(-m_settings->adcLo,
                           QString::number(-m_settings->adcLo))
              << qMakePair(-m_settings->adcHi,
                           QString::number(-m_settings->adcHi));
    }
    marks << qMakePair(int(yMax), QStringLiteral("+%1").arg(int(yMax)))
          << qMakePair(int(-yMax), QStringLiteral("−%1").arg(int(yMax)));
    for (const auto &m : marks) {
        const double y = yOf(m.first);
        if (y <= plot.top() || y >= plot.bottom())
            continue;
        p.setPen(QPen(Theme::Grid, 1, m.first == 0 ? Qt::SolidLine
                                                  : Qt::DotLine));
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        p.setPen(Theme::TextDim);
        p.drawText(QRectF(rc.left() + 2, y - 9, 56, 18),
                   Qt::AlignVCenter | Qt::AlignRight, m.second);
    }

    // Вертикальная сетка времени с подписями снизу
    {
        // Шаг выбирается «красивый», примерно 8 делений на окно
        const qint64 steps[] = { 10000, 15000, 30000, 60000, 120000,
                                300000, 600000, 900000, 1800000 };
        qint64 step = steps[0];
        for (qint64 s : steps)
            if (m_windowMs / s <= 8) { step = s; break; }
        p.setFont(Theme::fontSmall());
        for (qint64 t = tNow - tNow % step; t > tFrom; t -= step) {
            const double x = xOf(t);
            if (x < plot.left())
                continue;
            p.setPen(QPen(Theme::Grid, 1, Qt::DotLine));
            p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
            p.setPen(Theme::TextDim);
            p.drawText(QRectF(x - 44, plot.bottom() + 4, 88, 18),
                       Qt::AlignHCenter | Qt::AlignTop,
                       QDateTime::fromMSecsSinceEpoch(t)
                           .toString(QStringLiteral("HH:mm:ss")));
        }
    }

    // Пороги ступеней тока — пунктир коричневого цвета
    if (m_settings) {
        QPen th(Theme::Brown, 1.4, Qt::DashLine);
        p.setPen(th);
        const int ths[] = { m_settings->adcLo, m_settings->adcHi,
                            -m_settings->adcLo, -m_settings->adcHi };
        for (int v : ths) {
            const double y = yOf(v);
            if (y > plot.top() && y < plot.bottom())
                p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        }
    }

    // --- Линии АЦП процессоров A и B ---------------------------------------
    for (int which = 0; which < 2; ++which) {
        QPainterPath path;
        bool started = false;
        for (const Sample &s : *m_data) {
            if (s.t < tFrom)
                continue;
            const double x = xOf(s.t);
            const double y = yOf(which == 0 ? s.a : s.b);
            if (!started) {
                path.moveTo(x, y);
                started = true;
            } else {
                path.lineTo(x, y);
            }
        }
        QPen pen(which == 0 ? Theme::Info : QColor(0xef, 0x53, 0x50, 170),
                 which == 0 ? 2.6 : 1.6);
        p.setPen(pen);
        p.drawPath(path);
    }

    // --- Текущее значение, мин/макс -----------------------------------------
    if (m_settings && lastT > 0) {
        const double maA = lastA * m_settings->adcToMa;
        QFont vf = Theme::fontBig();
        vf.setBold(true);
        p.setFont(vf);
        p.setPen(Theme::Info);
        p.drawText(QPointF(plot.right() - 210, plot.top() - 12),
                   QStringLiteral("тек.: %1 ед — %2 мА")
                       .arg(lastA)
                       .arg(maA, 0, 'f', 1));
        QFont sf = Theme::fontSmall();
        p.setFont(sf);
        p.setPen(Theme::TextDim);
        p.drawText(QPointF(plot.left() + 240, plot.top() - 12),
                   QStringLiteral("мин %1 · макс %2 · B: %3 ед")
                       .arg(qRound(minV)).arg(qRound(maxV)).arg(lastB));
        // Легенда линий
        p.setPen(Theme::Info);
        p.drawText(QPointF(plot.right() - 420, plot.top() - 12),
                   QStringLiteral("— A"));
        p.setPen(QColor(0xef, 0x53, 0x50, 170));
        p.drawText(QPointF(plot.right() - 384, plot.top() - 12),
                   QStringLiteral("— B"));
    }
}

// ---------------------------------------------------------------------------
// AdcGraphs
// ---------------------------------------------------------------------------
AdcGraphs::AdcGraphs(AppState *state, QWidget *parent)
    : QDialog(parent), m_state(state)
{
    setWindowTitle(QStringLiteral("Графики АЦП — ток каналов УТР"));
    setModal(false);
    resize(1380, 880);

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(10, 10, 10, 10);
    lay->setSpacing(8);

    auto *top = new QHBoxLayout();
    top->setSpacing(10);
    m_selector = new QComboBox(this);
    m_selector->setMinimumWidth(320);
    m_selector->setToolTip(QStringLiteral("Выбор УТР (или двойной щелчок "
                                         "по УТР на мнемосхеме)"));
    connect(m_selector, QOverload<int>::of(&QComboBox::activated),
            this, &AdcGraphs::onSelectorActivated);
    top->addWidget(m_selector);

    m_windowBox = new QComboBox(this);
    m_windowBox->setToolTip(QStringLiteral("Окно наблюдения графика"));
    m_windowBox->addItem(QStringLiteral("1 мин"), qint64(60000));
    m_windowBox->addItem(QStringLiteral("5 мин"), qint64(300000));
    m_windowBox->addItem(QStringLiteral("15 мин"), qint64(900000));
    m_windowBox->addItem(QStringLiteral("60 мин"), qint64(3600000));
    m_windowBox->setCurrentIndex(1);
    connect(m_windowBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &AdcGraphs::onWindowChanged);
    top->addWidget(m_windowBox);

    m_pauseCheck = new QCheckBox(QStringLiteral("Пауза"), this);
    top->addWidget(m_pauseCheck);

    auto *clearBtn = new QPushButton(QStringLiteral("Очистить"), this);
    connect(clearBtn, &QPushButton::clicked, this, &AdcGraphs::clearCurrent);
    top->addWidget(clearBtn);
    top->addStretch(1);
    lay->addLayout(top);

    m_head = new QLabel(this);
    m_head->setTextFormat(Qt::RichText);
    QFont hf = Theme::fontNorm();
    hf.setBold(true);
    m_head->setFont(hf);
    lay->addWidget(m_head);

    // Крупные графики строятся только для каналов с АЦП (первые два —
    // по умолчанию К/ОК и Н/ОН; имена берутся из конфигурации)
    const SchemeSettings &st = m_state->settings();
    const QStringList titles = { st.channelName(0),
                                 st.channelName(1),
                                 st.channelName(2),
                                 st.channelName(3) };
    for (int i = 0; i < utr::ChCount; ++i) {
        if (i > 1)
            continue;   // без АЦП в прошивке — не рисуем
        m_plots[i] = new ChannelPlot(
            titles[i] + QStringLiteral(" — ток (АЦП A/B)"), this);
        lay->addWidget(m_plots[i], 1);
    }

    m_note = new QLabel(QStringLiteral(
        "Каналы %1 и %2 не снабжены АЦП в прошивке УТР — графики "
        "строятся только для %3 и %4.")
        .arg(titles[2], titles[3], titles[0], titles[1]), this);
    m_note->setFont(Theme::fontSmall());
    lay->addWidget(m_note);

    m_hint = new QLabel(this);
    m_hint->setFont(Theme::fontSmall());
    lay->addWidget(m_hint);
    retheme();

    connect(m_state, &AppState::utrChanged, this, &AdcGraphs::onUtrChanged);
    // v1.0.5 (П4): вход/выход воспроизведения — история строится по
    // файлу, прежние живые точки сбрасываются (см. ChannelGraphWindow)
    connect(m_state, &AppState::displayReset, this, [this]() {
        m_buffers.clear();
        if (m_selected >= 0 && m_state->hasUtr(m_selected))
            onUtrChanged(m_selected);
    });
    connect(m_state, &AppState::schemeChanged, this, [this]() {
        rebuildSelector();
        refreshChannelTitles();
    });

    m_timer = new QTimer(this);
    m_timer->setInterval(200);
    connect(m_timer, &QTimer::timeout, this, &AdcGraphs::onTick);
    m_timer->start();

    rebuildSelector();
}

void AdcGraphs::retheme()
{
    if (m_hint)
        m_hint->setText(QStringLiteral(
            "Синяя линия — АЦП процессора A, красная тонкая — B. "
            "Пунктир — пороги ступеней тока (%1/%2 ед.). Обновление 200 мс.")
                .arg(m_state->settings().adcLo)
                .arg(m_state->settings().adcHi));
}

// Имена линейных цепей — из конфигурации приложения (могут меняться
// после загрузки конфигурационного файла)
void AdcGraphs::refreshChannelTitles()
{
    const SchemeSettings &st = m_state->settings();
    for (int i = 0; i < 2 && i < utr::ChCount; ++i) {
        if (m_plots[i])
            m_plots[i]->setTitle(
                st.channelName(i) + QStringLiteral(" — ток (АЦП A/B)"));
    }
    if (m_note)
        m_note->setText(QStringLiteral(
            "Каналы %1 и %2 не снабжены АЦП в прошивке УТР — графики "
            "строятся только для %3 и %4.")
            .arg(st.channelName(2), st.channelName(3),
                 st.channelName(0), st.channelName(1)));
}

void AdcGraphs::rebuildSelector()
{
    const int keep = m_selected;
    m_selector->blockSignals(true);
    m_selector->clear();
    for (const SchemeObject &o : m_state->scheme().objects)
        for (const UtrDesc &u : o.utrs)
            m_selector->addItem(QStringLiteral("%1 — %2 (адр %3)")
                                    .arg(o.name, u.label).arg(u.module),
                                u.module);
    for (int m : m_state->modules()) {
        bool inScheme = false;
        for (const SchemeObject &o : m_state->scheme().objects)
            for (const UtrDesc &u : o.utrs)
                if (u.module == m) inScheme = true;
        if (!inScheme)
            m_selector->addItem(
                QStringLiteral("УТР (адр %1) — вне схемы").arg(m), m);
    }
    m_selector->blockSignals(false);
    m_selected = keep;
    const int idx = m_selector->findData(keep);
    if (idx >= 0)
        m_selector->setCurrentIndex(idx);
    repopulate(true);
}

void AdcGraphs::repopulate(bool keepSelection)
{
    Q_UNUSED(keepSelection);
    for (int i = 0; i < utr::ChCount; ++i) {
        if (!m_plots[i])
            continue;
        if (m_selected >= 0 && m_buffers.contains(m_selected))
            m_plots[i]->setData(&m_buffers[m_selected].ch[i],
                                &m_state->settings(), m_windowMs);
        else
            m_plots[i]->setData(nullptr, &m_state->settings(), m_windowMs);
    }
    if (m_selected >= 0 && m_state->hasUtr(m_selected)) {
        const utr::UtrData d = m_state->utr(m_selected);
        const QString ip = m_state->settings().utrIps.value(
            m_selected,
            QStringLiteral("10.250.0.%1").arg(m_selected));
        m_head->setText(QStringLiteral(
            "<b>УТР, адрес %1</b> (%2) — наработка %3, пакетов %4, "
            "потеряно строк %5")
            .arg(d.module).arg(ip)
            .arg(utr::uptimeString(d.maxDevTime()))
            .arg(d.packets).arg(d.seqLost));
    } else if (m_selected >= 0) {
        m_head->setText(QStringLiteral(
            "<b>УТР, адрес %1</b> — телеметрия не поступала")
            .arg(m_selected));
    } else {
        m_head->setText(QStringLiteral(
            "<i>УТР не выбран — выберите в списке или двойным щелчком "
            "по УТР на мнемосхеме</i>"));
    }
}

void AdcGraphs::selectModule(int module)
{
    m_selected = module;
    const int idx = m_selector->findData(module);
    if (idx >= 0)
        m_selector->setCurrentIndex(idx);
    repopulate(true);
    show();
    raise();
    activateWindow();
}

void AdcGraphs::onSelectorActivated(int idx)
{
    const QVariant v = m_selector->itemData(idx);
    if (v.isValid()) {
        m_selected = v.toInt();
        repopulate(true);
    }
}

void AdcGraphs::onWindowChanged(int idx)
{
    m_windowMs = m_windowBox->itemData(idx).toLongLong();
    repopulate(true);
}

void AdcGraphs::onUtrChanged(int module)
{
    if (m_selected < 0)
        m_selected = module;
    if (module != m_selected || m_pauseCheck->isChecked())
        return;
    if (m_selector->findData(module) < 0)
        rebuildSelector();

    const utr::UtrData d = m_state->utr(module);
    const qint64 t = qint64(m_state->nowMs());
    auto &bufs = m_buffers[module];
    for (int i = 0; i < utr::ChCount; ++i) {
        ChannelPlot::Sample s;
        s.t = t;
        s.has = d.ch[i].hasAdc;
        s.a = d.ch[i].adcA;
        s.b = d.ch[i].adcB;
        s.alive = m_state->isAlive(d);
        bufs.ch[i].append(s);
        // окно до 60 минут + запас
        while (!bufs.ch[i].isEmpty() && t - bufs.ch[i].first().t > 3660000)
            bufs.ch[i].removeFirst();
    }
}

void AdcGraphs::onTick()
{
    repopulate(true);
}

void AdcGraphs::clearCurrent()
{
    if (m_selected >= 0 && m_buffers.contains(m_selected)) {
        for (int i = 0; i < utr::ChCount; ++i)
            m_buffers[m_selected].ch[i].clear();
        repopulate(true);
    }
}
