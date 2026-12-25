// SPDX-License-Identifier: GPL-3.0-or-later
// The real window. Over the real service and restic: the way to the first backup, and the ways back. Over an invented
// service: what it says when something is wrong, and that nothing is asked of the service before somebody clicked.
#include "desk.h"
#include "purse.h"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>

static QStringList warnings;
static void hear(QtMsgType type, const QMessageLogContext &, const QString &text)
{
    if (type >= QtWarningMsg && !text.contains("portal"_L1) && !text.contains("propagateSizeHints"_L1) && !text.contains("locale"_L1) && !text.contains("platform plugin"_L1) && !text.contains("raise()"_L1) && !text.contains("requestActivate"_L1) && !text.contains("udisks"_L1))
        warnings << text;
}
static bool there() { return QDBusConnection::sessionBus().interface()->isServiceRegistered(QStringLiteral(APP_ID)).value(); }

class Fake : public QObject // the service
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroBackup")

public:
    QStringList asked;
    QJsonObject state{{u"made"_s, true}, {u"engine"_s, true}, {u"percent"_s, -1}, {u"job"_s, QJsonObject()}, {u"target"_s, u"/mnt/disk"_s}, {u"good"_s, 1e12}, {u"goodBytes"_s, 5e9}, {u"last"_s, QJsonObject{{u"at"_s, 1e12}, {u"bytes"_s, 1e9}, {u"files"_s, 3}}}};
    Fake()
    {
        auto bus = QDBusConnection::sessionBus();
        if (!bus.registerObject(u"/Backup"_s, this, QDBusConnection::ExportScriptableContents) || !bus.registerService(QStringLiteral(APP_ID)))
            qFatal("no service");
    }
    ~Fake() override
    {
        auto bus = QDBusConnection::sessionBus();
        bus.unregisterService(QStringLiteral(APP_ID));
        bus.unregisterObject(u"/Backup"_s);
    }
    void with(const QJsonObject &more)
    {
        for (auto one = more.begin(); one != more.end(); ++one)
            state[one.key()] = *one;
        Q_EMIT Changed();
    }

public Q_SLOTS:
    Q_SCRIPTABLE QString State() { return QString::fromUtf8(QJsonDocument(state).toJson()); }
    Q_SCRIPTABLE QString Plan()
    {
        QJsonObject plan = World().plan.json();
        plan[u"home"_s] = u"/home/x"_s;
        plan[u"disks"_s] = plan[u"snapshots"_s] = QJsonArray();
        return QString::fromUtf8(QJsonDocument(plan).toJson());
    }
    Q_SCRIPTABLE QString Snapshots(bool) { return u"{\"result\":\"\",\"snapshots\":[]}"_s; }
    Q_SCRIPTABLE void Backup() { asked << u"Backup"_s; }
    Q_SCRIPTABLE void Check(bool) { asked << u"Check"_s; }
    Q_SCRIPTABLE void Repair() { asked << u"Repair"_s; }
    Q_SCRIPTABLE void Clean() { asked << u"Clean"_s; }
    Q_SCRIPTABLE void Stop() { asked << u"Stop"_s; }
    Q_SCRIPTABLE void Accept() { asked << u"Accept"_s; }
    Q_SCRIPTABLE void Unlock() { asked << u"Unlock"_s; }
    Q_SCRIPTABLE void Leave() { asked << u"Leave"_s; }
    Q_SCRIPTABLE void Seen() { asked << u"Seen"_s; }

Q_SIGNALS:
    Q_SCRIPTABLE void Changed();
};

struct Glass { // the window, and somebody in front of it
    std::unique_ptr<Desk> desk = std::make_unique<Desk>();
    std::unique_ptr<QQmlApplicationEngine> engine = std::make_unique<QQmlApplicationEngine>();
    QQuickWindow *window = nullptr;

