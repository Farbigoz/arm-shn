// Автотест интеграции с unimon::engine (Раунд 35): unimon подключён
// вендорной копией в third_party/unimon («сабмодулем целиком»,
// docs/library.md «Подключение»), собираются библиотеки
// unimon::proto/core/io/engine. Проверки на УРОВНЕ БИБЛИОТЕК:
//  1) UmrecWriter АРМ-ШН пишет файл, который читается
//     loadCaptureFile() из unimon::io — реестр строится (устройства,
//     группы, сигналы), CaptureFileInfo заполнен (датаграммы,
//     длительность, не повреждён);
//  2) Метки: MarkStore unimon (core/marks.cpp) читает .marks.json,
//     написанный UmrecMarks АРМ-ШН, — автор «host» распознаётся
//     как MarkAuthor::Host (взаимная совместимость v1.0.2);
//  3) schemaBound: конвейер Ingest излучает привязку схемы при
//     чтении файла с known-schemas.
#include "Umrec.h"
#include "UmrecMarks.h"

// unimon подключён «сабмодулем»: заголовки с префиксом (library.md)
#include "unimon/core/ingest.h"
#include "unimon/core/marks.h"
#include "unimon/core/registry.h"
#include "unimon/io/recorder.h"
#include "unimon/proto/udiagrx.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QTemporaryDir>

#include <cstdio>

static int g_failed = 0;
static void check(const char *what, bool ok)
{
    printf("  %-56s %s\n", what, ok ? "OK" : "FAIL");
    if (!ok) ++g_failed;
}

// Схема «UTR 7/A»: 1 запись K_OK (2 байта) с полем ADC_A (uint16).
// Хеш — эталонным udiagrx::crc32 (из unimon::proto).
static QByteArray synthSchemaBody(quint32 *hashOut)
{
    QByteArray body;
    body.append(char(0));                       // перечислений: 0
    body.append(char(1)); body.append(char(0));// полей: 1
    const char *fn = "ADC_A";
    body.append(char(5)); body.append(fn, 5);   // имя поля
    body.append(char(0));                       // тип uint
    body.append(char(0)); body.append(char(0)); // бит-смещение 0
    body.append(char(16)); body.append(char(0));// ширина 16
    body.append(char(0));                      // атрибутов 0
    body.append(char(1));                       // записей: 1
    body.append(char(0));                       // rec_id 0
    const char *rn = "K_OK";
    body.append(char(4)); body.append(rn, 4);  // имя записи
    body.append(char(2)); body.append(char(0)); // размер 2
    body.append(char(1)); body.append(char(0)); // 1 поле
    body.append(char(0)); body.append(char(0)); // поле №0
    if (hashOut)
        *hashOut = udiagrx::crc32(
            reinterpret_cast<const uint8_t *>(body.constData()), body.size());
    return body;
}

