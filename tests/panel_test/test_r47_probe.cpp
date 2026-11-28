// Раунд 47 — четыре замечания оператора:
//  П1: клик/перетаскивание ползунка архива — быстрый переход без спама
//      «Файл архива переключён»: .umrec-seek больше НЕ переоткрывает файл
//      (тихий rewind назад / инкрементально вперёд), fileSwitched излуча-
//      ется только при смене ФАЙЛА; при seek не излучаются started/
//      stopped (журнал и панель не дёргаются).
//  П2: блок «Схема смены направления»: реле Ж (К/ОК) — ВВЕРХУ, пара
//      Ч/Н (Н/ОН) — под ним.
//  П3: реле Ж читает УТР2 каждой С/У (второй УТР установки), активен
//      при recv_pos_i_lo (STATE 3 или 9).
//  П4: фон ступени тока — из STATE: *_i_hi (5/6/11/12) — большой,
//      *_i_lo (3/4/9/10) — малый, прочее — тока нет.
#include <QApplication>
#include <QBrush>
#include <QGraphicsEllipseItem>
#include <QImage>
#include <QObject>
#include <QPainter>
#include <QTemporaryDir>
#include <cstdio>

#include "AppState.h"
#include "PlaybackPanel.h"
#include "SchemeConfig.h"
#include "SchemeView.h"
#include "TelemetryTypes.h"
#include "Theme.h"
#include "UdpTelemetry.h"
#include "Umrec.h"
#include "UtrItem.h"

static int fails = 0;
static void check(const char *name, bool ok)
{
    printf("  %-62s %s\n", name, ok ? "OK" : "FAIL");
    if (!ok) ++fails;
}

// --- сборка udiag-сообщений (формат прошивки, как в umrec_engine_test) ---
// CRC-32 udiag — настоящий из Udiag.cpp (init 0xFFFFFFFF + финальный
// XOR): самописная упрощённая версия давала неверный хеш, схема
// не собиралась и данные молча пропускались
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

// Схема с одной записью K_OK (для данных К/ОК) — источник crc-хэша
static QByteArray schemaMsg(const QByteArray &body, quint32 hash)
{
    QByteArray out;
    out.append(char(0xD5)); out.append(char(0xB7));
    out.append(char(2)); out.append(char(0));   // схема
    for (int i = 0; i < 4; ++i)
        out.append(char((hash >> (8 * i)) & 0xFF));
    out.append(char(6 & 0xFF)); out.append(char(0));   // source 6 → модуль 7
    out.append(char(1 & 0xFF)); out.append(char(0));   // SEQ 1
    for (int i = 0; i < 8; ++i)
        out.append(char(0));
    out.append(char(0)); out.append(char(1));
    out.append(char(2)); out.append('T'); out.append('1');
    out.append(body);
    return out;
}

