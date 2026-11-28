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

NodeView nodeView(const utr::UtrData *d, quint64 nowMs, int ttlMs,
                  int laneTtlMs)
{
    NodeView v;
    if (!d)
        return v;
    v.alive = utr::utrAlive(*d, nowMs, ttlMs);
    v.known = d->laneAliveMs[0] != 0 || d->laneAliveMs[1] != 0;
    for (int lane = 0; lane < 2; ++lane)
        v.seen[lane] = utr::laneAlive(*d, lane, nowMs, laneTtlMs);
    // Ни одна копия не доходит (УТР выключен/отрезан): таймаут копий
    // короче общего TTL, и до «НЕТ ДАННЫХ» УТР ещё «жив» — в сравнении
    // соседей такой УТР не участвует (иначе ложный обрыв рядом с ним)
    if (v.known && !v.seen[0] && !v.seen[1])
        v.alive = false;
    return v;
}

int armLinkIndex(const QVector<int> &ring, int armA, int armB)
{
    const int n = ring.size();
    if (armA != 0 && armB != 0 && n >= 2) {
        for (int i = 0; i < n; ++i) {
            const int a = ring[i], b = ring[(i + 1) % n];
            if ((a == armA && b == armB) || (a == armB && b == armA))
                return i;
        }
    }
    return n - 1;
}

Result evaluate(const QVector<int> &ring, const QMap<int, utr::UtrData> &utrs,
                quint64 nowMs, int ttlMs, int laneTtlMs, int armIndex)
{
    QVector<NodeView> views;
    views.reserve(ring.size());
    for (int m : ring) {
        const auto it = utrs.constFind(m);
        views << nodeView(it == utrs.constEnd() ? nullptr : &it.value(),
                          nowMs, ttlMs, laneTtlMs);
    }
    return evaluateViews(ring, views, armIndex);
}

Result evaluateViews(const QVector<int> &ring, const QVector<NodeView> &views,
                     int armIndex)
{
    Result r;
    const int n = ring.size();
    if (n < 2 || views.size() != n)
        return r;
    if (armIndex < 0 || armIndex >= n)
        armIndex = n - 1;

    const auto usable = [&views](int i) {
        return views[i].alive && views[i].known;
    };

    // Сводка для участка АРМ: сколько живых УТР доставляют каждую копию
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

    for (int i = 0; i < n; ++i) {
        const int j = (i + 1) % n;
        Link l;
        l.moduleA = ring[i];
        l.moduleB = ring[j];
        l.armLink = (i == armIndex);
        if (l.armLink) {
            // Обрыв с одной из сторон ответвителя АРМ: копию одного
            // направления не доставляет ни один живой УТР
            if (usableCount > 0) {
                int lost = -1;
                if (deliver[0] == 0 && deliver[1] > 0) lost = 0;
                if (deliver[1] == 0 && deliver[0] > 0) lost = 1;
                if (lost >= 0) {
                    l.state = LinkState::Broken;
                    l.reason = QStringLiteral(
                        "Обрыв ВОЛС на участке АРМ (УТР %1 — АРМ — УТР %2): "
                        "копия %3 не доходит до АРМ ни от одного УТР")
                        .arg(l.moduleA).arg(l.moduleB).arg(laneName(lost));
                } else {
                    l.state = LinkState::Ok;
                }
            }
        } else if (usable(i) && usable(j)) {
            const NodeView &a = views[i];
            const NodeView &b = views[j];
            if (a.seen[0] != b.seen[0] || a.seen[1] != b.seen[1]) {
                l.state = LinkState::Broken;
                l.reason = QStringLiteral(
                    "Обрыв ВОЛС между УТР %1 и УТР %2: от УТР %1 до АРМ "
                    "доходит %3, от УТР %2 — %4")
                    .arg(l.moduleA).arg(l.moduleB)
                    .arg(seenText(a), seenText(b));
            } else {
                l.state = LinkState::Ok;
            }
        }
        r.links << l;
    }
    return r;
}

Result Confirm::apply(const Result &raw, quint64 nowMs, int confirmMs)
{
    Result out = raw;
    QMap<QPair<int, int>, quint64> next;
    for (Link &l : out.links) {
        if (l.state != LinkState::Broken)
            continue;
        const QPair<int, int> key(l.moduleA, l.moduleB);
        quint64 since = m_since.value(key, 0);
        if (since == 0 || since > nowMs)   // новый признак (или часы назад)
            since = nowMs;
        next.insert(key, since);
        if (nowMs - since < quint64(confirmMs)) {
            l.state = LinkState::Ok;      // ещё не подтверждён
            l.reason.clear();
        }
    }
    m_since = next;
    return out;
}

} // namespace fiber
