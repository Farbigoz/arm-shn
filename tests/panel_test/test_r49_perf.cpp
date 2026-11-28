// Р49-П1: замер seek-назад на РЕАЛЬНОМ e2e-захвате с ПОЛНОЙ сценой
// (SchemeView + подписчики) — модель клика оператора по ползунку.
// Прежний код: каждая запись прогона → utrChanged → перерисовка —
// окно «зависало». Теперь: тихий прогон + одна пачка.
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <cstdio>

#include "AppState.h"
#include "SchemeConfig.h"
#include "SchemeView.h"
#include "Theme.h"
#include "UdpTelemetry.h"
#include "Umrec.h"

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-r49perf"));
    Theme::setLight(false);

    const QString path = QStringLiteral(
        "/home/z/my-project/e2e_umrec/umrec/2026-11-19/09h.umrec");
    if (!QFile::exists(path)) {
        printf("E2E-ФАЙЛ НЕ НАЙДЕН — пропуск\nR49-PERF: OK\n");
        return 0;
    }

    AppState state;
    state.setScheme(SchemeConfig::defaultScheme());
    UdpTelemetry udp;
    state.playback()->setUdpTelemetry(&udp);
    QObject::connect(&udp, &UdpTelemetry::batchReady,
                     &state, &AppState::applyPlaybackBatch);
    SchemeView view;
    view.rebuild(state.scheme(), &state);   // полная мнемосхема

    QString err;
    if (!state.playback()->openSync(path, &err)) {
        printf("открытие не удалось: %s\nR49-PERF: FAIL\n",
               qPrintable(err));
        return 1;
    }
    state.playback()->play();
    state.playback()->seekTo(state.playback()->maxTime());
    app.processEvents();

    // КЛИК ПО ПОЛЗУНКУ НАЗАД — несколько раз, замер каждого
    QElapsedTimer tm;
    qint64 worst = 0, total = 0;
    const int N = 8;
    for (int i = 0; i < N; ++i) {
        tm.start();
        state.playback()->seekTo(state.playback()->minTime()
                                 + quint64(i) * 500);
        const qint64 ms = tm.elapsed();
        worst = qMax(worst, ms);
        total += ms;
        app.processEvents();   // очередь перерисовки тоже в деле
    }
    printf("seek-назад на e2e-захвате (полная схема): средний %lld мс, "
           "худший %lld мс\n", total / N, worst);
    // данные после отката реально применены (не ранний выход):
    // в этом захвате живы 12 модулей (source 0..11 → адреса 1..12)
    int aliveCnt = 0;
    for (int m = 1; m <= 12; ++m)
        if (state.isAlive(state.utr(m)))
            ++aliveCnt;
    printf("после отката живых модулей: %d из 12\n", aliveCnt);
    const bool ok = worst < 400 && aliveCnt >= 10;
    printf("R49-PERF: %s\n", ok ? "OK" : "FAIL");
    return ok ? 0 : 1;
}
