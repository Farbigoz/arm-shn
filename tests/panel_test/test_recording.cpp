// Автотест непрерывной записи при воспроизведении архива (п.3):
//   1) запись архива ведётся, пока приложение запущено, — в том числе
//      во время воспроизведения другого файла архива;
//   2) во время воспроизведения отображение управляется архивом,
//      а живые данные продолжают записываться;
//   3) после закрытия архива отображение возвращается к живым данным;
//   4) события живых данных (TTL) поступают в основной журнал и во
//      время воспроизведения.

#include "AppState.h"
#include "TelemetryTypes.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPushButton>
#include <QSlider>
#include <QTimer>

#include <cstdio>
#include <cstdlib>

// Простой счётчик событий (QSignalSpy требует Qt Test; чтобы не тянуть
// отдельный модуль, считаем через подключение к сигналу)
static int g_liveEvents = 0;

static TelemetryBatch makeBatch(int module, int seq, int adc)
{
    TelemetryBatch b;
    TelemetryBatch::UdiagLine l;
    l.module = module;
    l.chIdx = utr::ChKOk;
    l.msgSeq = seq;
    l.data.devTime = quint32(seq * 50);
    l.data.state = 3;
    l.data.adcA = adc;
    l.data.adcB = adc / 2;
    l.data.hasAdc = true;
    b.lines.append(l);
    return b;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    if (app.arguments().size() < 2) {
        qWarning("usage: recording_test <archive-root>");
        return 2;
    }
    const QString root = app.arguments().at(1);

    bool ok = true;
    AppState state;
    state.setScheme(SchemeConfig::defaultScheme());
    state.setArchiveRoot(root);

    // --- Живые данные до воспроизведения (seq 1..50) ---------------------
    QObject::connect(&state, &AppState::eventMessage,
                     []() { ++g_liveEvents; });
    for (int i = 1; i <= 50; ++i) {
        state.applyLiveBatch(makeBatch(2, i, 100 + i));
        app.processEvents();
    }
    if (!state.hasUtr(2)) { qWarning("ОШИБКА: живые данные не приняты"); return 3; }

    // --- Запись + воспроизведение ---------------------------------------
    state.setRecording(true);
    if (!state.isRecording()) { qWarning("ОШИБКА: запись не начата"); return 4; }
    for (int i = 51; i <= 80; ++i) {
        state.applyLiveBatch(makeBatch(2, i, 100 + i));
        app.processEvents();
    }
    const QString archFile = state.currentArchiveFile();
    if (archFile.isEmpty()) { qWarning("ОШИБКА: файл архива не создан"); return 5; }
    const qint64 sizeBefore = QFileInfo(archFile).size();

    // Открыть на воспроизведение только что записанный файл
    QString err;
    auto *pb = state.playback();
    if (!pb->openSync(archFile, &err)) {
        qWarning("ОШИБКА: архив не открыт: %s", qPrintable(err));
        return 6;
    }
    pb->setSpeed(5.0);
    pb->play();

    // Отображение — архивные данные (полный снимок применён при открытии);
    // записываемая позиция архива соответствует записанным seq ≤ 80
    if (!state.isPlaybackMode()) {
        qWarning("ОШИБКА: режим воспроизведения не активен");
        ok = false;
    }

    // --- Живые данные ВО ВРЕМЯ воспроизведения ---------------------------
    const int seqStart = state.utr(2).ch[utr::ChKOk].seq;
    for (int i = 81; i <= 140; ++i) {
        state.applyLiveBatch(makeBatch(2, i, 100 + i));
        app.processEvents();
    }
    const int seqDuring = state.utr(2).ch[utr::ChKOk].seq;
    if (seqDuring > 80) {
        qWarning("ОШИБКА: живые данные попали в отображение во время "
                 "воспроизведения (seq %d > 80)", seqDuring);
        ok = false;
    } else {
        qInfo("отображение при воспроизведении — архивные данные (seq %d)", seqDuring);
    }
    if (!state.isRecording()) {
        qWarning("ОШИБКА: запись остановлена при воспроизведении");
        ok = false;
    } else {
        qInfo("запись продолжается при воспроизведении: да");
    }
    const qint64 sizeAfter = QFileInfo(archFile).size();
    if (sizeAfter <= sizeBefore) {
        qWarning("ОШИБКА: файл архива не растёт при воспроизведении "
                 "(%lld → %lld)", (long long)sizeBefore, (long long)sizeAfter);
        ok = false;
    } else {
        qInfo("файл архива растёт при воспроизведении: %lld → %lld байт",
              (long long)sizeBefore, (long long)sizeAfter);
    }
    // События живых данных продолжают поступать (журнал непрерывен)
    if (g_liveEvents == 0) {
        qWarning("ОШИБКА: живые события не поступали");
        ok = false;
    }
    Q_UNUSED(seqStart);

    // Пусть немного проиграет
    QTimer::singleShot(3000, &app, [&]() {
        // --- Закрытие: возврат к живым данным ----------------------------
        pb->close();
        app.processEvents();
        if (state.isPlaybackMode()) {
            qWarning("ОШИБКА: режим воспроизведения не закрыт");
            ok = false;
        }
        const int seqAfter = state.utr(2).ch[utr::ChKOk].seq;
        if (seqAfter < 140) {
            qWarning("ОШИБКА: живые данные не восстановлены после закрытия "
                     "архива (seq %d, ожидалось 140)", seqAfter);
            ok = false;
        } else {
            qInfo("после закрытия архива отображение вернулось к живым "
                  "данным (seq %d)", seqAfter);
        }
        if (!state.isRecording()) {
            qWarning("ОШИБКА: запись остановлена после закрытия архива");
            ok = false;
        }
        state.setRecording(false);
        printf(ok ? "RECORDING TEST: OK\n" : "RECORDING TEST: FAILED\n");
        app.exit(ok ? 0 : 1);
    });

    const int rc = app.exec();
    return rc;
}
