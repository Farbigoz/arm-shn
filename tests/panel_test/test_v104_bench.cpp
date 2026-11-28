// v1.0.4: замер зависаний окна при работе с БОЛЬШИМИ файлами архива
// (замечание оператора: 300 МБ .utrar и .umrec — окно АРМ зависает
// при открытии файла, при воспроизведении .umrec и при переходе по
// ползунку к определённому времени).
//
// Модель полного стека как в MainWindow (SchemeView + активная запись)
// + три сценария:
//   1) открытие большого .utrar (индекс записей + якорь);
//   2) открытие большого .umrec (двойной проход файла);
//   3) seek по ползунку (вперёд/назад) на обоих форматах.
// Критерий отзывчивости GUI-потока: операция ≤ 300 мс.
#include "AppState.h"
#include "SchemeConfig.h"
#include "SchemeView.h"
#include "Theme.h"
#include "UdpTelemetry.h"

#include <QApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <cstdio>

static qint64 measure(const char *what, std::function<void()> fn)
{
    QElapsedTimer tm;
    tm.start();
    fn();
    const qint64 ms = tm.elapsed();
    printf("  %-42s %6lld мс  %s\n", what, ms, ms <= 300 ? "OK" : "ЗАВИСАНИЕ");
    return ms;
}

