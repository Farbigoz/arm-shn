// Раунд 46 — инверсия маппинга диагностики портов ВОЛС:
// hsr.laneid 0 = порт ВОЛС 2, laneid 1 = порт ВОЛС 1 (прежний маппинг
// был обратным — порты на мнемосхеме красили не те). Проверяется
// ПОЛНЫЙ ПУТЬ: бит 0x1000 в multifield СЫРОГО Ethernet-кадра →
// RawEth.hsrLane → TelemetryLine.hsrLane → applyLiveBatch →
// laneAliveMs[порт] → isLaneAlive/карточка УТР (m_portAlive[port]) →
// линия ВОЛС updateFiberHealth. laneAliveMs в архив НЕ сериализуется,
// точка инверсии одна — applyLiveBatch (индекс = 1 - laneid).
#include <QApplication>
#include <QGraphicsPathItem>
#include <QObject>
#include <QPen>
#include <cstdio>

#include "AppState.h"
#include "RawEth.h"
#include "SchemeConfig.h"
#include "SchemeView.h"
#include "TelemetryTypes.h"
#include "Theme.h"
#include "UdpTelemetry.h"
#include "UtrItem.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-58s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

static void putBE16(QByteArray &b, quint16 v)
{
    b.append(char(quint8(v >> 8)));
    b.append(char(quint8(v & 0xFF)));
}

