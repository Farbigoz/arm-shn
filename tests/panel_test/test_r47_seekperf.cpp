// Замер производительности перемотки .umrec (Р47 П1): реальный файл
// e2e (206 КБ, ~30 мин записи) — seek вперёд/назад, время и счётчик
// fileSwitched. Критерий «быстро»: < 500 мс на seek.
#include <QApplication>
#include <QDateTime>
#include <cstdio>
#include "AppState.h"
#include "SchemeConfig.h"
#include "TelemetryTypes.h"
#include "Theme.h"
#include "UdpTelemetry.h"

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Theme::setLight(false);
    AppState state;
    state.setScheme(SchemeConfig::defaultScheme());
    UdpTelemetry udp;
    state.playback()->setUdpTelemetry(&udp);
    QObject::connect(&udp, &UdpTelemetry::batchReady,
                     &state, &AppState::applyPlaybackBatch);
    int switched = 0;
    QObject::connect(state.playback(), &PlaybackDriver::fileSwitched,
                     [&switched](const QString &) { ++switched; });

    const QString path =
        QStringLiteral("/home/z/my-project/e2e_umrec/umrec/2026-11-19/09h.umrec");
    QString err;
    if (!state.playback()->openSync(path, &err)) {
        printf("open FAIL: %s\n", qPrintable(err));
        return 1;
    }
    const quint64 mn = state.playback()->minTime();
    const quint64 dur = state.playback()->duration();
    printf("файл: %lld мс записи, min…max = %lld…%lld\n",
           (long long)dur, (long long)mn,
           (long long)state.playback()->maxTime());

    // 10 seek по файлу (вперёд/назад попеременно), как при drag
    double total = 0;
    int worst = 0;
    for (int i = 0; i < 10; ++i) {
        const quint64 t = mn + quint64(dur) * quint64((i % 2) ? 9 : 2) / 10;
        const qint64 t0 = QDateTime::currentMSecsSinceEpoch();
        state.playback()->seekTo(t);
        const int ms = int(QDateTime::currentMSecsSinceEpoch() - t0);
        total += ms;
        if (ms > worst) worst = ms;
        printf("seek %2d → %+lld мс от начала: %d мс\n",
               i + 1, (long long)(t - mn), ms);
    }
    printf("средний seek: %.1f мс, худший: %d мс, fileSwitched: %d\n",
           total / 10.0, worst, switched);
    const bool ok = worst < 500 && switched == 0;
    printf("%s\n", ok ? "SEEK PERF: OK" : "SEEK PERF: FAIL");
    return ok ? 0 : 1;
}