static QByteArray synthDataMsg(quint16 source, quint32 seq, quint64 timeUs,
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
    // запись K_OK: rec_id 0, длина 2, adcA
    out.append(char(0)); out.append(char(2)); out.append(char(0));
    out.append(char(adc & 0xFF)); out.append(char(adc >> 8));
    return out;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    QTemporaryDir dir;
    check("временный каталог создан", dir.isValid());

    // --- 1) Файл АРМ-ШН -> loadCaptureFile() unimon::io -------------------
    const QString capPath = dir.filePath(QStringLiteral("host.umrec"));
    quint32 hash = 0;
    {
        const QByteArray body = synthSchemaBody(&hash);
        // полное сообщение схемы: заголовок + имя + тело
        QByteArray schemaMsg;
        schemaMsg.append(char(0xD5)); schemaMsg.append(char(0xB7));
        schemaMsg.append(char(2)); schemaMsg.append(char(0));
        for (int i = 0; i < 4; ++i)
            schemaMsg.append(char((hash >> (8 * i)) & 0xFF));
        schemaMsg.append(char(7 & 0xFF)); schemaMsg.append(char(0));
        schemaMsg.append(char(1 & 0xFF)); schemaMsg.append(char(0));  // SEQ 1
        for (int i = 0; i < 8; ++i)
            schemaMsg.append(char(0));
        schemaMsg.append(char(0)); schemaMsg.append(char(1));
        schemaMsg.append(char(2)); schemaMsg.append('T'); schemaMsg.append('1');
        schemaMsg.append(body);

        UmrecWriter w;
        check("UmrecWriter открыл файл", w.start(capPath, 1000000));
        // Схема ИЗ ПОТОКА (как рассылает прошивка: та же адресация, что
        // у данных) + две записи данных. Известная схема ("<schema>",
        // адресация нулевая) здесь не годится: ключ потока в конвейере
        // unimon = (srcIp << 16)|source, у known-схемы srcIp=0 — это
        // ДРУГОЙ поток; в реальном захвате АРМ-ШН known-схема лишь
        // дублирует схему, которую устройство шлёт само (round-trip
        // известной схемы покрыт umrec_test).
        w.writeDatagram(schemaMsg, 0x0AFA0007, 30000, 12345, 1000000);
        w.writeDatagram(synthDataMsg(7, 2, 1000000, hash, 100),
                        0x0AFA0007, 30000, 12345, 1100000);
        w.writeDatagram(synthDataMsg(7, 3, 1500000, hash, 200),
                        0x0AFA0007, 30000, 12345, 1600000);
        w.stop();
    }

    {
        um::Registry registry;
        um::Ingest ingest(&registry);
        int boundSignals = -1;
        QObject::connect(&ingest, &um::Ingest::schemaBound,
                         [&boundSignals](int, const QVector<int> &ids) {
                             boundSignals = ids.size();
                         });

        um::CaptureFileInfo info;
        QString err;
        check("loadCaptureFile() unimon читает файл АРМ-ШН",
              um::loadCaptureFile(capPath, &registry, &ingest, &info, &err));
        if (!err.isEmpty())
            printf("    (%s)\n", qPrintable(err));

        check("устройств в реестре: 1 (UTR/T1)", registry.deviceCount() == 1);
        check("группы устройства созданы (K_OK)", registry.groupCount() >= 1);
        check("сигналы созданы (ADC_A)", registry.signalCount() >= 1);
        check("schemaBound излучён при известной схеме",
              boundSignals == registry.signalCount());
        check("путь сигнала — устройство/группа/поле",
              registry.findSignal(QStringLiteral("T1/K_OK/ADC_A")) >= 0);
        check("CaptureFileInfo: 3 датаграммы", info.datagrams == 3);
        check("CaptureFileInfo: длительность > 0 (600 мс)",
              info.durationUs > 500000);
        check("CaptureFileInfo: файл не повреждён", !info.damaged);
        check("CaptureFileInfo: начало по календарю ПК",
              info.startWallMs > 1600000000000LL);
        check("статистика устройства: пакеты приняты",
              registry.device(0).stats.packets >= 2);
    }

    // --- 2) Метки АРМ-ШН -> MarkStore unimon ------------------------------
    {
        UmrecMarkStore armMarks;
        UmrecMark m;
        m.startUs = 4360123000;
        m.text = QStringLiteral("перезапуск УТР 7");
        m.author = UmrecMarkAuthor::Host;
        armMarks.add(m);
        armMarks.setNote(QStringLiteral("АРМ-ШН: захват телеметрии УТР"));
        check("UmrecMarks сохранил файл меток",
              armMarks.save(um::MarkStore::markFileFor(capPath)));

        // Читает НАСТОЯЩИЙ MarkStore unimon (core/marks.cpp v1.0.2)
        um::MarkStore unimonMarks;
        QString err;
        check("MarkStore unimon загрузил файл меток АРМ-ШН",
              unimonMarks.load(um::MarkStore::markFileFor(capPath), &err));
        check("метка прочитана (1)", unimonMarks.marks().size() == 1);
        const um::Mark *mk = unimonMarks.find(1);
        check("автор «host» распознан как MarkAuthor::Host",
              mk && mk->author == um::MarkAuthor::Host);
        check("текст метки совпал",
              mk && mk->text == QStringLiteral("перезапуск УТР 7"));
        check("note (описание) прочитан unimon",
              unimonMarks.note()
              == QStringLiteral("АРМ-ШН: захват телеметрии УТР"));
    }

    if (g_failed == 0) {
        printf("UMREC ENGINE (unimon::io/core через third_party): OK\n");
        return 0;
    }
    printf("UMREC ENGINE: FAILED (%d)\n", g_failed);
    return 1;
}
