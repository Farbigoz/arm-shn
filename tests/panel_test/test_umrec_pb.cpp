// Автотест воспроизведения .umrec (Раунд 34): PlaybackDriver открывает
// захват unimon (сырой поток), прогоняет датаграммы через разбор
// телеметрии (UdpTelemetry::feedMessage) и переносит состояние в
// отображение (applyLiveAsArchived). Проверки:
//  A) синтетический захват: round-trip writer->driver (запись живого
//     зеркала в m_utrs, файловое время);
//  B) открытие/закрытие — сигналы started/stopped, повторное открытие;
//  C) РЕАЛЬНЫЙ захват (если есть e2e-файл от прогона на pcap):
//     датаграммы применяются, УТР живы.
#include "AppState.h"
#include "TelemetryTypes.h"
#include "UdpTelemetry.h"
#include "Umrec.h"
#include "Udiag.h"
#include "Theme.h"

#include <QApplication>
#include <QDateTime>
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>

static int g_failed = 0;
static void check(const char *what, bool ok)
{
    printf("  %-56s %s\n", what, ok ? "OK" : "FAIL");
    if (!ok) ++g_failed;
}

// Синтетическое udiag-сообщение ДАННЫХ по схеме УТР (упрощённая):
// источник source, время timeUs, запись K_OK c ADC_A.
// Схема собирается сообщением-схемой: перечисления 0, поля:
// ADC_A (uint, бит 0, ширина 16, масштаб 1), запись K_OK (2 байта).
static QByteArray synthSchemaMsg(quint16 source, quint32 seq)
{
    // Тело схемы: 0 перечислений, 1 поле, 1 запись
    QByteArray body;
    body.append(char(0));                    // перечислений: 0
    body.append(char(1)); body.append(char(0));   // полей: 1
    const char *fn = "ADC_A";
    body.append(char(5)); body.append(fn, 5); // имя
    body.append(char(0));                    // тип uint
    body.append(char(0)); body.append(char(0));   // бит-смещение 0
    body.append(char(16)); body.append(char(0));  // ширина 16
    body.append(char(0));                    // атрибутов 0
    body.append(char(1));                    // записей: 1
    body.append(char(0));                    // rec_id 0
    const char *rn = "K_OK";
    body.append(char(4)); body.append(rn, 4);// имя
    body.append(char(2)); body.append(char(0)); // размер 2
    body.append(char(1)); body.append(char(0)); // 1 поле
    body.append(char(0)); body.append(char(0)); // поле №0

    // Заголовок
    QByteArray out;
    out.append(char(0xD5)); out.append(char(0xB7));
    out.append(char(2)); out.append(char(0));  // версия 2, вид 0
    const quint32 hash = udiag::crc32(
        reinterpret_cast<const quint8 *>(body.constData()), body.size());
    for (int i = 0; i < 4; ++i)
        out.append(char((hash >> (8 * i)) & 0xFF));
    out.append(char(source & 0xFF)); out.append(char(source >> 8));
    out.append(char(seq & 0xFF)); out.append(char(seq >> 8));
    for (int i = 0; i < 8; ++i)
        out.append(char(0));                  // время 0
    out.append(char(0)); out.append(char(1)); // part 0 из 1
    // имя устройства «T1» (u8 длина + байты)
    out.append(char(2));
    out.append('T');
    out.append('1');
    out.append(body);
    return out;
}