// v1.0.4: ожидание готовности фоновой подготовки (крутит события GUI —
// модель живого окна). Возвращает время до ready, -1 — таймаут.
static qint64 waitReady(QApplication &app, AppState &state, int timeoutMs = 60000)
{
    QElapsedTimer tm;
    tm.start();
    while (tm.elapsed() < timeoutMs) {
        if (state.playback()->isReady() && !state.playback()->isBusy())
            return tm.elapsed();
        app.processEvents(QEventLoop::AllEvents, 50);
    }
    return (state.playback()->isReady() && !state.playback()->isBusy())
        ? tm.elapsed() : -1;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-v104bench"));
    Theme::setLight(false);

    const QString utar = QStringLiteral(
        "/home/z/my-project/bench/2026-11-20/09h.utrar");
    const QString umrec = QStringLiteral("/home/z/my-project/bench/big.umrec");
    if (!QFile::exists(utar) || !QFile::exists(umrec)) {
        printf("ФАЙЛЫ НЕ НАЙДЕНЫ: %s / %s — запустите gen_big_archives.py\n",
               qPrintable(utar), qPrintable(umrec));
        return 2;
    }

    AppState state;
    state.setScheme(SchemeConfig::defaultScheme());
    UdpTelemetry udp;
    state.playback()->setUdpTelemetry(&udp);
    QObject::connect(&udp, &UdpTelemetry::batchReady,
                     &state, &AppState::applyPlaybackBatch);
    SchemeView view;
    view.rebuild(state.scheme(), &state);

    qint64 worst = 0;
    QString err;

    // --- 1) ОТКРЫТИЕ большого .utrar -----------------------------------
    printf("1) Открытие .utrar (%lld МБ):\n",
           qint64(QFile(utar).size() / 1048576));
    // v1.0.4: open() возвращается мгновенно; блокировка GUI-потока —
    // НЕТ (окно живое). Фоновая подготовка: замер времени до готовности.
    worst = qMax(worst, measure("open(.utrar) — возврат", [&] {
        if (!state.playback()->open(utar, &err))
            printf("     открыть не удалось: %s\n", qPrintable(err));
    }));
    {
        // Диагностика: пока waitReady крутит события, печатаем состояние
        QElapsedTimer tm;
        tm.start();
        int lastIdx = -2;
        while (tm.elapsed() < 60000) {
            if (state.playback()->isReady() && !state.playback()->isBusy())
                break;
            app.processEvents(QEventLoop::AllEvents, 200);
            const int idxCount = int(state.playback()->indexedEntries());
            if (idxCount != lastIdx) {
                printf("    [%lld мс] indexing: %s, записей в индексе: %d\n",
                       (long long)tm.elapsed(),
                       state.playback()->isIndexing() ? "да" : "нет",
                       idxCount);
                lastIdx = idxCount;
            }
        }
        const qint64 t = (state.playback()->isReady()
                          && !state.playback()->isBusy())
            ? tm.elapsed() : -1;
        printf("  %-42s %6lld мс  %s\n", "готовность (фон, окно живое)",
               t, t >= 0 ? "OK" : "FAIL");
    }
    app.processEvents();
    int aliveUtar = 0;
    for (int m = 1; m <= 12; ++m)
        if (state.isAlive(state.utr(m))) ++aliveUtar;
    printf("     живых УТР после открытия: %d из 12\n", aliveUtar);
    // переход в середину файла через ползунок (по готовому индексу —
    // мгновенно, без фоновой работы)
    worst = qMax(worst, measure("seek 50% (ползунок)", [&] {
        state.playback()->seekTo(state.playback()->minTime()
                                 + state.playback()->duration() / 2);
    }));
    worst = qMax(worst, measure("seek назад 10% (ползунок)", [&] {
        state.playback()->seekTo(state.playback()->minTime()
                                 + state.playback()->duration() / 10);
    }));
    state.playback()->close();

    // --- 2) ОТКРЫТИЕ большого .umrec -----------------------------------
    printf("2) Открытие .umrec (%lld МБ):\n",
           qint64(QFile(umrec).size() / 1048576));
    bool umrecOk = false;
    worst = qMax(worst, measure("open(.umrec) — возврат", [&] {
        umrecOk = state.playback()->open(umrec, &err);
    }));
    if (!umrecOk) {
        printf("     открыть не удалось: %s\n", qPrintable(err));
    } else {
        const qint64 t = waitReady(app, state);
        printf("  %-42s %6lld мс  %s\n", "готовность (фон, окно живое)",
               t, t >= 0 && t <= 30000 ? "OK" : "FAIL");
        printf("     диапазон: %lld…%lld (%lld мин)\n",
               (long long)state.playback()->minTime(),
               (long long)state.playback()->maxTime(),
               (long long)(state.playback()->duration() / 60000));
        int alive0 = 0;
        for (int m = 1; m <= 12; ++m)
            if (state.isAlive(state.utr(m))) ++alive0;
        printf("     живых УТР после открытия: %d из 12\n", alive0);
    }
    app.processEvents();
    // v1.0.4: seek() возвращается мгновенно; прогон идёт пакетами
    // (GUI живой). Замер: возврат + время до позиции.
    worst = qMax(worst, measure("seek 50% — возврат", [&] {
        state.playback()->seekTo(state.playback()->minTime()
                                 + state.playback()->duration() / 2);
    }));
    waitReady(app, state);
    int aliveMid = 0;
    for (int m = 1; m <= 12; ++m)
        if (state.isAlive(state.utr(m))) ++aliveMid;
    printf("     живых УТР на 50%%: %d из 12\n", aliveMid);
    worst = qMax(worst, measure("seek назад 10% — возврат", [&] {
        state.playback()->seekTo(state.playback()->minTime()
                                 + state.playback()->duration() / 10);
    }));
    waitReady(app, state);
    int aliveBack = 0;
    for (int m = 1; m <= 12; ++m)
        if (state.isAlive(state.utr(m))) ++aliveBack;
    printf("     живых УТР после отката на 10%%: %d из 12\n", aliveBack);
    app.processEvents();
    state.playback()->close();

    // v1.0.4: критерий — ни одна ОПЕРАЦИЯ GUI-потока не длиннее 300 мс
    // (фон может идти дольше — окно при этом живое, крутит события)
    printf("ХУДШАЯ БЛОКИРУЮЩАЯ ОПЕРАЦИЯ: %lld мс — %s\n", worst,
           worst <= 300 ? "V104-BENCH: OK" : "V104-BENCH: FAIL");
    return worst <= 300 ? 0 : 1;
}