// Туннельный кадр УТР с UDP-дейтаграммой udiag-подобного вида:
// минимальная «дейтаграмма» из одной LOGIC-записи неважна — важен
// только laneid в multifield туннеля; на тело сойдёт любая правильная
// по структуре схема, но парсер её отвергнет. Поэтому идём ДВА шага:
// (а) кадр → RawEth::parse (laneid извлечён верно);
// (б) laneid → applyLiveBatch (инверсия в индекс порта).
static QByteArray tunnelFrame(int laneBit, const QByteArray &msg)
{
    QByteArray udp;
    putBE16(udp, quint16(40000));
    putBE16(udp, quint16(12345));
    putBE16(udp, quint16(8 + msg.size()));
    putBE16(udp, quint16(0));
    udp.append(msg);
    QByteArray ip;
    ip.append(char(0x45)); ip.append(char(0));
    putBE16(ip, quint16(20 + udp.size()));
    ip.append(QByteArray(4, 0));
    ip.append(char(255)); ip.append(char(17));
    ip.append(QByteArray(2, 0));
    const quint32 srcIp = quint32(10U << 24 | 250U << 16 | 7U);
    ip.append(char(srcIp >> 24)); ip.append(char((srcIp >> 16) & 0xFF));
    ip.append(char((srcIp >> 8) & 0xFF)); ip.append(char(srcIp & 0xFF));
    ip.append(QByteArray(4, char(0xFF)));
    ip.append(udp);
    QByteArray fr;
    fr.append(QByteArray(6, quint8(0xFF)));
    fr.append(char(0)).append(char(0x80)).append(char(0xE1))
      .append(char(quint8(4))).append(char(quint8(4))).append(char(quint8(4)));
    fr.append(char(0x89)); fr.append(char(0x2F));
    // multifield туннеля: бит 0x1000 — hsr.laneid
    putBE16(fr, quint16(quint16(laneBit ? 0x1000 : 0)
                        | quint16(ip.size())));
    putBE16(fr, quint16(1));
    putBE16(fr, quint16(0x0800));
    fr.append(ip);
    return fr;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(false);
    SchemeConfig cfg = SchemeConfig::defaultScheme();

    // ===== А. laneid из сырого кадра (RawEth::parse) =====
    {
        const QByteArray fr = tunnelFrame(1, QByteArray(1, char(0)));
        const raweth::Ipv4View v =
            raweth::parse(reinterpret_cast<const quint8 *>(fr.constData()),
                          fr.size());
        check("А: кадр с битом 0x1000: hsrLane == 1", v.hsrLane == 1);
        const QByteArray fr0 = tunnelFrame(0, QByteArray(1, char(0)));
        const raweth::Ipv4View v0 =
            raweth::parse(reinterpret_cast<const quint8 *>(fr0.constData()),
                          fr0.size());
        check("А: кадр без бита 0x1000: hsrLane == 0", v0.hsrLane == 0);
    }

    // ===== Б. Инверсия laneid → индекс порта (applyLiveBatch) =====
    {
        AppState state;
        TelemetryBatch b;
        TelemetryBatch::UdiagLine line;
        line.module = 4;
        line.chIdx = -1;
        line.msgSeq = 1;
        line.hsrLane = 1;              // laneid 1 → порт ВОЛС 1 (индекс 0)
        b.lines.append(line);
        state.applyLiveBatch(b);
        const utr::UtrData d = state.utr(4);
        check("Б: laneid 1 обновил ИНДЕКС 0 (порт ВОЛС 1)",
              d.laneAliveMs[0] != 0 && d.laneAliveMs[1] == 0);
        // Раунд 49 (П2): часы порта 2 не заведены (laneid 0 не
        // приходил) — «данных о порте нет», порт жив вместе с УТР
        check("Б: isLaneAlive(0) жив; порт 2 без данных — жив (Р49)",
              state.isLaneAlive(d, 0) && state.isLaneAlive(d, 1));

        // laneid 0 → порт ВОЛС 2 (индекс 1)
        TelemetryBatch b0;
        TelemetryBatch::UdiagLine line0;
        line0.module = 4;
        line0.chIdx = -1;
        line0.msgSeq = 2;
        line0.hsrLane = 0;
        b0.lines.append(line0);
        state.applyLiveBatch(b0);
        const utr::UtrData d2 = state.utr(4);
        check("Б: laneid 0 обновил ИНДЕКС 1 (порт ВОЛС 2)",
              d2.laneAliveMs[1] != 0 && d2.laneAliveMs[0] != 0);

        // laneid «нет тега» (−1) — индексы не трогает
        TelemetryBatch bn;
        TelemetryBatch::UdiagLine lineN;
        lineN.module = 4;
        lineN.chIdx = -1;
        lineN.msgSeq = 3;
        lineN.hsrLane = -1;
        bn.lines.append(lineN);
        state.applyLiveBatch(bn);
        const quint64 keep0 = state.utr(4).laneAliveMs[0];
        const quint64 keep1 = state.utr(4).laneAliveMs[1];
        check("Б: laneid −1 (без тега) часы портов не трогает",
              keep0 != 0 && keep1 != 0);
    }

    // ===== В. Карточка и линия: laneid → цвет порта/линии =====
    {
        // карта (по подсказкам линий): модуль 4 = «С/У № 8 — УТР 1»,
        // модуль 3 = «С/У № 8 — УТР 2»; внутренняя линия С/У № 8:
        // «УТР 1 (ВОЛС 2) → УТР 2 (ВОЛС 1)» — a=модуль 4, b=модуль 3
        AppState state;
        SchemeView view;
        view.rebuild(cfg, &state);
        // обрыв у a=УТР1 (модуль 4): приходит только laneid 1
        // (порт ВОЛС 1 жив), laneid 0 (порт ВОЛС 2) — нет
        TelemetryBatch b;
        TelemetryBatch::UdiagLine la;
        la.module = 4;
        la.chIdx = -1;
        la.msgSeq = 1;
        la.hsrLane = 1;                // laneid 1 → порт ВОЛС 1 (индекс 0)
        b.lines.append(la);
        // у b=УТР2 (модуль 3) оба порта живы (laneid 0 и 1)
        TelemetryBatch::UdiagLine lb0;
        lb0.module = 3;
        lb0.chIdx = -1;
        lb0.msgSeq = 1;
        lb0.hsrLane = 0;               // laneid 0 → порт ВОЛС 2 (индекс 1)
        b.lines.append(lb0);
        TelemetryBatch::UdiagLine lb1;
        lb1.module = 3;
        lb1.chIdx = -1;
        lb1.msgSeq = 2;
        lb1.hsrLane = 1;               // порт ВОЛС 1
        b.lines.append(lb1);
        state.applyLiveBatch(b);
        view.onUtrChanged(3);
        view.onUtrChanged(4);

        UtrItem *u4 = view.items().value(4, nullptr);
        check("В: карточка УТР1 С/У №8 (модуль 4) есть", u4 != nullptr);

        // Раунд 48 (П3): у a=УТР1 (модуль 4) мёртв порт ВОЛС 2,
        // у b=УТР2 (модуль 3) оба порта живы → ОДИН мёртвый порт:
        // линия НЕ красная, подсказка называет порт ВОЛС 2
        QGraphicsPathItem *fiber = nullptr;
        for (QGraphicsItem *it : view.scene()->items())
            if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it)) {
                const QString tip = pi->toolTip();
                if (pi->pen().widthF() >= 2.5
                    && tip.contains(QStringLiteral(
                        "С/У № 8 — УТР 1 (ВОЛС 2)"))
                    && tip.contains(QStringLiteral(
                        "С/У № 8 — УТР 2 (ВОЛС 1)")))
                    fiber = pi;
            }
        check("В: внутренняя линия С/У № 8 найдена", fiber != nullptr);
        check("В: один мёртвый порт: линия НЕ красная (Раунд 48)",
              fiber && fiber->pen().color() != Theme::Err);
        // Раунд 49 (П2): у a=УТР1 часы порта ВОЛС 2 НЕ ЗАВЕДЕНЫ
        // (laneid 0 не приходил) — «данных о порте нет»: это НЕ
        // обрыв и не предупреждение — подсказка чистая. Прежняя
        // проверка ждала «порт ВОЛС 2» в подсказке — теперь
        // предупреждение ставится только при ЗАВЕДЁННЫХ часах
        check("В: порт без lane-данных: подсказка чистая (Раунд 49)",
              fiber && !fiber->toolTip().contains(
                  QStringLiteral("не принимает данные")));

        // «оживим» порт ВОЛС 2 у a laneid'ом 0 — линия вернётся к норме
        TelemetryBatch b2;
        TelemetryBatch::UdiagLine alive;
        alive.module = 4;
        alive.chIdx = -1;
        alive.msgSeq = 3;
        alive.hsrLane = 0;              // laneid 0 → порт ВОЛС 2 (индекс 1)
        b2.lines.append(alive);
        state.applyLiveBatch(b2);
        view.onUtrChanged(4);
        fiber = nullptr;
        for (QGraphicsItem *it : view.scene()->items())
            if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it)) {
                const QString tip = pi->toolTip();
                if (pi->pen().widthF() >= 2.5
                    && tip.contains(QStringLiteral(
                        "С/У № 8 — УТР 1 (ВОЛС 2)"))
                    && tip.contains(QStringLiteral(
                        "С/У № 8 — УТР 2 (ВОЛС 1)")))
                    fiber = pi;
            }
        check("В: laneid 0 ожил (порт ВОЛС 2): линия вернулась к норме",
              fiber && fiber->pen().color() != Theme::Err
              && !fiber->toolTip().contains(
                  QStringLiteral("обрыв ВОЛС")));
    }

    if (fails == 0) {
        printf("R46-PROBE: OK\n");
        return 0;
    }
    printf("R46-PROBE: FAILED (%d)\n", fails);
    return 1;
}
