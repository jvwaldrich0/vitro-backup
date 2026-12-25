// SPDX-License-Identifier: GPL-3.0-or-later
// The service that makes the backups.
#include "service.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QLocale>
#include <QTranslator>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

int main(int argc, char *argv[])
{
    if (geteuid() == 0) {
        fputs("vitro-backupd doesn't run as root.\n", stderr);
        return 1;
    }
    const rlimit core{1, 1}; // the password is in the memory: a crash writes nothing of it, and restic inherits this
    setrlimit(RLIMIT_CORE, &core);
    rlimit files; // a folder is held open for each level of a tree
    if (getrlimit(RLIMIT_NOFILE, &files) == 0) {
        files.rlim_cur = files.rlim_max;
        setrlimit(RLIMIT_NOFILE, &files);
    }
    umask(0077);
    QCoreApplication app(argc, argv);
    app.setApplicationName(u"vitro-backupd"_s);
    app.setApplicationVersion(QStringLiteral(APP_VERSION));
    QTranslator plurals, translator;
    if (plurals.load(u":/i18n/vitro-backup_en.qm"_s)) // "1 day", "2 days"
        app.installTranslator(&plurals);
    if (translator.load(QLocale(), u"vitro-backup"_s, u"_"_s, u":/i18n"_s))
        app.installTranslator(&translator);
    QCommandLineParser parser;
    parser.setApplicationDescription(u"Makes the backups of Vitro Backup"_s);
    parser.addHelpOption();
    parser.addVersionOption();
    parser.process(app);

    Service service(Service::Around::real());
    if (!service.claim()) {
        qWarning("There is no session bus, or this already runs for this home folder");
        return 1;
    }
    QObject::connect(&service, &Service::idle, &app, &QCoreApplication::quit);
    service.start();
    return app.exec();
}
