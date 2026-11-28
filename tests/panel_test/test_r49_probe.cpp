// Раунд 49 — три замечания оператора:
//  П1: клик по ползунку архива во время переключения — зависание
//      окна + спам «УТР N: связь восстановлена (архив)» в журнале.
//      Проверяем: (а) seek НАЗАД (.umrec) не порождает ложных
//      «восстановлений» — кэш активности приводится к отображению
//      (rebaseAliveToDisplayed после прогона); (б) прогон seek
//      тихий: utrChanged не летит на каждую запись прогона;
//  П2: диагностика линии ВОЛС всегда красная при живых hsr.laneid.
//      Проверяем: порты с НЕ ЗАВЕДЁННЫМИ lane-часами (UDP-приём без
//      тега, воспроизведение .umrec — формат lane не хранит) НЕ
//      считаются мёртвыми; линии не красные;
//  П3: упрощенная мнемосхема — легенда накладывается на блок АРМ-ШН.
//      Проверяем: прямоугольник легенды не пересекает колонну АРМ.
#include <QApplication>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
#include <QObject>
#include <QPen>
#include <QTemporaryDir>
#include <cstdio>

#include "AppState.h"
#include "SchemeConfig.h"
#include "SchemeView.h"
#include "TelemetryTypes.h"
#include "Theme.h"
#include "UdpTelemetry.h"
#include "Umrec.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-62s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

