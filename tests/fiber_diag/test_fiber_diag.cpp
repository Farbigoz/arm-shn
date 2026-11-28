// Автотест логики обрыва кольца ВОЛС (src/FiberDiag.*), без GUI.
// Сборка: tests/fiber_diag/CMakeLists.txt (цель test_fiber_diag).

#include "FiberDiag.h"

#include <cstdio>

using fiber::LinkState;
using fiber::NodeView;

static int g_fail = 0;

static void check(const char *what, bool ok)
{
    std::printf("%s %s\n", ok ? "[ OK ]" : "[FAIL]", what);
    if (!ok) ++g_fail;
}

static NodeView nv(bool a, bool b, bool alive = true, bool known = true)
{
    NodeView v;
    v.alive = alive;
    v.known = known;
    v.seen[0] = a;
    v.seen[1] = b;
    return v;
}

static QVector<int> ring12()
{
    QVector<int> r;
    for (int m = 1; m <= 12; ++m) r << m;
    return r;
}

static LinkState st(const fiber::Result &r, int a, int b)
{
    const fiber::Link *l = r.find(a, b);
    return l ? l->state : LinkState::Unknown;
}

int main()
{
    const QVector<int> ring = ring12();

    {   // Норма: все копии доходят
        QVector<NodeView> v(12, nv(true, true));
        const fiber::Result r = fiber::evaluateViews(ring, v);
        check("норма: обрывов нет", !r.anyBroken());
        check("норма: 12 участков (11 + АРМ)", r.links.size() == 12);
        check("норма: участок 5-6 Ok", st(r, 5, 6) == LinkState::Ok);
        check("норма: линия АРМ 12-1 Ok", st(r, 12, 1) == LinkState::Ok);
    }
    {   // Обрыв обоих волокон между 5 и 6: 1..5 теряют A, 6..12 теряют B
        QVector<NodeView> v;
        for (int m = 1; m <= 12; ++m)
            v << (m <= 5 ? nv(false, true) : nv(true, false));
        const fiber::Result r = fiber::evaluateViews(ring, v);
        check("обрыв 5-6: участок 5-6 Broken", st(r, 5, 6) == LinkState::Broken);
        check("обрыв 5-6: остальные Ok",
              st(r, 4, 5) == LinkState::Ok && st(r, 6, 7) == LinkState::Ok
              && st(r, 1, 2) == LinkState::Ok && st(r, 11, 12) == LinkState::Ok);
        check("обрыв 5-6: линия АРМ Ok", st(r, 12, 1) == LinkState::Ok);
        check("обрыв 5-6: ровно один участок",
              r.brokenReasons().size() == 1);
        check("обрыв 5-6: порт 2 УТР 5 и порт 1 УТР 6",
              r.portBroken(5, 1) && r.portBroken(6, 0)
              && !r.portBroken(5, 0) && !r.portBroken(6, 1));
    }
    {   // Обрыв ОДНОГО волокна 5→6: теряется только A у 1..5
        QVector<NodeView> v;
        for (int m = 1; m <= 12; ++m)
            v << (m <= 5 ? nv(false, true) : nv(true, true));
        const fiber::Result r = fiber::evaluateViews(ring, v);
        check("одно волокно 5-6: Broken", st(r, 5, 6) == LinkState::Broken);
        check("одно волокно 5-6: один участок", r.brokenReasons().size() == 1);
    }
    {   // Направления наоборот (A и B поменяны) — правило то же
        QVector<NodeView> v;
        for (int m = 1; m <= 12; ++m)
            v << (m <= 5 ? nv(true, false) : nv(false, true));
        const fiber::Result r = fiber::evaluateViews(ring, v);
        check("обрыв 5-6 (lane наоборот): Broken",
              st(r, 5, 6) == LinkState::Broken && r.brokenReasons().size() == 1);
    }
    {   // Обрыв на стороне АРМ: копия B не доходит ни от кого
        QVector<NodeView> v(12, nv(true, false));
        const fiber::Result r = fiber::evaluateViews(ring, v);
        check("сторона АРМ: линия 12-1 Broken", st(r, 12, 1) == LinkState::Broken);
        check("сторона АРМ: межузловые Ok", st(r, 5, 6) == LinkState::Ok);
        check("сторона АРМ: порт 2 УТР 12 и порт 1 УТР 1",
              r.portBroken(12, 1) && r.portBroken(1, 0));
    }
    {   // УТР 6 выключен: соседние участки неизвестны, не красятся
        QVector<NodeView> v;
        for (int m = 1; m <= 12; ++m) {
            if (m == 6) v << nv(false, false, false, true);
            else v << (m <= 5 ? nv(false, true) : nv(true, false));
        }
        const fiber::Result r = fiber::evaluateViews(ring, v);
        check("УТР 6 выключен: обрывов нет", !r.anyBroken());
        check("УТР 6 выключен: 5-6 и 6-7 Unknown",
              st(r, 5, 6) == LinkState::Unknown && st(r, 6, 7) == LinkState::Unknown);
    }
    {   // Два обрыва (3-4 и 8-9): 4..8 отрезаны, 1..3 только B, 9..12 только A
        QVector<NodeView> v;
        for (int m = 1; m <= 12; ++m) {
            if (m >= 4 && m <= 8) v << nv(false, false, false, true);
            else v << (m <= 3 ? nv(false, true) : nv(true, false));
        }
        const fiber::Result r = fiber::evaluateViews(ring, v);
        check("два обрыва: линия АРМ Ok", st(r, 12, 1) == LinkState::Ok);
        check("два обрыва: отрезанные участки Unknown",
              st(r, 3, 4) == LinkState::Unknown && st(r, 8, 9) == LinkState::Unknown);
    }
    {   // Нет сведений о lane (UDP/архив) — всё Unknown
        QVector<NodeView> v(12, nv(false, false, true, false));
        const fiber::Result r = fiber::evaluateViews(ring, v);
        check("без lane: обрывов нет", !r.anyBroken());
        check("без lane: 5-6 Unknown", st(r, 5, 6) == LinkState::Unknown);
    }

    // --- АРМ на участке 11-12 (arm_link: [11, 12]) -----------------------
    const int arm1112 = fiber::armLinkIndex(ring, 12, 11);
    check("arm_link [12,11] -> индекс 10", arm1112 == 10);
    check("arm_link не задан -> замыкающая (11)",
          fiber::armLinkIndex(ring, 0, 0) == 11);
    check("arm_link не соседи -> замыкающая (11)",
          fiber::armLinkIndex(ring, 3, 9) == 11);
    {   // Обрыв 11-12 (на участке АРМ): у ВСЕХ пропала копия B (живой тест)
        QVector<NodeView> v(12, nv(true, false));
        const fiber::Result r = fiber::evaluateViews(ring, v, arm1112);
        check("АРМ 11-12, обрыв 11-12: участок 11-12 Broken",
              st(r, 11, 12) == LinkState::Broken);
        check("АРМ 11-12, обрыв 11-12: замыкающая 12-1 Ok",
              st(r, 12, 1) == LinkState::Ok);
        check("АРМ 11-12, обрыв 11-12: один участок",
              r.brokenReasons().size() == 1);
    }
    {   // Обрыв замыкающей 12-1 при АРМ на 11-12: соседи 12 и 1 различаются
        QVector<NodeView> v;
        for (int m = 1; m <= 12; ++m)
            v << (m == 12 ? nv(true, false) : nv(false, true));
        const fiber::Result r = fiber::evaluateViews(ring, v, arm1112);
        check("АРМ 11-12, обрыв 12-1: замыкающая Broken",
              st(r, 12, 1) == LinkState::Broken);
        check("АРМ 11-12, обрыв 12-1: один участок",
              r.brokenReasons().size() == 1);
        check("АРМ 11-12, обрыв 12-1: порт 2 УТР 12 и порт 1 УТР 1",
              r.portBroken(12, 1) && r.portBroken(1, 0));
    }

    {   // Подтверждение по времени: вспышка короче 2 с не считается обрывом
        QVector<NodeView> bad;
        for (int m = 1; m <= 12; ++m)
            bad << (m <= 5 ? nv(false, true) : nv(true, false));
        const QVector<NodeView> ok(12, nv(true, true));
        fiber::Confirm c;
        fiber::Result r = c.apply(fiber::evaluateViews(ring, bad), 1000, 2000);
        check("подтверждение: сразу не обрыв", !r.anyBroken());
        r = c.apply(fiber::evaluateViews(ring, bad), 2500, 2000);
        check("подтверждение: через 1.5 с ещё не обрыв", !r.anyBroken());
        r = c.apply(fiber::evaluateViews(ring, ok), 2600, 2000);
        check("подтверждение: норма сбрасывает", !r.anyBroken());
        r = c.apply(fiber::evaluateViews(ring, bad), 3000, 2000);
        r = c.apply(fiber::evaluateViews(ring, bad), 4500, 2000);
        check("подтверждение: после сброса 1.5 с — не обрыв", !r.anyBroken());
        r = c.apply(fiber::evaluateViews(ring, bad), 5000, 2000);
        check("подтверждение: 2 с непрерывно — обрыв 5-6",
              st(r, 5, 6) == LinkState::Broken && r.brokenReasons().size() == 1);
        r = c.apply(fiber::evaluateViews(ring, ok), 5100, 2000);
        check("подтверждение: восстановление сразу", !r.anyBroken());
    }

    {   // УТР 6 выключен: копий нет уже 1 с, а общий TTL (5 с) не истёк
        QMap<int, utr::UtrData> utrs;
        const quint64 now = 100000;
        for (int m = 1; m <= 12; ++m) {
            utr::UtrData d;
            d.module = m;
            const quint64 last = (m == 6) ? now - 2000 : now - 10;
            d.lastUpdateMs = last;
            d.laneAliveMs[0] = d.laneAliveMs[1] = last;
            utrs.insert(m, d);
        }
        const fiber::Result r = fiber::evaluate(ring, utrs, now, 5000, 1000);
        check("УТР 6 молчит 2 с (TTL 5 с, копии 1 с): обрывов нет",
              !r.anyBroken());
    }

    std::printf(g_fail ? "FAILED: %d\n" : "ALL PASSED\n", g_fail);
    return g_fail ? 1 : 0;
}