    explicit Glass(bool ready = true)
    {
        engine->setInitialProperties({{u"desk"_s, QVariant::fromValue(desk.get())}});
        engine->loadFromModule("VitroBackup", "Main");
        window = qobject_cast<QQuickWindow *>(engine->rootObjects().value(0));
        if (!window || !QTest::qWaitForWindowExposed(window))
            qFatal("no window");
        window->requestActivate();
        if (ready && !QTest::qWaitFor([this] { return desk->ready() && !desk->plan().isEmpty(); }, 10'000))
            qFatal("the service doesn't answer");
        QTest::qWait(50);
    }
    ~Glass()
    {
        engine.reset();
        desk.reset();
    }
    template<typename Match> static QQuickItem *find(QQuickItem *in, const Match &match)
    {
        if (!in->isVisible())
            return nullptr;
        if (match(in))
            return in;
        for (QQuickItem *child : in->childItems())
            if (QQuickItem *found = find(child, match))
                return found;
        return nullptr;
    }
    template<typename Match> QQuickItem *find(const Match &match) const { return find(window->contentItem(), match); }
    QQuickItem *button(const QString &text) const
    {
        QQuickItem *last = nullptr; // what is on top
        find([&](QQuickItem *item) {
            const QMetaObject *meta = item->metaObject();
            const bool clicks = meta->indexOfSignal("clicked()") >= 0 || meta->indexOfProperty("value") >= 0 || meta->indexOfMethod("choose()") >= 0;
            if (item->isEnabled() && clicks && (item->property("text").toString() == text || item->property("name").toString() == text || item->property("modelData").toMap().value(u"name"_s) == text))
                last = item;
            return false;
        });
        return last;
    }
    void hit(const QQuickItem *item, bool twice = false) const
    {
        const QPoint at = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
        twice ? QTest::mouseDClick(window, Qt::LeftButton, {}, at) : QTest::mouseClick(window, Qt::LeftButton, {}, at);
    }
    bool click(const QString &text, int most = 5000) const
    {
        QQuickItem *item = nullptr;
        if (!QTest::qWaitFor([&] { return (item = button(text)); }, most))
            return false;
        QTest::qWait(300); // until it stands still
        if ((item = button(text)))
            hit(item);
        return item;
    }
    QQuickItem *row(const QString &name) const
    {
        return find([&](QQuickItem *item) { return item->property("modelData").toMap().value(u"name"_s) == name && item->property("on").isValid(); });
    }
    bool says(const QString &text, int most = 5000) const
    {
        return QTest::qWaitFor([&] { return find([&](QQuickItem *item) { return item->property("text").toString().contains(text); }) != nullptr; }, most);
    }
    QQuickItem *with(const char *property) const { return find([&](QQuickItem *item) { return item->property(property).isValid(); }); }
    void folder(const QByteArray &path) const // as the dialog would
    {
        QQuickItem *place = nullptr;
        QVERIFY(QTest::qWaitFor([&] { return (place = find([](QQuickItem *item) { return item->property("looking").isValid() && item->property("far").isValid(); })); }, 5000));
        QMetaObject::invokeMethod(place, "folder", Q_ARG(QVariant, Text::pack(path)));
        QVERIFY(QTest::qWaitFor([&] { return place->property("good").toBool(); }, 10'000));
    }
    void key(Qt::Key key, Qt::KeyboardModifiers with = {}) const
    {
        QTest::keyClick(window, key, with);
        QTest::qWait(20);
    }
    void type(const QString &text) const
    {
        for (const QChar c : text)
            QTest::keyClick(window, c.toLatin1());
    }
    QString page() const { return window->property("page").toString(); }
    bool sheet() const { return window->property("sheetOpen").toBool(); }
};

struct Serving { // the real one, as a program
    QProcess child;
    explicit Serving(const World &world)
    {
        child.setProcessChannelMode(QProcess::ForwardedChannels);
        child.start(QCoreApplication::applicationFilePath(), {u"--service"_s, QFile::decodeName(world.at(""))});
        if (!QTest::qWaitFor(there, 10'000))
            qFatal("no service");
    }
    ~Serving()
    {
        child.terminate();
        child.waitForFinished();
        (void)QTest::qWaitFor([] { return !there(); }, 5000);
    }
};

class tst_window : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        const auto bus = QDBusConnection::sessionBus();
        if (!bus.isConnected() || bus.interface()->isServiceRegistered(u"org.kde.KWin"_s) || there())
            QSKIP("this needs a session bus of its own: dbus-run-session --config-file=tests/bus.conf");
        qInstallMessageHandler(hear);
    }
    void init() { warnings.clear(); }
    void cleanup() { QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(u'\n'))); }
    void firstBackupAndBack();
    void replaces();
    void newComputer();
    void wrongs();
    void nothingUnasked();
    void noService();
    void sheetIsPrivate();
};

void tst_window::firstBackupAndBack()
{
    NEEDS_ENGINE;
    World w;
    w.write("home/Documents/letter.txt", "Dear Bruno");
    w.write("home/Documents/<b>bold\nline", "x");
    w.write("home/.cache/junk", World::noise(50'000, 1));
    Serving service(w);
    Glass g;
    QCOMPARE(g.page(), u"welcome"_s);
    QVERIFY(g.click(u"Set up backups"_s));
    QVERIFY(g.says(u" file(s)"_s, 10'000));
    QVERIFY(g.click(u"Next"_s));
    QVERIFY(!g.button(u"Next"_s)); // it needs a place
    g.folder(w.at("disk"));
    QVERIFY(g.says(u"The backups go to "_s + QFile::decodeName(w.at("disk")))); // in full, not only the name of a disk
    QVERIFY(g.click(u"Next"_s));
    QVERIFY(g.click(u"Next"_s));

    const auto recovery = [&] { return g.with("kept"); };
    QTRY_VERIFY(recovery() && !recovery()->property("password").toString().isEmpty());
    const QString password = recovery()->property("password").toString();
    QCOMPARE(password.size(), 35);
    QVERIFY(g.says(password));
    QVERIFY(!g.button(u"Make the first backup"_s)); // not before somebody has it elsewhere
    QVERIFY(g.click(u"I wrote it down"_s));
    QTRY_VERIFY(g.says(u"•••••-"_s));
    QVERIFY(!g.says(password, 100)); // it isn't typed from here
    QTest::qWait(100);
    const QStringList groups = password.split(u'-');
    g.type(groups[0] + u'-' + groups[4]);
    QVERIFY(!g.button(u"Make the first backup"_s));
    for (int i = 0; i < 11; ++i)
        g.key(Qt::Key_Backspace);
    QVERIFY(QDir(QFile::decodeName(w.at("disk"))).isEmpty()); // nothing was written so far
    QVERIFY(!QFile::exists(QFile::decodeName(w.at("config/plan.json"))));
    g.type((groups[1] + groups[4]).toUpper());
    QVERIFY(g.click(u"Make the first backup"_s));
    QVERIFY(g.says(u"Your files are safe"_s, 30'000));
    QVERIFY(g.says(u"Nothing was ever restored"_s));
    QVERIFY(QFile::exists(QFile::decodeName(w.at("disk/vitro-backup/config"))) || QFile::exists(QFile::decodeName(w.at("disk/config"))));

    // one is deleted, and comes back
    QCOMPARE(::unlink(w.at("home/Documents/letter.txt").constData()), 0);
    g.key(Qt::Key_2, Qt::ControlModifier);
    QTRY_VERIFY(g.row(u"Documents"_s));
    QTest::qWait(300);
    g.hit(g.row(u"Documents"_s), true);
    QTRY_VERIFY(g.row(u"letter.txt"_s));
    QVERIFY(g.says(u"deleted"_s));
    QVERIFY(g.says(u"<b>bold"_s)); // as it is, not as markup
    QTest::qWait(200);
    g.hit(g.row(u"letter.txt"_s));
    QVERIFY(g.click(u"Restore…"_s));
    QTRY_VERIFY(g.sheet());
    QVERIFY(g.says(u"Goes into "_s + QFile::decodeName(w.at("home/Documents")))); // before anything is written
    QVERIFY(g.click(u"Restore"_s));
    QVERIFY(g.says(u"It is restored"_s, 20'000));
    QCOMPARE(w.read(w.at("home/Documents/letter.txt")), QByteArray("Dear Bruno"));
    QVERIFY(g.click(u"Done"_s));
    QTRY_VERIFY(!g.sheet());
    g.key(Qt::Key_1, Qt::ControlModifier);
    QVERIFY(g.says(u"Something was restored"_s));
}

void tst_window::replaces() // only after it was shown, and the one that was there stays
{
    NEEDS_ENGINE;
    World w;
    w.write("home/notes.txt", "old");
    QVERIFY(w.create());
    GOOD(w.backup());
    w.write("home/notes.txt", "newer");
    QDir().mkpath(QFile::decodeName(w.at("config")));
    QDir().mkpath(QFile::decodeName(w.at("purse")));
    w.write("config/plan.json", QJsonDocument(w.plan.json()).toJson());
    w.write("purse/" + w.plan.id.toUtf8(), "correct horse battery");
    Serving service(w);
    Glass g;
    QTRY_COMPARE(g.page(), u"overview"_s);
    g.key(Qt::Key_2, Qt::ControlModifier);
    QTRY_VERIFY(g.row(u"notes.txt"_s));
    QVERIFY(g.says(u"changed"_s));
    g.key(Qt::Key_Space); // by the keyboard
    QVERIFY(g.click(u"Restore…"_s));
    QVERIFY(g.click(u"In the place of what is there"_s));
    QVERIFY(g.says(u"1 file(s) go back to an older state."_s));
    QVERIFY(g.button(u"Replace"_s));
    g.key(Qt::Key_Escape);
    QTRY_VERIFY(!g.sheet());
    QTest::qWait(300);
    QCOMPARE(w.read(w.at("home/notes.txt")), QByteArray("newer"));
    QVERIFY(g.click(u"Restore…"_s));
    QTRY_VERIFY(g.button(u"Restore"_s)); // beside again: the choice before doesn't stick
    QVERIFY(g.click(u"In the place of what is there"_s));
    QVERIFY(g.click(u"Replace"_s));
    QVERIFY(g.says(u"It is restored"_s, 20'000));
    QVERIFY(g.says(u"What was there before is kept as"_s));
    QCOMPARE(w.read(w.at("home/notes.txt")), QByteArray("old"));
    const QStringList now = QDir(QFile::decodeName(w.at("home"))).entryList({u"notes*"_s}, QDir::Files);
    QCOMPARE(now.size(), 2);
    for (const QString &name : now)
        if (name != "notes.txt"_L1)
            QCOMPARE(w.read(w.at("home/" + name.toUtf8())), QByteArray("newer"));
}

void tst_window::newComputer() // only the disk and the password
{
    NEEDS_ENGINE;
    World old, now;
    old.write("home/Documents/letter.txt", "Dear Bruno");
    old.write("home/.config/app/rc", "x=1");
    QVERIFY(old.create());
    GOOD(old.backup());
    Serving service(now);
    Glass g;
    QVERIFY(g.click(u"Restore from backups that exist"_s));
    g.folder(old.at("disk"));
    QQuickItem *box = g.with("secret");
    QVERIFY(box);
    g.hit(box);
    g.type(u"wrong"_s);
    QVERIFY(g.click(u"Open"_s));
    QVERIFY(g.says(u"password"_s, 20'000));
    QTest::qWait(500);
    QCOMPARE(g.page(), u"welcome"_s);
    g.hit(box);
    for (int i = 0; i < 5; ++i)
        g.key(Qt::Key_Backspace);
    g.type(u"correct horse battery"_s);
    QVERIFY(g.click(u"Open"_s));
    QTRY_COMPARE_WITH_TIMEOUT(g.page(), u"restore"_s, 20'000);
    QTRY_VERIFY(g.row(u"Documents"_s));
    QVERIFY(g.click(u"All of this folder…"_s));
    QVERIFY(g.button(u"Into your home folder"_s)); // and that is chosen already
    QVERIFY(g.click(u"Restore"_s));
    QVERIFY(g.says(u"It is restored"_s, 20'000));
    auto was = World::picture(old.at("home")), is = World::picture(now.at("home"));
    was.remove(""), is.remove("");
    QCOMPARE(World::differ(was, is), QByteArray());
}

void tst_window::wrongs() // each of them is said, with what can be done, and isn't covered by an old "safe"
{
    Fake service;
    Glass g;
    QTRY_COMPARE(g.page(), u"overview"_s);
    QVERIFY(g.says(u"Your files are safe"_s));
    const auto problem = [](const char *word, const char *detail = "") { return QJsonObject{{u"problem"_s, QJsonObject{{u"word"_s, QLatin1String(word)}, {u"detail"_s, QLatin1String(detail)}, {u"at"_s, 1e12}}}}; };
    const std::pair<const char *, const char *> all[] = {{"partial", "Which files?"}, {"password", "Type the password…"}, {"noPassword", "Type the password…"}, {"damaged", "Repair…"}, {"engine", "Copy the command"}, {"locked", "Nobody is at work there…"}, {"hostKey", "Look at its key…"}, {"full", ""}, {"network", ""}, {"walletMissing", ""}, {"gone", ""}, {"noRepository", ""}};
    for (const auto &[word, remedy] : all) {
        service.with(problem(word, "<img src='x'>"));
        QVERIFY2(g.says(g.desk->words(QLatin1String(word))), word);
        QVERIFY2(!g.says(u"Your files are safe"_s, 50), word);
        if (*remedy)
            QVERIFY2(g.button(QString::fromUtf8(remedy)), word);
        else
            QVERIFY2(g.button(u"Try again now"_s), word);
        QVERIFY(g.says(u"<img src='x'>"_s)); // as text
    }
    service.with({{u"problem"_s, QJsonValue()}, {u"late"_s, true}});
    QVERIFY(g.says(u"There is no recent backup"_s));
    service.with({{u"late"_s, false}, {u"shrunk"_s, true}});
    QVERIFY(g.says(u"The last backup is much smaller"_s));
    QVERIFY(service.asked.isEmpty()); // nobody clicked
    QVERIFY(g.click(u"Yes, on purpose"_s));
    QTRY_COMPARE(service.asked, QStringList{u"Accept"_s});
    service.with({{u"shrunk"_s, false}, {u"percent"_s, 40}, {u"job"_s, QJsonObject{{u"kind"_s, u"backup"_s}, {u"phase"_s, u"copying"_s}, {u"bytes"_s, 4e8}, {u"total"_s, 1e9}, {u"item"_s, u"<i>x</i>"_s}}}});
    QVERIFY(g.says(u"Backing up"_s));
    QVERIFY(g.says(u"<i>x</i>"_s));
    QVERIFY(g.click(u"Stop"_s));
    QTRY_COMPARE(service.asked.last(), u"Stop"_s);
    service.with({{u"percent"_s, -1}, {u"job"_s, QJsonObject()}, {u"restored"_s, QJsonObject{{u"result"_s, u"partial"_s}, {u"files"_s, 2}, {u"bytes"_s, 10}, {u"places"_s, QJsonArray{u"/home/x/a"_s}}, {u"errorCount"_s, 1}, {u"errors"_s, QJsonArray{u"/b"_s}}, {u"damaged"_s, QJsonArray()}, {u"lost"_s, QJsonArray{u"/b"_s}}}}});
    QVERIFY(g.says(u"Restored, but not everything"_s));
    QVERIFY(!g.says(u"It is restored"_s, 50));
}

void tst_window::nothingUnasked() // what can't be taken back is asked for twice
{
    Fake service;
    Glass g;
    QTRY_COMPARE(g.page(), u"overview"_s);
    g.key(Qt::Key_Comma, Qt::ControlModifier);
    QTRY_COMPARE(g.page(), u"settings"_s);
    for (const char *one : {"Repair", "Stop making backups…"}) {
        QMetaObject::invokeMethod(g.button(QString::fromUtf8(one)), "clicked");
        QTRY_VERIFY(g.sheet());
        QTest::qWait(200);
        QVERIFY(service.asked.isEmpty());
        g.key(Qt::Key_Escape);
        QTRY_VERIFY(!g.sheet());
        QVERIFY(service.asked.isEmpty());
    }
    for (const QSize size : {QSize(340, 480), QSize(1500, 900)}) { // no warnings at any size
        g.window->resize(size);
        for (const Qt::Key key : {Qt::Key_1, Qt::Key_2, Qt::Key_Comma}) {
            g.key(key, Qt::ControlModifier);
            QTest::qWait(60);
        }
    }
    g.key(Qt::Key_B, Qt::ControlModifier);
    QTRY_COMPARE(service.asked, QStringList{u"Backup"_s});
}

void tst_window::noService()
{
    Glass g(false);
    QVERIFY(g.says(u"The service that makes the backups doesn't start."_s, 10'000));
}

void tst_window::sheetIsPrivate()
{
    Fake service;
    Desk desk;
    QTemporaryDir dir;
    const QString file = dir.filePath(u"sheet.pdf"_s), one = desk.generate(), two = desk.generate();
    static const QRegularExpression looks(u"^([a-hj-kmnp-z2-9]{5}-){5}[a-hj-kmnp-z2-9]{5}$"_s);
    QVERIFY2(looks.match(one).hasMatch() && one != two, qPrintable(one));
    QCOMPARE(desk.write(QUrl::fromLocalFile(file), {{u"kind"_s, u"folder"_s}, {u"path"_s, u"/mnt/disk"_s}}, one), QString());
    QFile pdf(file);
    QVERIFY(pdf.open(QIODevice::ReadOnly) && pdf.read(5) == "%PDF-");
    QCOMPARE(pdf.permissions() & (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther), QFile::Permissions());
    QVERIFY(!desk.write(QUrl::fromLocalFile(u"/nonexistent/sheet.pdf"_s), {{u"kind"_s, u"folder"_s}, {u"path"_s, u"/mnt/disk"_s}}, one).isEmpty());
}

int main(int argc, char *argv[])
{
    if (argc == 3 && QByteArray(argv[1]) == "--service") {
        QCoreApplication app(argc, argv);
        return serve(app, argv[2]);
    }
    QApplication app(argc, argv);
    tst_window test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_window.moc"
