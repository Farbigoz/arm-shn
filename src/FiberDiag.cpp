// Диагностика обрыва кольца ВОЛС — реализация (см. FiberDiag.h).

#include "FiberDiag.h"

namespace fiber {

namespace {

QString laneName(int lane)
{
    return lane == 0 ? QStringLiteral("A") : QStringLiteral("B");
}

// Какие копии доходят — текстом: «A и B», «только A», «нет»
QString seenText(const NodeView &v)
{
    if (v.seen[0] && v.seen[1]) return QStringLiteral("копии A и B");
    if (v.seen[0]) return QStringLiteral("только копия A");
    if (v.seen[1]) return QStringLiteral("только копия B");
    return QStringLiteral("копий нет");
}

} // namespace

bool Result::anyBroken() const
{
    for (const Link &l : links)
        if (l.state == LinkState::Broken)
            return true;
    return false;
}

bool Result::portBroken(int module, int port) const
{
    // Участок a→b соединяет порт ВОЛС 2 (индекс 1) УТР a с портом ВОЛС 1
    // (индекс 0) УТР b — так же нарисованы линии на мнемосхеме
    for (const Link &l : links) {
        if (l.state != LinkState::Broken)
            continue;
        if (port == 1 && l.moduleA == module) return true;
        if (port == 0 && l.moduleB == module) return true;
    }
    return false;
}

const Link *Result::find(int a, int b) const
{
    for (const Link &l : links)
        if ((l.moduleA == a && l.moduleB == b)
            || (l.moduleA == b && l.moduleB == a))
            return &l;
    return nullptr;
}

QStringList Result::brokenReasons() const
{
    QStringList out;
    for (const Link &l : links)
        if (l.state == LinkState::Broken)
            out << l.reason;
    return out;
}

NodeView nodeView(const utr::UtrData *d, quint64 nowMs, int ttlMs)
{
    NodeView v;
    if (!d)
        return v;
    v.alive = utr::utrAlive(*d, nowMs, ttlMs);
    v.known = d->laneAliveMs[0] != 0 || d->laneAliveMs[1] != 0;
    for (int lane = 0; lane < 2; ++lane)
        v.seen[lane] = utr::laneAlive(*d, lane, nowMs, ttlMs);
    return v;
}

Result evaluate(const QVector<int> &ring, const QMap<int, utr::UtrData> &utrs,
                quint64 nowMs, int ttlMs)
{
    QVector<NodeView> views;
    views.reserve(ring.size());
    for (int m : ring) {
        const auto it = utrs.constFind(m);
        views << nodeView(it == utrs.constEnd() ? nullptr : &it.value(),
                          nowMs, ttlMs);
    }
    return evaluateViews(ring, views);
}

Result evaluateViews(const QVector<int> &ring, const QVector<NodeView> &views)
{
    Result r;
    const int n = ring.size();
    if (n == 0 || views.size() != n)
        return r;

    const auto usable = [&views](int i) {
        return views[i].alive && views[i].known;
    };

    // --- участки между соседями по кольцу ---------------------------------
    for (int i = 0; i + 1 < n; ++i) {
        Link l;
        l.moduleA = ring[i];
        l.moduleB = ring[i + 1];
        if (usable(i) && usable(i + 1)) {
            const NodeView &a = views[i];
            const NodeView &b = views[i + 1];
            if (a.seen[0] != b.seen[0] || a.seen[1] != b.seen[1]) {
                l.state = LinkState::Broken;
                // Какая копия «обрывается» на этом участке — для пояснения
                QStringList lanes;
                for (int lane = 0; lane < 2; ++lane)
                    if (a.seen[lane] != b.seen[lane])
                        lanes << laneName(lane);
                l.reason = QStringLiteral(
                    "Обрыв ВОЛС между УТР %1 и УТР %2: от УТР %1 до АРМ "
                    "доходит %3, от УТР %2 — %4 (расходятся копии %5)")
                    .arg(l.moduleA).arg(l.moduleB)
                    .arg(seenText(a), seenText(b),
                         lanes.join(QStringLiteral(", ")));
            } else {
                l.state = LinkState::Ok;
            }
        }
        r.links << l;
    }

    // --- замыкающая линия через АРМ ---------------------------------------
    // Оборвана одна из сторон подключения АРМ: копию одного направления
    // не доставляет ни один живой УТР, другое направление доходит
    {
        Link l;
        l.moduleA = ring[n - 1];
        l.moduleB = ring[0];
        l.armLink = true;
        int usableCount = 0;
        int deliver[2] = {0, 0};
        for (int i = 0; i < n; ++i) {
            if (!usable(i))
                continue;
            ++usableCount;
            for (int lane = 0; lane < 2; ++lane)
                if (views[i].seen[lane])
                    ++deliver[lane];
        }
        if (usableCount > 0) {
            int lost = -1;
            if (deliver[0] == 0 && deliver[1] > 0) lost = 0;
            if (deliver[1] == 0 && deliver[0] > 0) lost = 1;
            if (lost >= 0) {
                l.state = LinkState::Broken;
                l.reason = QStringLiteral(
                    "Обрыв линии подключения АРМ (УТР %1 — АРМ — УТР %2): "
                    "копия %3 не доходит ни от одного УТР — проверьте "
                    "медиаконвертеры АРМ и их волокно")
                    .arg(l.moduleA).arg(l.moduleB).arg(laneName(lost));
            } else {
                l.state = LinkState::Ok;
            }
        }
        r.links << l;
    }
    return r;
}

} // namespace fiber
