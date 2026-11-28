#include "DetailsPanel.h"

#include "Theme.h"

#include <QComboBox>
#include <QDateTime>
#include <QFontDatabase>
#include <QFrame>
#include <QHeaderView>
#include <QLabel>
#include <QScrollArea>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

DetailsPanel::DetailsPanel(AppState *state, QWidget *parent)
    : QDockWidget(QStringLiteral("Диагностика УТР"), parent)
    , m_state(state)
{
    setWidget(buildUi());
    connect(m_state, &AppState::utrChanged, this, &DetailsPanel::onUtrChanged);
    connect(m_state, &AppState::statsChanged, this, &DetailsPanel::onStatsChanged);
    connect(m_state, &AppState::schemeChanged, this, [this]() {
        rebuildSelector();
        refresh();
    });
    auto *t = new QTimer(this);
    t->setInterval(1000);
    connect(t, &QTimer::timeout, this, &DetailsPanel::refresh);
    t->start();
    // Коалесценция перерисовок по данным: живые УТР шлют каждую строку
    // телеметрии отдельным дейтаграммом — redraw на каждом сигнале
    // перегружал GUI. Обновления сводки — не чаще 4 раз в секунду.
    m_deferredRefresh = new QTimer(this);
    m_deferredRefresh->setSingleShot(true);
    m_deferredRefresh->setInterval(250);
    connect(m_deferredRefresh, &QTimer::timeout, this, &DetailsPanel::refresh);
    rebuildSelector();
}

QWidget *DetailsPanel::buildUi()
{
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    auto *host = new QWidget(scroll);
    auto *lay = new QVBoxLayout(host);
    lay->setContentsMargins(8, 8, 8, 8);
    lay->setSpacing(6);

    m_selector = new QComboBox(host);
    m_selector->setToolTip(QStringLiteral("Выбор УТР (или щёлкните по УТР на схеме)"));
    connect(m_selector, QOverload<int>::of(&QComboBox::activated),
            this, &DetailsPanel::onComboActivated);
    lay->addWidget(m_selector);

    m_summary = new QLabel(host);
    m_summary->setWordWrap(true);
    m_summary->setTextFormat(Qt::RichText);
    lay->addWidget(m_summary);

    for (int i = 0; i < utr::ChCount; ++i) {
        m_channels[i] = new QLabel(host);
        m_channels[i]->setWordWrap(true);
        m_channels[i]->setTextFormat(Qt::RichText);
        m_channels[i]->setFrameShape(QFrame::StyledPanel);
        // Пояснение по битам выходов — по изучению прошивки (utr_io):
        // UP/UG/LP/LG — «намерение» io_setup, причём перекрёстно.
        m_channels[i]->setToolTip(QStringLiteral(
            "Состав строки — как в самом УТР (повторяет ячейки строки "
            "канала мнемосхемы):\n"
            "направление (LD) и напряжение (датчики PVS/NVS) — у всех "
            "цепей; ток АЦП и шунт —\n"
            "только у К/ОК и Н/ОН; балласт — только у К/ОК.\n"
            "Выходы UP/UG/LP/LG — биты «намерения» io_setup прошивки "
            "(utr_io::process):\n"
            "UP=HL «+», UG=LL «−», LP=HL_O «−» (перекрёстно), "
            "LG=LL_O «+» (перекрёстно); LD=LINE_DIR — направление.\n"
            "При формировании «+» горят UP и LG, при «−» — UG и LP.\n"
            "HAL — измерено локальным процессором, ETH — данным "
            "второго процессора (строка ROLE=A)."));
        lay->addWidget(m_channels[i]);
    }

    lay->addStretch(1);
    scroll->setWidget(host);
    return scroll;
}

void DetailsPanel::selectModule(int module)
{
    m_selected = module;
    const int idx = m_selector->findData(module);
    if (idx >= 0)
        m_selector->setCurrentIndex(idx);
    else
        m_selector->setCurrentIndex(-1);
    refresh();
}

