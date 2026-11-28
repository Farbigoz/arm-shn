// Автотест .umrec (Раунд 34): формат unimon — запись/чтение АРМ-ШН и
// СОВМЕСТИМОСТЬ с эталоном:
//  1) round-trip UmrecWriter -> UmrecReader (записи, адреса, имена,
//     обрыв хвоста, известные схемы);
//  2) файл, написанный UmrecWriter АРМ-ШН, читается ЭТАЛОННЫМ
//     RecordReader unimon (src/io/recorder.cpp скомпилирован в тест);
//  3) файл, написанный ЭТАЛОННЫМ Recorder unimon, читается UmrecReader
//     АРМ-ШН.
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QTemporaryDir>
#include <QtEndian>
#include <cstdio>
#include <cstring>

#include "Umrec.h"
#include "UdpTelemetry.h"
#include "Udiag.h"

// Эталонная реализация unimon (v1.0.2): recorder.h/cpp скопированы в
// tests/panel_test/unimon_ref/ и компилируются в этот тест напрямую.
#include "unimon/io/recorder.h"

static int g_failed = 0;
static void check(const char *what, bool ok)
{
    printf("  %-56s %s\n", what, ok ? "OK" : "FAIL");
    if (!ok) ++g_failed;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);   // файловые операции — без GUI

    QTemporaryDir dir;
    check("временный каталог создан", dir.isValid());

    // --- 1) Round-trip АРМ-ШН -------------------------------------------
    {
        const QString path = dir.filePath(QStringLiteral("arm.umrec"));
        UmrecWriter w;
        check("writer открывает файл", w.start(path, 500));

        w.writeKnownSchema(QByteArray("\xD5\xB7\x02\x00", 4));
        w.writeDatagram(QByteArray("\xD5\xB7\x02\x01", 4), 0x0AFA0002,
                        30000, 12345, 1000);
        w.writeDatagram(QByteArray(1400, 'z'), 0x0AFA0003, 30000, 12345,
                        2500);
        const quint64 nRec = w.records();
        w.stop();
        check("writer записал 3 записи", nRec == 3);

        UmrecReader r;
        QString err;
        check("reader открывает файл АРМ-ШН", r.open(path, &err));
        check("startMonoUs прочитан", r.info().startMonoUs == 500);
        check("startWallMs правдоподобен",
              r.info().startWallMs > 1600000000000LL);

        UmrecDatagram d;
        check("запись 1 читается", r.next(d));
        check("известная схема: источник <schema>",
              d.knownSchema && d.source == QStringLiteral("<schema>"));
        check("нагрузка схемы совпала",
              d.payload == QByteArray("\xD5\xB7\x02\x00", 4));

        check("запись 2 читается", r.next(d));
        check("время pcUs совпало", d.pcUs == 1000);
        check("источник udp:12345",
              d.source == QStringLiteral("udp:12345"));
        check("адрес/порта совпали",
              d.srcIp == 0x0AFA0002u && d.srcPort == 30000
              && d.dstPort == 12345);
        check("нагрузка совпала",
              d.payload == QByteArray("\xD5\xB7\x02\x01", 4));

        check("запись 3 читается", r.next(d));
        check("большая нагрузка (1400) совпала", d.payload.size() == 1400);
        check("конец файла", !r.next(d) && !r.damaged());
        check("всего 3 датаграммы", r.datagrams() == 3);

        // Оборванный хвост: целые записи читаются, конец отличим
        QFile f(path);
        f.resize(f.size() - 700);
        UmrecReader cut;
        check("обрезанный файл открывается", cut.open(path));
        check("обрезанный: 2 записи читаются",
              cut.next(d) && cut.next(d) && !cut.damaged());
        check("обрезанный: 3-я обрыв", !cut.next(d) && cut.damaged());
    }

    // --- 2) Файл АРМ-ШН -> ЭТАЛОННЫЙ RecordReader unimon -----------------
    {
        const QString path = dir.filePath(QStringLiteral("arm2.umrec"));
        UmrecWriter w;                      // АРМ-ШН
        w.start(path, 500);
        w.writeKnownSchema(QByteArray("\xD5\xB7\x02\x00", 4));
        w.writeDatagram(QByteArray("\xD5\xB7\x02\x01", 4), 0x0AFA0002,
                        30000, 12345, 1000);
        w.writeDatagram(QByteArray(1400, 'z'), 0x0AFA0003, 30000, 12345,
                        2500);
        w.stop();

        um::RecordReader ref;               // ЭТАЛОН unimon
        QString err;
        check("unimon RecordReader открывает файл АРМ-ШН",
              ref.open(path, &err));
        if (!ref.open(path, &err) && !err.isEmpty())
            printf("    (ошибка: %s)\n", qPrintable(err));
        um::Datagram d;
        check("unimon читает запись-схему АРМ-ШН", ref.next(d));
        check("unimon: источник <schema> совпал",
              d.source == QStringLiteral("<schema>"));
        check("unimon: pcUs совпал", d.pcUs == um::TimeUs(0));
        check("unimon читает датаграмму АРМ-ШН", ref.next(d));
        check("unimon: pcUs/адреса/порты совпали",
              d.pcUs == um::TimeUs(1000) && d.srcIp == 0x0AFA0002u
              && d.srcPort == 30000 && d.dstPort == 12345);
        check("unimon читает 3-ю запись", ref.next(d)
              && d.payload.size() == 1400);
        check("unimon: конец файла", !ref.next(d) && !ref.damaged());
    }

    // --- 3) Захват unimon -> UmrecReader АРМ-ШН ---------------------------
    {
        const QString path = dir.filePath(QStringLiteral("unimon.umrec"));
        um::Recorder rec;                   // ЭТАЛОН unimon
        rec.start(path, 500);
        um::Datagram d;
        d.pcUs = 1000;
        d.source = QStringLiteral("udp:12345");
        d.srcIp = 0x0AFA0002;
        d.srcPort = 30000;
        d.dstPort = 12345;
        d.payload = QByteArray("\xD5\xB7\x02\x01", 4);
        rec.write({d});
        d.pcUs = 2000;
        d.source = QStringLiteral("hsr:Карта 1");
        d.payload = QByteArray(1200, 'q');
        rec.write({d});
        rec.stop();

        UmrecReader r;                     // АРМ-ШН
        QString err;
        check("АРМ-ШН открывает захват unimon", r.open(path, &err));
        check("startMonoUs unimon-файла", r.info().startMonoUs == 500);
        UmrecDatagram ad;
        check("запись 1 unimon читается", r.next(ad));
        check("источник/время/адреса совпали",
              ad.pcUs == 1000 && ad.source == QStringLiteral("udp:12345")
              && ad.srcIp == 0x0AFA0002u && ad.dstPort == 12345);
        check("запись 2 unimon читается (кириллица в источнике)",
              r.next(ad) && ad.source == QStringLiteral("hsr:Карта 1")
              && ad.payload.size() == 1200);
        check("конец файла unimon", !r.next(ad) && !r.damaged());
    }

    // --- 4) Схема из РЕАЛЬНОЙ записи (pcap): тело сохраняется --------
    // (регрессия: s.body — для вписывания известных схем в .umrec)
    {
        // Сообщение схемы УТР4 (source 3) из log19.11.2026-9-40.pcapng:
        // заголовок + part=0/parts=1 + имя + кусок тела. Соберём обе
        // части и проверим, что после сборки body непуст и совпадает.
        QFile pcap(QStringLiteral("/home/z/my-project/upload/"
                                   "log19.11.2026-9-40.pcapng"));
        if (pcap.exists()) {
            // ПЕРВАЯ серия сообщений схемы source=3: две части подряд.
            // Читаем pcap простым парсером (в тесте нельзя scapy):
            // формат pcapng — пропускаем до конца; вместо этого берём
            // датаграммы из записанного e2e-файла (если есть) — или
            // пропускаем проверку (файл мог не записаться в CI).
            const QString e2e = QStringLiteral(
                "/home/z/my-project/e2e_umrec/umrec/2026-11-19/09h.umrec");
            if (QFile::exists(e2e)) {
                UmrecReader r;
                if (r.open(e2e)) {
                    UdpTelemetry udp;
                    udp.start(QHostAddress::Any, 0);   // без сокета — но
                    // feedMessage не требует сокета
                    UmrecDatagram d;
                    int fed = 0, schemas = 0;
                    while (r.next(d) && fed < 400) {
                        ++fed;
                        udp.feedMessage(d.payload);
                        if (udp.udiagSchemaKnown(3))
                            ++schemas;
                    }
                    check("реальная схема УТР4 собрана за 400 датаграмм",
                          schemas > 0);
                    check("тело собранной схемы сохранено (s.body)",
                          !udp.schemaOf(3).body.isEmpty());
                    const QByteArray msg = udiag::buildSchemaMessage(
                        3, udp.schemaOf(3).deviceName,
                        udp.schemaOf(3).body, udp.schemaOf(3).hash);
                    check("сообщение схемы пересобрано (>100 байт)",
                          msg.size() > 100);
                }
            }
        } else {
            printf("  (проверка реальной схемы пропущена: нет pcap)\n");
        }
    }

    if (g_failed == 0) {
        printf("UMREC TESTS: OK\n");
        return 0;
    }
    printf("UMREC TESTS: FAILED (%d)\n", g_failed);
    return 1;
}
