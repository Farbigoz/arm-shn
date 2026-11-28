// Проверка чтения файла архива классом UmrecReader (тот же код, что у
// воспроизведения АРМ-ШН): число датаграмм, время, целостность.
//   build/umrec_check <файл.umrec> [...]
#include "Umrec.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QSet>
#include <cstdio>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    int rc = 0;
    for (int i = 1; i < argc; ++i) {
        const QString path = QString::fromLocal8Bit(argv[i]);
        UmrecReader r;
        QString err;
        if (!r.open(path, &err)) {
            std::printf("%s: не открылся: %s\n", argv[i], qPrintable(err));
            rc = 1;
            continue;
        }
        UmrecDatagram d;
        qint64 first = -1, last = -1;
        quint64 schemas = 0;
        QSet<quint32> sources;
        while (r.next(d)) {
            if (d.knownSchema) { ++schemas; continue; }
            if (first < 0) first = d.pcUs;
            last = d.pcUs;
            sources.insert(d.srcIp);
        }
        const qint64 wall0 = r.info().startWallMs + (first - r.info().startMonoUs) / 1000;
        std::printf("%s: датаграмм %llu (схем в начале %llu), устройств %d, "
                    "%s, %.0f с, %s, прочитано %llu из %lld байт\n",
                    qPrintable(QFileInfo(path).fileName()),
                    (unsigned long long)r.datagrams(), (unsigned long long)schemas,
                    int(sources.size()),
                    qPrintable(QDateTime::fromMSecsSinceEpoch(wall0)
                                   .toString(QStringLiteral("dd.MM.yyyy HH:mm:ss"))),
                    double(last - first) / 1e6,
                    r.damaged() ? "ОБОРВАН/ИСПОРЧЕН" : "цел",
                    (unsigned long long)r.bytesRead(), (long long)QFileInfo(path).size());
    }
    return rc;
}