// Наполнение выпадающего списка всеми УТР схемы (доступно и до прихода
// телеметрии) плюс уже замеченными в сети.
void DetailsPanel::rebuildSelector()
{
    const int keep = m_selected;
    m_selector->blockSignals(true);
    m_selector->clear();
    for (const SchemeObject &o : m_state->scheme().objects) {
        for (const UtrDesc &u : o.utrs) {
            m_selector->addItem(
                QStringLiteral("%1 — %2 (адр %3)")
                    .arg(o.name, u.label).arg(u.module),
                u.module);
        }
    }
    // УТР, замеченные в сети, но отсутствующие в схеме
    const QList<int> known = m_state->modules();
    for (int m : known) {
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
}

void DetailsPanel::onComboActivated(int idx)
{
    const QVariant v = m_selector->itemData(idx);
    if (v.isValid())
        m_selected = v.toInt();
    refresh();
}

void DetailsPanel::onUtrChanged(int module)
{
    // Пополняем комбобокс устройствами, которых нет в схеме
    if (m_selector->findData(module) < 0)
        rebuildSelector();
    if (module == m_selected)
        scheduleRefresh();
}

// Отложенная перерисовка (не чаще 4 раз в секунду)
void DetailsPanel::scheduleRefresh()
{
    if (!m_deferredRefresh->isActive())
        m_deferredRefresh->start();
}

void DetailsPanel::onStatsChanged()
{
    // Счётчики приёма обновляются фоновым таймером refresh() (1 с) —
    // отдельно перерисовывать панель на каждое изменение статистики
    // не нужно: при живых УТР это происходило 5 раз в секунду впустую.
}

QString DetailsPanel::boolLed(bool v, const QString &onText,
                              const QString &offText) const
{
    return v ? QStringLiteral("<span style='color:%1'>%2</span>")
                  .arg(Theme::Ok.name(), onText)
            : QStringLiteral("<span style='color:%1'>%2</span>")
                  .arg(Theme::Muted.name(), offText);
}

void DetailsPanel::refresh()
{
    // Сводка
    const bool inScheme = [this]() {
        for (const SchemeObject &o : m_state->scheme().objects)
            for (const UtrDesc &u : o.utrs)
                if (u.module == m_selected) return true;
        return false;
    }();
    if (m_selected < 0) {
        m_summary->setText(
            QStringLiteral("<i>Устройство не выбрано. Щёлкните по УТР "
                           "на мнемосхеме или выберите в списке.</i>"));
        for (int i = 0; i < utr::ChCount; ++i)
            m_channels[i]->clear();
    } else if (!m_state->hasUtr(m_selected)) {
        const QString ip = m_state->settings().utrIps.value(
            m_selected,
            QStringLiteral("10.250.0.%1").arg(m_selected));
        m_summary->setText(QStringLiteral(
            "<b>УТР, адрес %1</b> (%2) — %3<br>"
            "Телеметрия от устройства ещё не поступала. Проверьте "
            "питание, линию ВОЛС и медиаконвертер.")
            .arg(m_selected)
            .arg(ip)
            .arg(inScheme
                 ? QStringLiteral("есть в схеме")
                 : QStringLiteral("<b>нет в схеме</b>")));
        for (int i = 0; i < utr::ChCount; ++i)
            m_channels[i]->clear();
    } else {
        const utr::UtrData d = m_state->utr(m_selected);
        const bool alive = m_state->isAlive(d);
        const QString ip = m_state->settings().utrIps.value(
            m_selected,
            QStringLiteral("10.250.0.%1").arg(m_selected));
        const QString aliveTxt = alive
            ? QStringLiteral("<span style='color:%1'><b>связь есть</b></span>")
                  .arg(Theme::Ok.name())
            : QStringLiteral("<span style='color:%1'><b>нет данных "
                             "(TTL %2 мс)</b></span>")
                  .arg(Theme::Magenta.name())
                  .arg(m_state->settings().ttlMs);
        // Диагностика логики v1.0.3 (udiag): счётчики сбросов синхронизации
        // (utr_t::diag_t): LOCAL — свой сторож цикла, REMOTE — запрос
        // соседа, DONE — выполнено; WD_STATE — что застал сторож; LOCK —
        // входы в lock. Ненулевые LOCAL/REMOTE при нулевом DONE или долгий
        // lock — признаки проблем межпроцессорного обмена.
        const QString rstTxt = d.hasResets
            ? QStringLiteral("%1/%2/%3")
                  .arg(d.rstLocal).arg(d.rstRemote).arg(d.rstDone)
            : QStringLiteral("—");
        const QString wdTxt = d.hasResets
            ? utr::fsmName(d.wdState) : QStringLiteral("—");
        const QString lockTxt = d.hasResets
            ? QString::number(d.lockCnt) : QStringLiteral("—");
        // Возраст последних данных — мгновенная диагностика «идёт ли
        // телеметрия от устройства»: при снятии питания/обрыве ВОЛС
        // счётчик замирает и растёт на глазах, до перехода УТР в magenta
        // по TTL остаётся видно, сколько секунд устройство молчит.
        // Часы — те же, что у отображения: живые (монотонные) или
        // позиция архива при воспроизведении
        const qint64 ageMs = qint64(m_state->nowMs())
                          - qint64(d.lastUpdateMs);
        const QString ageTxt = (d.lastUpdateMs != 0 && ageMs >= 0)
            ? QStringLiteral("%1 с назад")
                  .arg(double(ageMs) / 1000.0, 0, 'f', 1)
            : QStringLiteral("—");
        // Имя устройства из схемы udiag («UTR 0/A»): адрес УТР на
        // единицу больше номера источника (прошивка нумерует с нуля)
        const QString nameTxt = d.deviceName.isEmpty()
            ? QString()
            : QStringLiteral(" \"%1\"").arg(d.deviceName);
        const QString rateTxt = d.ppsWindow > 0
            ? QStringLiteral("%1 пак/с").arg(d.ppsWindow) : QStringLiteral("—");
        m_summary->setText(QStringLiteral(
            "<b>УТР, адрес %1</b>%2 (%3) — %4<br>"
            "наработка устройства: %5, данные: %6<br>"
            "пакетов: %7 (%8), сообщений потеряно: %9<br>"
            "2 CPU: %10, FSM: %11 (строка %12)<br>"
            "сбросы синхр.: L %13 / R %14 / вып. %15<br>"
            "сторож (WD): %16, входов в lock: %17")
            .arg(d.module)
            .arg(nameTxt)
            .arg(ip)
            .arg(aliveTxt)
            .arg(utr::uptimeString(d.maxDevTime()))
            .arg(ageTxt)
            .arg(d.packets)
            .arg(rateTxt)
            .arg(d.seqLost)
            .arg(alive ? (d.mismatch2cpu()
                          ? QStringLiteral("<span style='color:%1'>РАСХОЖДЕНИЕ</span>")
                                .arg(Theme::Err.name())
                          : (d.has2cpuData()
                             ? QStringLiteral("согласованы")
                             : QStringLiteral("н/д (прошивка "
                                              "не шлёт поля ETH)")))
                     : QStringLiteral("—"))
            .arg(d.hasLogic ? utr::fsmName(d.fsm) : QStringLiteral("—"))
            .arg(d.fsmLine)
            .arg(rstTxt.split('/').value(0))
            .arg(rstTxt.split('/').value(1))
            .arg(rstTxt.split('/').value(2))
            .arg(wdTxt)
            .arg(lockTxt));
        m_summary->setToolTip(QStringLiteral(
            "Сбросы синхронизации (v1.0.3, udiag, utr_t::diag_t):\n"
            "L (LOCAL) — по сторожу собственного цикла, R (REMOTE) —\n"
            "по запросу соседнего процессора, вып. (DONE) — выполнено\n"
            "сбросов. WD — состояние автомата, которое застал сторож\n"
            "в последний раз; lock — счётчик входов в состояние lock."));

        for (int i = 0; i < utr::ChCount; ++i) {
            const utr::ChannelData &c = d.ch[i];
            const SchemeSettings &st = m_state->settings();
            // Состав строки — как в самом УТР (повторяет ячейки строки
            // канала мнемосхемы): у К/ОК — все параметры; у Н/ОН нет
            // балласта; у И/ОИ и ЗС/ОЗС — только напряжение и
            // направление. Направление указывается перед напряжением.
            const bool metered = (i == utr::ChKOk || i == utr::ChNOn);
            const bool ballast = (i == utr::ChKOk);
            const utr::Direction dir = c.direction();
            const QString dirTxt =
                dir == utr::DirRecv ? QStringLiteral("считывает")
                : dir == utr::DirTran ? QStringLiteral("формирует")
                                      : QStringLiteral("покой");
            QString s = QStringLiteral(
                "<b>%1%2</b> — %3<br>"
                "&nbsp;HAL: %4, ETH: %5 (состояние %6, режим %7)<br>"
                "&nbsp;направление: LD %8 (%9)<br>"
                "&nbsp;напряжение — датчики PVS A/B: %10/%11, NVS A/B: %12/%13")
                .arg(st.channelName(i))
                .arg(st.channelActive(i)
                     ? QString()
                     : QStringLiteral(" (линия не активна)"))
                .arg(c.mismatch2cpu()
                     ? QStringLiteral("<span style='color:%1'>расхождение "
                                      "процессоров</span>").arg(Theme::Err.name())
                     : (c.hasEth
                        ? QStringLiteral("норма")
                        : QStringLiteral("н/д (прошивка не шлёт поля ETH)")))
                .arg(utr::statusName(c.halStatus), utr::statusName(c.ethStatus))
                .arg(utr::stateName(c.state), utr::setupName(c.setup))
                .arg(c.ld ? 1 : 0)
                .arg(dirTxt)
                .arg(boolLed(c.pvsA, "+", "·"), boolLed(c.pvsB, "+", "·"))
                .arg(boolLed(c.nvsA, "−", "·"), boolLed(c.nvsB, "−", "·"));
            if (metered)
                s += QStringLiteral("<br>&nbsp;ток АЦП: A %1, B %2 мА")
                        .arg(c.hasAdc
                             ? QString::number(c.adcA * m_state->settings().adcToMa, 'f', 1)
                             : QStringLiteral("—"))
                        .arg(c.hasAdc
                             ? QString::number(c.adcB * m_state->settings().adcToMa, 'f', 1)
                             : QStringLiteral("—"));
            s += QStringLiteral("<br>&nbsp;выходы UP %1 UG %2 LP %3 LG %4")
                     .arg(c.up ? 1 : 0).arg(c.ug ? 1 : 0).arg(c.lp ? 1 : 0)
                     .arg(c.lg ? 1 : 0);
            if (metered)
                s += QStringLiteral(" | шунт %1").arg(c.shnt ? 1 : 0);
            if (ballast)
                s += QStringLiteral(", балласт %1").arg(c.blst ? 1 : 0);
            m_channels[i]->setText(s);
        }
    }

}
