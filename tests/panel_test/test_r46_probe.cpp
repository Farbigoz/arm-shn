// Раунд 46 — инверсия маппинга диагностики портов ВОЛС:
// hsr.laneid 0 = порт ВОЛС 2, laneid 1 = порт ВОЛС 1 (прежний маппинг
// был обратным — порты на мнемосхеме красили не те). Проверяется
// ПОЛНЫЙ ПУТЬ: бит 0x1000 в multifield СЫРОГО Ethernet-кадра →
// RawEth.hsrLane → TelemetryLine.hsrLane → applyLiveBatch →
// laneAliveMs[lane] (v1.1.0: lane хранится как есть) → FiberDiag →
// линия ВОЛС updateFiberHealth. laneAliveMs в архив НЕ сериализуется,
// точка инверсии одна — applyLiveBatch (индекс = 1 - laneid).
#include <QApplication>
#include <QElapsedTimer>
#include <QThread>
#include <QGraphicsPathItem>
#include <QObject>
#include <QPen>
#include <cstdio>

#include "AppState.h"
#include "FiberDiag.h"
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

    // ===== Б. lane хранится как есть (v1.1.0): laneAliveMs[lane] =====
    // lane в теге HSR — порт УТР-ОТПРАВИТЕЛЯ (копия A/B); инверсии нет
    {
        AppState state;
        auto feed = [&state](int module, int seq, int lane) {
            TelemetryBatch b;
            TelemetryBatch::UdiagLine line;
            line.module = module;
            line.chIdx = -1;
            line.msgSeq = seq;
            line.hsrLane = lane;
            b.lines.append(line);
            state.applyLiveBatch(b);
        };
        feed(4, 1, 1);
        check("Б: lane 1 обновил laneAliveMs[1]",
              state.liveUtrs().value(4).laneAliveMs[1] != 0
              && state.liveUtrs().value(4).laneAliveMs[0] == 0);
        feed(4, 2, 0);
        check("Б: lane 0 обновил laneAliveMs[0]",
              state.liveUtrs().value(4).laneAliveMs[0] != 0);
        const utr::UtrData before = state.liveUtrs().value(4);
        feed(4, 3, -1);
        check("Б: без тега (−1) часы копий не трогаются",
              state.liveUtrs().value(4).laneAliveMs[0] == before.laneAliveMs[0]
              && state.liveUtrs().value(4).laneAliveMs[1] == before.laneAliveMs[1]);
    }

    // ===== В. Обрыв между соседями по кольцу — красная линия =====
    // УТР a доставляет только копию A, сосед b — только B: участок a–b
    // оборван (FiberDiag). Подтверждение обрыва — 1 с, таймаут копии —
    // 1 с: копии подаются повторно, пока идёт ожидание.
    {
        AppState state;
        state.setScheme(cfg);
        SchemeView view;
        view.rebuild(cfg, &state);
        const QVector<int> ring = state.ringModules();
        check("В: в кольце ≥ 5 УТР", ring.size() >= 5);
        const int a = ring.value(3), b = ring.value(4);
        auto feedBreak = [&](int seq) {
            TelemetryBatch t;
            TelemetryBatch::UdiagLine la;
            la.module = a; la.chIdx = -1; la.msgSeq = seq; la.hsrLane = 0;
            TelemetryBatch::UdiagLine lb;
            lb.module = b; lb.chIdx = -1; lb.msgSeq = seq; lb.hsrLane = 1;
            t.lines << la << lb;
            state.applyLiveBatch(t);
        };
        QElapsedTimer et;
        et.start();
        int seq = 1;
        while (et.elapsed() < 1600) {
            feedBreak(seq++);
            view.refreshAll();
            app.processEvents();
            QThread::msleep(100);
        }
        const fiber::Result fr = state.fiberHealth();
        const fiber::Link *l = fr.find(a, b);
        check("В: участок a–b оборван (FiberDiag)",
              l && l->state == fiber::LinkState::Broken);
        QGraphicsPathItem *fiberItem = nullptr;
        for (QGraphicsItem *it : view.scene()->items())
            if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it))
                if (pi->toolTip().contains(QStringLiteral("Обрыв ВОЛС между УТР %1 и УТР %2")
                                               .arg(a).arg(b)))
                    fiberItem = pi;
        check("В: линия a–b красная, причина в подсказке",
              fiberItem && fiberItem->pen().color() != Theme::Fiber);

        // обе копии у обоих — обрыва нет, линия в норме
        TelemetryBatch ok;
        for (int m : { a, b })
            for (int lane : { 0, 1 }) {
                TelemetryBatch::UdiagLine x;
                x.module = m; x.chIdx = -1; x.msgSeq = seq; x.hsrLane = lane;
                ok.lines << x;
            }
        state.applyLiveBatch(ok);
        view.refreshAll();
        const fiber::Link *l2 = state.fiberHealth().find(a, b);
        check("В: копии вернулись — участок в норме сразу",
              l2 && l2->state == fiber::LinkState::Ok);
    }

    if (fails == 0) {
        printf("R46-PROBE: OK\n");
        return 0;
    }
    printf("R46-PROBE: FAILED (%d)\n", fails);
    return 1;
}
