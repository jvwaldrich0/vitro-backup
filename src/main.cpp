// SPDX-License-Identifier: GPL-3.0-or-later
#include "desk.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QIcon>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QTranslator>
#include <cstdio>
#include <sys/resource.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

// There is one window. The service and a second start ask it to show itself.
class Door : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroBackup.Window")

public:
    using QObject::QObject;

public Q_SLOTS:
    Q_SCRIPTABLE void Show(const QString &page) { Q_EMIT asked(page); } // "overview", "restore", "settings", "restored", or nothing

Q_SIGNALS:
    void asked(const QString &page);
};

int main(int argc, char *argv[])
{
    if (geteuid() == 0) {
        fputs("Vitro Backup doesn't run as root. It keeps the files of the person who starts it.\n", stderr);
        return 1;
    }
    const rlimit core{1, 1}; // a password can be in the memory: a crash writes nothing of it
    setrlimit(RLIMIT_CORE, &core);
    QApplication app(argc, argv); // the file dialog of KDE is only for programs with widgets
    app.setOrganizationName(u"vitro-backup"_s);
    app.setApplicationName(u"vitro-backup"_s);
    app.setApplicationVersion(QStringLiteral(APP_VERSION));
    app.setDesktopFileName(QStringLiteral(APP_ID));
    app.setApplicationDisplayName(u"Vitro Backup"_s);
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral(APP_ID), QIcon(u":/icon.svg"_s)));

    QTranslator plurals, translator;
    if (plurals.load(u":/i18n/vitro-backup_en.qm"_s)) // "1 file", "2 files"
        app.installTranslator(&plurals);
    if (translator.load(QLocale(), u"vitro-backup"_s, u"_"_s, u":/i18n"_s))
        app.installTranslator(&translator);

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption restore(u"restore"_s, u"Show the backups, to get something back"_s);
    parser.addOption(restore);
    parser.process(app);
    const QString page = parser.isSet(restore) ? u"restore"_s : QString();

    Door door;
    const QString name = QStringLiteral(APP_ID) + u".Window"_s;
    auto bus = QDBusConnection::sessionBus();
    bus.registerObject(u"/Window"_s, &door, QDBusConnection::ExportScriptableContents);
    if (bus.isConnected() && !bus.registerService(name)) {
        bus.call(QDBusMessage::createMethodCall(name, u"/Window"_s, name, u"Show"_s) << page);
        return 0;
    }
    Desk desk;
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.setInitialProperties({{u"desk"_s, QVariant::fromValue(&desk)}});
    engine.loadFromModule("VitroBackup", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    const auto come = [&](const QString &page) { QMetaObject::invokeMethod(engine.rootObjects().constFirst(), "come", QVariant(page)); };
    QObject::connect(&door, &Door::asked, &app, come);
    if (!page.isEmpty())
        come(page);
    return app.exec();
}

#include "main.moc"