static QByteArray synthSchemaBody(quint32 *hashOut)
{
    QByteArray body;
    body.append(char(0));                       // перечислений: 0
    body.append(char(1)); body.append(char(0));// полей: 1
    const char *fn = "ADC_A";
    body.append(char(5)); body.append(fn, 5);
    body.append(char(0));
    body.append(char(0)); body.append(char(0));
    body.append(char(16)); body.append(char(0));
    body.append(char(0));
    body.append(char(1));                       // записей: 1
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

static QByteArray dataMsg(quint16 source, quint32 seq, quint64 timeUs,
                          quint32 hash, quint16 adc)
{
    QByteArray out;
    out.append(char(0xD5)); out.append(char(0xB7));
    out.append(char(2)); out.append(char(1));   // данные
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
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-r47"));
    Theme::setLight(false);

    // ===== П1: .umrec seek — без fileSwitched/started/stopped =====
    {
        AppState state;
        state.setScheme(SchemeConfig::defaultScheme());
        UdpTelemetry udp;
        state.playback()->setUdpTelemetry(&udp);
        QObject::connect(&udp, &UdpTelemetry::batchReady,
                         &state, &AppState::applyPlaybackBatch);

        QTemporaryDir dir;
        quint32 hash = 0;
        const QByteArray body = synthSchemaBody(&hash);
        const QString path = dir.filePath(QStringLiteral("seek.umrec"));
        {
            UmrecWriter w;
            w.start(path, 1000000);
            w.writeDatagram(schemaMsg(body, hash),
                            0x0AFA0007, 30000, 12345, 1000000);
            w.writeDatagram(dataMsg(6, 2, 1000000, hash, 100),
                            0x0AFA0007, 30000, 12345, 1100000);
            w.writeDatagram(dataMsg(6, 3, 1500000, hash, 200),
                            0x0AFA0007, 30000, 12345, 4600000);
            w.writeDatagram(dataMsg(6, 4, 5000000, hash, 300),
                            0x0AFA0007, 30000, 12345, 8100000);
            w.stop();
        }
        int switched = 0, started = 0, stopped = 0;
        QObject::connect(state.playback(), &PlaybackDriver::fileSwitched,
                         [&switched](const QString &) { ++switched; });
        QObject::connect(state.playback(), &PlaybackDriver::started,
                         [&started]() { ++started; });
        QObject::connect(state.playback(), &PlaybackDriver::stopped,
                         [&stopped]() { ++stopped; });

        QString err;
        check("П1: файл .umrec открыт",
              state.playback()->openSync(path, &err));
        check("П1: первое открытие — fileSwitched НЕТ (0)",
              switched == 0);
        state.playback()->play();
        check("П1: play — started (1)", started == 1);

        // перемотка ВПЕРЁД и НАЗАД несколько раз — файл тот же:
        // ни fileSwitched, ни started/stopped
        const quint64 t1 = state.playback()->minTime() + 7000;
        const quint64 t0 = state.playback()->minTime() + 2000;
        state.playback()->seekTo(t1);
        state.playback()->seekTo(t0);          // назад
        state.playback()->seekTo(t1);          // снова вперёд
        state.playback()->seekTo(t0);          // снова назад
        check("П1: 4 seek в том же файле — fileSwitched 0",
              switched == 0);
        check("П1: seek не излучает started/stopped (1/0)",
              started == 1 && stopped == 0);
        check("П1: позиция после seek — задана",
              state.playback()->position() == t0);
        // данные после прогона назад→вперёд снова применены
        // (модуль 7 жив, ADC первой записи = 100)
        const utr::UtrData d7 = state.utr(7);
        check("П1: после seek назад/вперёд данные применены "
              "(УТР 7 жив, ADC 100)",
              state.isAlive(d7) && d7.ch[utr::ChKOk].hasAdc
              && d7.ch[utr::ChKOk].adcA == 100);
        state.playback()->pause();

        // переключение на ДРУГОЙ файл — fileSwitched ровно один
        const QString path2 = dir.filePath(QStringLiteral("seek2.umrec"));
        {
            UmrecWriter w;
            w.start(path2, 1000000);
            w.writeDatagram(schemaMsg(body, hash),
                            0x0AFA0007, 30000, 12345, 1000000);
            w.writeDatagram(dataMsg(6, 2, 1000000, hash, 111),
                            0x0AFA0007, 30000, 12345, 1100000);
            w.stop();
        }
        check("П1: второй файл открыт",
              state.playback()->openSync(path2, &err));
        check("П1: смена файла — fileSwitched 1", switched == 1);
    }

    // ===== П2+П3: порядок реле и источник Ж =====
    {
        AppState state;
        state.setScheme(SchemeConfig::defaultScheme());
        SchemeView view;
        view.rebuild(state.scheme(), &state);
        const auto &rl = view.relayLamps();
        check("П2: тройка — Ж, Ч, Н (Ж первый)",
              rl.size() >= 3
              && rl[0].txt->text() == QStringLiteral("Ж")
              && rl[1].txt->text() == QStringLiteral("Ч")
              && rl[2].txt->text() == QStringLiteral("Н"));
        // геометрия: Ж (индекс 0) выше пары Ч/Н. Позиция лампы —
        // в rect() (элемент создан с parent=box, pos() всегда 0)
        check("П2: реле Ж — ВЫШЕ пары Ч/Н (по y)",
              rl[0].lamp->rect().y() < rl[1].lamp->rect().y()
              && rl[0].lamp->rect().y() < rl[2].lamp->rect().y());
        check("П3: Ж читает УТР2 (адрес 3), Ч/Н — УТР1 (адрес 2)",
              rl[0].utrModule == 3 && rl[1].utrModule == 2
              && rl[2].utrModule == 2);

        // recv_pos_i_lo на УТР2 С/У №10 (адрес 3) → Ж ЗЕЛЁНЫЙ;
        // тот же state на УТР1 (адрес 2) Ж НЕ зажигает
        utr::UtrData dk;
        dk.module = 3;
        dk.lastUpdateMs = state.nowMs();
        dk.ch[utr::ChKOk].state = 3;     // recv_pos_i_lo
        state.applyArchived(dk, state.nowMs());
        view.forceRelayUpdate();
        check("П3: УТР2 recv_pos_i_lo → Ж ЗЕЛЁНЫЙ",
              rl[0].lamp->brush() == QBrush(Theme::Ok));
        utr::UtrData dk1;
        dk1.module = 2;
        dk1.lastUpdateMs = state.nowMs();
        dk1.ch[utr::ChKOk].state = 3;
        state.applyArchived(dk1, state.nowMs());
        utr::UtrData dk2;
        dk2.module = 3;
        dk2.lastUpdateMs = state.nowMs() - 100000;  // УТР2 замолчал
        dk2.ch[utr::ChKOk].state = 3;
        state.applyArchived(dk2, state.nowMs() - 100000);
        view.forceRelayUpdate();
        check("П3: recv_pos_i_lo только на УТР1 — Ж СЕРЫЙ "
              "(источник — УТР2)",
              rl[0].lamp->brush() == QBrush(Theme::Muted));

        // направление по-прежнему от УТР1: tran → Ч
        utr::UtrData dn;
        dn.module = 2;
        dn.lastUpdateMs = state.nowMs();
        dn.ch[utr::ChNOn].state = 7;     // tran_pos_u
        state.applyArchived(dn, state.nowMs());
        view.forceRelayUpdate();
        check("П2: УТР1 Н/ОН tran → Ч ЖЁЛТЫЙ (как прежде)",
              rl[1].lamp->brush() == QBrush(Theme::Fiber)
              && rl[2].lamp->brush() == QBrush(Theme::Muted));
    }

    // ===== П4: ступень тока из STATE =====
    {
        // Карточка рендерится в QImage; ячейка тока канала К/ОК (первая
        // строка) — третья слева ячейка (направление 32, напряжение 34,
        // затем ток 50). Цвет её фона: CurHi=Brown, CurLo=Info,
        // CurNone=Muted. Проверяем присутствие цвета в строке канала.
        AppState state;
        state.setScheme(SchemeConfig::defaultScheme());
        UtrItem item(2, QStringLiteral("УТР 1"), false);
        struct Case { int st; utr::CurrentLevel want; const char *name; };
        const Case cases[] = {
            { 0,  utr::CurNone, "idle" },
            { 1,  utr::CurNone, "recv_pos_u" },
            { 2,  utr::CurNone, "recv_neg_u" },
            { 3,  utr::CurLo,   "recv_pos_i_lo" },
            { 4,  utr::CurLo,   "recv_neg_i_lo" },
            { 5,  utr::CurHi,   "recv_pos_i_hi" },
            { 6,  utr::CurHi,   "recv_neg_i_hi" },
            { 9,  utr::CurLo,   "tran_pos_i_lo" },
            { 10, utr::CurLo,   "tran_neg_i_lo" },
            { 11, utr::CurHi,   "tran_pos_i_hi" },
            { 12, utr::CurHi,   "tran_neg_i_hi" },
        };
        bool allOk = true;
        for (const Case &c : cases) {
            utr::UtrData d;
            d.module = 2;
            d.lastUpdateMs = state.nowMs();
            d.ch[utr::ChKOk].state = c.st;
            d.ch[utr::ChKOk].hasAdc = true;
            d.ch[utr::ChKOk].adcA = 42;
            state.applyArchived(d, state.nowMs());
            item.setUtrData(state.utr(2), state.isAlive(state.utr(2)),
                            state.settings());
            // boundingRect карточки → QImage через QPainter
            const QRectF br = item.boundingRect();
            QImage img(int(br.width()), int(br.height()),
                       QImage::Format_ARGB32);
            img.fill(Qt::transparent);
            QPainter pt(&img);
            item.paint(&pt, nullptr, nullptr);
            pt.end();
            const QColor want =
                c.want == utr::CurHi ? Theme::Brown
                : c.want == utr::CurLo ? Theme::Info
                : Theme::Muted;
            // ступень — заливка ячейки тока: ищем цвет в верхней
            // строке канала К/ОК (y около 20..62 от начала строки,
            // строка 0 начинается под заголовком ~48)
            bool found = false;
            for (int y = 50; y < img.height() && !found; ++y)
                for (int x = 80; x < img.width() - 8; ++x)
                    if (img.pixelColor(x, y) == want) {
                        found = true;
                        break;
                    }
            if (!found) {
                printf("    П4: state=%d (%s): цвет ступени не найден\n",
                       c.st, c.name);
                allOk = false;
            }
        }
        check("П4: ступень из STATE — i_hi большой, i_lo малый, "
              "прочее — нет (11 состояний)", allOk);
    }

    if (fails == 0) {
        printf("R47-PROBE: OK\n");
        return 0;
    }
    printf("R47-PROBE: FAILED (%d)\n", fails);
    return 1;
}