// --- udiag-сообщения (как в r47_probe; CRC-32 настоящий) ---
static quint32 crc32buf(const char *d, int n)
{
    static quint32 table[256];
    static bool init = false;
    if (!init) {
        for (quint32 k = 0; k < 256; ++k) {
            quint32 c = k;
            for (int b = 0; b < 8; ++b)
                c = (c >> 1) ^ ((c & 1u) ? 0xEDB88320u : 0u);
            table[k] = c;
        }
        init = true;
    }
    quint32 crc = 0xFFFFFFFFu;
    const quint8 *p = reinterpret_cast<const quint8 *>(d);
    for (int i = 0; i < n; ++i)
        crc = table[(crc ^ p[i]) & 0xFFu] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

static QByteArray synthSchemaBody(quint32 *hashOut)
{
    QByteArray body;
    body.append(char(0));
    body.append(char(1)); body.append(char(0));
    const char *fn = "ADC_A";
    body.append(char(5)); body.append(fn, 5);
    body.append(char(0));
    body.append(char(0)); body.append(char(0));
    body.append(char(16)); body.append(char(0));
    body.append(char(0));
    body.append(char(1));
    body.append(char(0));
    const char *rn = "K_OK";
    body.append(char(4)); body.append(rn, 4);
    body.append(char(2)); body.append(char(0));
    body.append(char(1)); body.append(char(0));
    body.append(char(0)); body.append(char(0));
    if (hashOut)
        *hashOut = crc32buf(body.constData(), body.size());
    return body;
}

static QByteArray schemaMsg(const QByteArray &body, quint32 hash)
{
    QByteArray out;
    out.append(char(0xD5)); out.append(char(0xB7));
    out.append(char(2)); out.append(char(0));
    for (int i = 0; i < 4; ++i)
        out.append(char((hash >> (8 * i)) & 0xFF));
    out.append(char(6 & 0xFF)); out.append(char(0));
    out.append(char(1 & 0xFF)); out.append(char(0));
    for (int i = 0; i < 8; ++i)
        out.append(char(0));
    out.append(char(0)); out.append(char(1));
    out.append(char(2)); out.append(char('T')); out.append(char('1'));
    out.append(body);
    return out;
}

static QByteArray dataMsg(quint16 source, quint32 seq, quint64 timeUs,
                          quint32 hash, quint16 adc)
{
    QByteArray out;
    out.append(char(0xD5)); out.append(char(0xB7));
    out.append(char(2)); out.append(char(1));
    for (int i = 0; i < 4; ++i)
        out.append(char((hash >> (8 * i)) & 0xFF));
    out.append(char(source & 0xFF)); out.append(char(source >> 8));
    out.append(char(seq & 0xFF)); out.append(char(seq >> 8));
    for (int i = 0; i < 8; ++i)
        out.append(char((timeUs >> (8 * i)) & 0xFF));
    out.append(char(0)); out.append(char(2)); out.append(char(0));
    out.append(char(adc & 0xFF)); out.append(char(adc >> 8));
    return out;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-r49"));
    Theme::setLight(false);
    const SchemeConfig cfg = SchemeConfig::defaultScheme();

    // ===== П2: порты без lane-данных НЕ мёртвые =====
    {
        AppState state;
        state.setScheme(cfg);
        // УТР жив, lane-часы НЕ заведены — как при UDP-приёме без
        // HSR-тега и в .umrec (формат lane не хранит)
        utr::UtrData d;
        d.module = 4;
        d.lastUpdateMs = state.nowMs();
        d.laneAliveMs[0] = 0;
        d.laneAliveMs[1] = 0;
        state.applyArchived(d, state.nowMs());
        check("П2: lane-часы не заведены — порт 1 жив (не «мёртв»)",
              state.isLaneAlive(state.utr(4), 0));
        check("П2: lane-часы не заведены — порт 2 жив (не «мёртв»)",
              state.isLaneAlive(state.utr(4), 1));

        SchemeView view;
        view.rebuild(cfg, &state);
        bool anyRed = false;
        for (QGraphicsItem *it : view.scene()->items())
            if (auto *pi = dynamic_cast<QGraphicsPathItem *>(it))
                if (pi->pen().widthF() >= 2.5
                    && pi->pen().color() == Theme::Err)
                    anyRed = true;
        check("П2: без lane-данных НИ ОДНА линия ВОЛС не красная",
              !anyRed);

        // контраст: часы ЗАВЕДЕНЫ и просрочены → порт мёртв
        utr::UtrData d2;
        d2.module = 4;
        d2.lastUpdateMs = state.nowMs();
        d2.laneAliveMs[0] = state.nowMs() - 600000;
        d2.laneAliveMs[1] = state.nowMs();
        state.applyArchived(d2, state.nowMs());
        check("П2: часы заведены и просрочены — порт мёртв",
              !state.isLaneAlive(state.utr(4), 0));
        check("П2: applyArchived переносит записанные часы (кламп)",
              state.utr(4).laneAliveMs[0] == qMin(d2.laneAliveMs[0],
                                                  state.nowMs()));
    }

    // ===== П1: seek-назад .umrec без спама «восстановлена» =====
    {
        AppState state;
        state.setScheme(cfg);
        UdpTelemetry udp;
        state.playback()->setUdpTelemetry(&udp);
        QObject::connect(&udp, &UdpTelemetry::batchReady,
                         &state, &AppState::applyLiveBatch);

        QTemporaryDir dir;
        quint32 hash = 0;
        const QByteArray body = synthSchemaBody(&hash);
        const QString path = dir.filePath(QStringLiteral("r49.umrec"));
        {
            UmrecWriter w;
            w.start(path, 1000000);
            w.writeDatagram(schemaMsg(body, hash),
                            0x0AFA0007, 30000, 12345, 1000000);
            // плотный поток данных модуля 7 (источник 6)
            for (int i = 0; i < 60; ++i)
                w.writeDatagram(dataMsg(6, quint16(2 + i),
                                        quint64(1000 + i) * 1000, hash,
                                        quint16(100 + i)),
                                0x0AFA0007, 30000, 12345,
                                1000000 + qint64(i) * 100000);
            w.stop();
        }
        int restores = 0;
        QObject::connect(&state, &AppState::archiveEventMessage,
            [&restores](const QString &m) {
                if (m.contains(QStringLiteral("восстановлена")))
                    ++restores;
            });
        QString err;
        check("П1: файл .umrec открыт",
              state.playback()->openSync(path, &err));
        state.playback()->play();
        // вперёд до конца, затем несколько раз НАЗАД — прежде каждый
        // rewind очищал кэш активности и первый тик рапортовал
        // «связь восстановлена (архив)» по всем модулям
        state.playback()->seekTo(state.playback()->maxTime());
        state.playback()->seekTo(state.playback()->minTime());
        state.playback()->seekTo(state.playback()->maxTime());
        state.playback()->seekTo(state.playback()->minTime() + 2000);
        app.processEvents();
        check("П1: seek назад ×3 — «связь восстановлена» НЕТ (0)",
              restores == 0);

        // тихий прогон: utrChanged не летит на каждую датаграмму —
        // считаем вызовы onUtrChanged через схему
        state.setScheme(cfg);   // пересборка не нужна — считаем сигнал
        int utrSignals = 0;
        QObject::connect(&state, &AppState::utrChanged,
            [&utrSignals](int) { ++utrSignals; });
        // откат к началу: прогон 60 датаграмм, затем ПАЧКА — сигнал
        // только по модулям зеркала (модуль 7 один), не по записи
        state.playback()->seekTo(state.playback()->minTime());
        app.processEvents();
        check("П1: тихий прогон seek — utrChanged пачкой, не лавиной "
              "(≤ 12 на модуль)",
              utrSignals <= 12);
        state.playback()->pause();
    }

    // ===== П3: легенда не пересекает колонну АРМ-ШН =====
    {
        AppState state;
        state.setScheme(cfg);
        SchemeView view;
        view.setViewKind(SchemeView::ViewKind::Connections);
        view.rebuild(state.scheme(), &state);
        // Легенда: rect с подсказкой «Легенда обозначений»
        QGraphicsRectItem *legend = nullptr;
        for (QGraphicsItem *it : view.scene()->items())
            if (auto *ri = dynamic_cast<QGraphicsRectItem *>(it))
                if (ri->toolTip().contains(QStringLiteral(
                        "Легенда обозначений")))
                    legend = ri;
        check("П3: легенда найдена", legend != nullptr);
        // Колонна АРМ: три блока; ищем блок «АРМ-ШН» (подсказка/текст)
        QGraphicsRectItem *arm = nullptr;
        for (QGraphicsItem *it : view.scene()->items())
            if (auto *ri = dynamic_cast<QGraphicsRectItem *>(it))
                if (ri->toolTip().contains(QStringLiteral("АРМ-ШН")))
                    arm = ri;
        check("П3: блок колонны АРМ-ШН найден", arm != nullptr);
        if (legend && arm) {
            const QRectF lr = legend->mapRectToScene(
                legend->boundingRect());
            const QRectF ar = arm->mapRectToScene(arm->boundingRect());
            check("П3: легенда НЕ пересекает колонну АРМ-ШН",
                  !lr.intersects(ar));
            // и легенда ниже колонны (не слева/справа внахлёст)
            check("П3: легенда ниже колонны АРМ",
                  lr.top() >= ar.bottom() - 1.0);
        }
    }

    if (fails == 0) {
        printf("R49-PROBE: OK\n");
        return 0;
    }
    printf("R49-PROBE: FAILED (%d)\n", fails);
    return 1;
}