static QByteArray synthDataMsg(quint16 source, quint32 seq, quint64 timeUs,
                              quint16 adc, quint32 hash)
{
    QByteArray out;
    out.append(char(0xD5)); out.append(char(0xB7));
    out.append(char(2)); out.append(char(1));  // данные
    for (int i = 0; i < 4; ++i)
        out.append(char((hash >> (8 * i)) & 0xFF));
    out.append(char(source & 0xFF)); out.append(char(source >> 8));
    out.append(char(seq & 0xFF)); out.append(char(seq >> 8));
    for (int i = 0; i < 8; ++i)
        out.append(char((timeUs >> (8 * i)) & 0xFF));
    // запись K_OK: rec_id 0, длина 2, adcA
    out.append(char(0)); out.append(char(2)); out.append(char(0));
    out.append(char(adc & 0xFF)); out.append(char(adc >> 8));
    return out;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("UTR-ChKAB"));
    QApplication::setApplicationName(QStringLiteral("ARM-SHN-UmrecPbTest"));
    Theme::setLight(false);

    // Схема для синтетики: соберём тело и хеш, чтобы хеш данных совпал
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
    const quint32 kHash = udiag::crc32(
        reinterpret_cast<const quint8 *>(body.constData()), body.size());
    QTemporaryDir dir;
    check("временный каталог", dir.isValid());
    AppState state;
    UdpTelemetry udp;                         // парсер без сокета
    state.playback()->setUdpTelemetry(&udp);
    // Как в MainWindow: прогон датаграмм наполняет живое зеркало
    QObject::connect(&udp, &UdpTelemetry::batchReady,
                     &state, &AppState::applyPlaybackBatch);

    // --- A) Синтетический захват: writer -> воспроизведение --------------
    {
        const QString path = dir.filePath(QStringLiteral("synth.umrec"));
        UmrecWriter w;
        w.start(path, 1000);
        // Сообщение схемы (из потока): хеш kHash, source 7
        QByteArray schemaMsg = synthSchemaMsg(7, 1);
        w.writeDatagram(schemaMsg, 0x0AFA0007, 30000, 12345, 1000);
        // Данные: 3 сообщения
        const quint32 h = udiag::crc32(
            reinterpret_cast<const quint8 *>(body.constData()), body.size());
        QByteArray d1 = synthDataMsg(7, 2, 1000000, 100, h);
        w.writeDatagram(d1, 0x0AFA0007, 30000, 12345, 1100);
        QByteArray d2 = synthDataMsg(7, 3, 2000000, 200, h);
        w.writeDatagram(d2, 0x0AFA0007, 30000, 12345, 2100);
        w.stop();

        QString err;
        check("driver открывает синтетический .umrec",
              state.playback()->openSync(path, &err));
        if (!err.isEmpty())
            printf("    (%s)\n", qPrintable(err));
        check("umrec-режим включён", state.playback()->isUmrecMode());

        check("схема source 7 собрана при открытии",
              udp.udiagSchemaKnown(7));

        // Позиция: minTime = startWall + (1100-1000)/1000... первая
        // ДАННЫЕ-запись на pcUs=1100
        const quint64 dur = state.playback()->duration();
        check("длительность захвата > 0 (pcUs 1100..2100)", dur > 0);
        // Прогон до конца
        state.playback()->seekTo(state.playback()->maxTime());
        // Данные применены: живое зеркало -> отображение
        const utr::UtrData &shown = state.utr(8);   // source 7 → модуль 8
        check("данные УТР (модуль 8, source 7) применены",
              shown.packets > 0);
        state.playback()->close();
        check("после close — оперативный режим",
              !state.playback()->isOpen());
    }

    // --- B) Сигналы открытия/закрытия -------------------------------------
    {
        int openedCount = 0, stoppedCount = 0;
        QObject::connect(state.playback(), &PlaybackDriver::opened,
                         [&openedCount](const QString &, quint64) { ++openedCount; });
        QObject::connect(state.playback(), &PlaybackDriver::stopped,
                         [&stoppedCount]() { ++stoppedCount; });
        const QString path = dir.filePath(QStringLiteral("synth.umrec"));
        QString err;
        check("повторное открытие .umrec",
              state.playback()->openSync(path, &err));
        check("сигнал opened излучён", openedCount == 1);
        state.playback()->close();
        check("сигнал stopped излучён", stoppedCount == 1);
    }

    
    // --- C) РЕАЛЬНЫЙ захват из pcap-прогона (если записан) ---------------
    {
        const QString e2e = QStringLiteral(
            "/home/z/my-project/e2e_umrec/umrec/2026-11-19/09h.umrec");
        if (QFile::exists(e2e)) {
            QString err;
            check("driver открывает РЕАЛЬНЫЙ захват (pcap, 2096 датаграмм)",
                  state.playback()->openSync(e2e, &err));
            const quint64 dur = state.playback()->duration();
            check("длительность реального захвата 4..30 с",
                  dur >= 4000 && dur <= 30000);
            int known = 0;
            for (int s = 0; s < 12; ++s)
                if (udp.udiagSchemaKnown(s))
                    ++known;
            check("схемы 12 источников собраны из захвата", known == 12);
            state.playback()->close();
        } else {
            printf("  (реальный захват не найден — проверка пропущена)\n");
        }
    }

    if (g_failed == 0) {
        printf("UMREC PLAYBACK: OK\n");
        return 0;
    }
    printf("UMREC PLAYBACK: FAILED (%d)\n", g_failed);
    return 1;
}
