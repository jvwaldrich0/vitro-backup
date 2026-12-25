// SPDX-License-Identifier: GPL-3.0-or-later
// The service over D-Bus, with a wallet, a clock and a desktop that are made up. With --service this program is the service
// itself, so that it can be killed.
#include "service.h"
#include "world.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <csignal>
#include <sys/prctl.h>

static const QString Name = QStringLiteral(APP_ID);

struct Purse : Vault { // in a file of the test, so that it is still there after a kill
    QString path;
    std::atomic_bool missing = false, locked = false;
    Answer read(const QString &id, bool ask) override
    {
        if (missing)
            return {nullptr, u"walletMissing"_s, {}};
        if (locked && !ask)
            return {nullptr, u"walletLocked"_s, {}};
        QFile file(path + u'/' + id);
        if (!file.open(QIODevice::ReadOnly))
            return {nullptr, u"noPassword"_s, {}};
        return {std::make_shared<const Secret>(file.readAll()), {}, {}};
    }
    Answer write(const QString &id, const QString &, const Password &password) override
    {
        QFile file(path + u'/' + id);
        if (missing || !file.open(QIODevice::WriteOnly))
            return {nullptr, u"walletMissing"_s, {}};
        file.write(password->data(), qint64(password->size()));
        return {password, {}, {}};
    }
    void remove(const QString &id) override { QFile::remove(path + u'/' + id); }
};

static Service::Around around(const QByteArray &top, const std::shared_ptr<Purse> &purse)
{
    Service::Around out;
    const QString folder = QFile::decodeName(top);
    out.work.home = top + "home";
    out.work.etc = {};
    out.work.lists = folder + u"lists"_s;
    out.config = folder + u"config"_s;
    out.state = folder + u"state"_s;
    purse->path = folder + u"purse"_s;
    QDir().mkpath(purse->path);
    out.vault = purse;
    out.now = [] { return Service::Now(); };
    out.units = false;
    return out;
}

class Bell : public QObject // the notifications of the desktop
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")

public:
    QStringList said;
    bool hush = false;

public Q_SLOTS:
    Q_SCRIPTABLE uint Notify(const QString &, uint, const QString &, const QString &title, const QString &text, const QStringList &, const QVariantMap &, int)
    {
        said << title + u'|' + text;
        return uint(said.size());
    }
};

class tst_service : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();
    void nothingYet();
    void setup();
    void setupRefuses();
    void ticks();
    void failsAndSaysItOnce();
    void late();
    void wallet();
    void smaller();
    void restores();
    void otherComputer();
    void damagedThenRepaired();
    void leaves();
    void hidesThePassword();
    void killed();

private:
    QJsonObject call(const QString &method, const QVariantList &with = {}, int wait = 60'000)
    {
        auto message = QDBusMessage::createMethodCall(Name, u"/Backup"_s, Name, method);
        message.setArguments(with);
        QDBusPendingCallWatcher watch(m_bus.asyncCall(message, wait));
        QSignalSpy done(&watch, &QDBusPendingCallWatcher::finished);
        if (!watch.isFinished())
            done.wait(wait);
        const QDBusMessage reply = watch.reply();
        if (reply.type() == QDBusMessage::ErrorMessage)
            return {{"result"_L1, reply.errorMessage()}};
        return QJsonDocument::fromJson(reply.arguments().value(0).toString().toUtf8()).object();
    }
    QJsonObject state() { return call(u"State"_s); }
    bool rests(int wait = 60'000) { return QTest::qWaitFor([this] { return state()["job"_L1].toObject().isEmpty(); }, wait); }
    static QVariant pipe(const QByteArray &word)
    {
        int ends[2];
        if (pipe2(ends, O_CLOEXEC) != 0 || write(ends[1], word.constData(), size_t(word.size())) != word.size())
            qFatal("no pipe");
        close(ends[1]);
        QDBusUnixFileDescriptor out;
        out.giveFileDescriptor(ends[0]);
        return QVariant::fromValue(out);
    }
    QString json(const QJsonObject &o) const { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
    QString planned() const { return json(m_world->plan.json()); }
    void begin()
    {
        m_service.reset();
        m_service = std::make_unique<Service>(m_around);
        QVERIFY(m_service->claim());
        m_service->start();
    }
    void made()
    {
        begin();
        GOOD(call(u"Setup"_s, {planned(), pipe(Word)}));
    }
    void backup()
    {
        call(u"Backup"_s);
        QVERIFY(rests());
    }

    const QByteArray Word = "correct horse battery";
    QDBusConnection m_bus = QDBusConnection(u"none"_s);
    std::unique_ptr<World> m_world;
    std::unique_ptr<Service> m_service;
    std::shared_ptr<Purse> m_purse;
    Service::Around m_around;
    Service::Now m_now;
    qint64 m_ahead = 0; // the clock
    Bell m_bell;
};

void tst_service::initTestCase()
{
    NEEDS_ENGINE;
    m_bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"second"_s);
    QVERIFY(m_bus.isConnected());
    QVERIFY(m_bus.registerObject(u"/org/freedesktop/Notifications"_s, &m_bell, QDBusConnection::ExportScriptableSlots) && m_bus.registerService(u"org.freedesktop.Notifications"_s));
}

void tst_service::init()
{
    m_world = std::make_unique<World>();
    m_world->plan.id.clear();
    m_world->plan.keep = {1, 0, 0, 0}; // of one day the last one
    for (int i = 0; i < 12; ++i)
        m_world->write("home/file " + QByteArray::number(i), World::noise(200'000, quint32(i)));
    m_purse = std::make_shared<Purse>();
    m_around = around(m_world->at(""), m_purse);
    m_now = {};
    m_ahead = 0;
    m_around.now = [this] { return m_now; };
    m_around.clock = [this] { return QDateTime::currentMSecsSinceEpoch() + m_ahead; };
    m_bell.said.clear();
}

void tst_service::cleanup()
{
    m_service.reset();
    m_world.reset();
}

void tst_service::nothingYet()
{
    begin();
    const QJsonObject now = state();
    QVERIFY(!now["made"_L1].toBool() && now["percent"_L1].toInt() == -1 && now["say"_L1].toString().isEmpty());
    const QJsonObject plan = call(u"Plan"_s);
    QCOMPARE(plan["sources"_L1].toArray(), QJsonArray{Text::pack(m_world->at("home"))});
    for (const char *method : {"Tick", "Backup", "Stop", "Repair", "Clean", "Accept", "Unlock", "Close"})
        call(QString::fromLatin1(method));
    QVERIFY(QDir(QFile::decodeName(m_world->at("disk"))).isEmpty());
    QCOMPARE(m_bell.said.size(), 0);
    Service second(m_around); // for one home folder there is one
    QVERIFY(!second.claim());
    QSignalSpy idle(m_service.get(), &Service::idle);
    m_service->Tick(); // nobody needs it
    QCOMPARE(idle.size(), 1);
}

void tst_service::setup()
{
    begin();
    const QJsonObject survey = call(u"Survey"_s, {planned()});
    GOOD(survey);
    QCOMPARE(survey["files"_L1].toInt(), 12);
    QCOMPARE(survey["bytes"_L1].toInt(), 2'400'000);
    const QJsonObject probe = call(u"Probe"_s, {planned(), QVariant::fromValue(QDBusUnixFileDescriptor(0))});
    GOOD(probe);
    QVERIFY(!probe["exists"_L1].toBool() && probe["same"_L1].toBool());
    GOOD(call(u"Setup"_s, {planned(), pipe(Word)}));
    QVERIFY(state()["made"_L1].toBool());
    QCOMPARE(QDir(m_purse->path).entryList(QDir::Files).size(), 1);
    backup();
    const QJsonObject now = state();
    QVERIFY2(now["good"_L1].toInteger() > 0 && now["count"_L1].toInt() == 1 && now["say"_L1].toString().isEmpty(), qPrintable(json(now)));
    QCOMPARE(now["last"_L1]["files"_L1].toInt(), 12);
    QCOMPARE(m_bell.said.size(), 0); // all is well: nobody is disturbed
    // it knows all of it after a new start
    begin();
    QVERIFY(state()["made"_L1].toBool() && state()["count"_L1].toInt() == 1);
    // the settings, but never the place
    m_world->plan.hours = 1;
    m_world->plan.target.path = "/elsewhere";
    GOOD(call(u"Save"_s, {planned()}));
    QCOMPARE(call(u"Plan"_s)["hours"_L1].toInt(), 1);
    QCOMPARE(call(u"Plan"_s)["target"_L1]["path"_L1].toString(), Text::pack(m_world->at("disk")));
}

void tst_service::setupRefuses()
{
    begin();
    World &w = *m_world;
    w.plan.target.path = w.at("home/backups");
    QVERIFY(QDir().mkdir(QFile::decodeName(w.plan.target.path)));
    QCOMPARE(resultOf(call(u"Setup"_s, {planned(), pipe(Word)})), u"inside"_s);
    w.plan.target.path = w.at("disk");
    QCOMPARE(resultOf(call(u"Setup"_s, {planned(), pipe({})})), u"password"_s);
    m_purse->missing = true; // a password that can't be kept
    QCOMPARE(resultOf(call(u"Setup"_s, {planned(), pipe(Word)})), u"walletMissing"_s);
    QVERIFY(QDir(QFile::decodeName(w.at("disk"))).isEmpty());
    m_purse->missing = false;
    GOOD(call(u"Setup"_s, {planned(), pipe(Word)}));
    backup();
    call(u"Leave"_s);
    QCOMPARE(resultOf(call(u"Setup"_s, {planned(), pipe("another")})), u"password"_s); // backups are there already
    QVERIFY(!state()["made"_L1].toBool());
    GOOD(call(u"Setup"_s, {planned(), pipe(Word)}));
    w.plan.sources = {w.at("disk/..")};
    QVERIFY(!resultOf(call(u"Save"_s, {planned()})).isEmpty());
}

void tst_service::ticks()
{
    made();
    m_now.battery = true;
    call(u"Tick"_s);
    QCOMPARE(state()["waits"_L1].toString(), u"battery"_s);
    m_now.battery = false;
    m_now.metered = true; // the backups are on this computer
    const auto gone = QFile::decodeName(m_world->at("away")), disk = QFile::decodeName(m_world->at("disk"));
    QVERIFY(QDir().rename(disk, gone));
    call(u"Tick"_s);
    QCOMPARE(state()["waits"_L1].toString(), u"folder"_s);
    QVERIFY(!QFile::exists(disk));
    QVERIFY(QDir().rename(gone, disk));
    call(u"Tick"_s);
    QVERIFY(rests());
    QCOMPARE(state()["count"_L1].toInt(), 1);
    QCOMPARE(state()["waits"_L1].toString(), QString());
    call(u"Tick"_s); // it isn't time yet
    QVERIFY(state()["job"_L1].toObject().isEmpty());
    m_ahead = Policy::Day;
    call(u"Tick"_s);
    call(u"Tick"_s);
    call(u"Backup"_s); // never two at once
    QVERIFY(rests());
    QCOMPARE(state()["count"_L1].toInt(), 1); // the older one went, by the rules
    QCOMPARE(m_bell.said.size(), 0);
}

void tst_service::failsAndSaysItOnce()
{
    made();
    backup();
    QFile secret(QFile::decodeName(m_world->at("home/file 3")));
    QVERIFY(secret.setPermissions({}));
    for (int i = 0; i < 3; ++i) {
        m_ahead += Policy::Day + Policy::Hour;
        call(u"Tick"_s);
        QVERIFY(rests());
    }
    const QJsonObject now = state();
    QCOMPARE(now["problem"_L1]["word"_L1].toString(), u"partial"_s);
    QCOMPARE(now["last"_L1]["unreadableCount"_L1].toInt(), 1);
    QVERIFY(now["good"_L1].toInteger() < now["last"_L1]["at"_L1].toInteger() - 2 * Policy::Day); // that isn't a good one
    QCOMPARE(m_bell.said.filter(u"incomplete"_s).size(), 1);
    QCOMPARE(state()["count"_L1].toInt(), 4); // and it pushes nothing out
    GOOD(call(u"LeaveOut"_s, {Text::pack(m_world->at("home/file 3"))}));
    backup();
    QVERIFY(state()["problem"_L1].toObject().isEmpty() && state()["say"_L1].toString().isEmpty());
}

void tst_service::late()
{
    made();
    backup();
    QVERIFY(QDir().rename(QFile::decodeName(m_world->at("disk")), QFile::decodeName(m_world->at("away"))));
    for (int hour = 0; hour < 24 * 9; hour += 3) {
        m_ahead += 3 * Policy::Hour;
        call(u"Tick"_s);
    }
    QTRY_COMPARE(m_bell.said.size(), 1); // after three days, and again a week later
    QVERIFY2(m_bell.said.first().contains(u"backup"_s) && m_bell.said.first().contains(u"isn't there"_s), qPrintable(m_bell.said.first()));
    QVERIFY(state()["late"_L1].toBool() && !state()["say"_L1].toString().isEmpty());
    m_ahead += 2 * Policy::Day;
    call(u"Tick"_s);
    QTRY_COMPARE(m_bell.said.size(), 2);
}

void tst_service::wallet()
{
    made();
    m_purse->locked = true;
    call(u"Tick"_s);
    QVERIFY(rests());
    QCOMPARE(state()["problem"_L1]["word"_L1].toString(), u"walletLocked"_s);
    call(u"Backup"_s); // somebody is there who can open it
    QVERIFY(rests());
    QCOMPARE(state()["count"_L1].toInt(), 1);
    QVERIFY(state()["problem"_L1].toObject().isEmpty());
    // it is lost: the sheet has it
    for (const QString &name : QDir(m_purse->path).entryList(QDir::Files))
        QVERIFY(QFile::remove(m_purse->path + u'/' + name));
    backup();
    QCOMPARE(state()["problem"_L1]["word"_L1].toString(), u"noPassword"_s);
    QCOMPARE(resultOf(call(u"Password"_s, {pipe("not it")})), u"password"_s);
    GOOD(call(u"Password"_s, {pipe(Word)}));
    m_purse->locked = false;
    backup();
    QVERIFY(state()["problem"_L1].toObject().isEmpty());
}

void tst_service::smaller()
{
    made();
    backup();
    for (int i = 0; i < 10; ++i)
        QVERIFY(QFile::remove(QFile::decodeName(m_world->at("home/file " + QByteArray::number(i)))));
    for (int day = 0; day < 2; ++day) {
        m_ahead += Policy::Day;
        backup();
    }
    QVERIFY(state()["shrunk"_L1].toBool());
    QCOMPARE(m_bell.said.filter(u"smaller"_s).size(), 1);
    QCOMPARE(state()["count"_L1].toInt(), 3); // all of one day, and nothing goes
    call(u"Clean"_s);
    QVERIFY(rests());
    QCOMPARE(state()["count"_L1].toInt(), 3);
    call(u"Accept"_s);
    backup();
    QVERIFY(!state()["shrunk"_L1].toBool());
    QCOMPARE(state()["count"_L1].toInt(), 1);
}

void tst_service::restores()
{
    made();
    backup();
    const QJsonObject one = call(u"Snapshots"_s, {false})["snapshots"_L1][0].toObject();
    const QString id = one["id"_L1].toString(), home = Text::pack(m_world->at("home"));
    const QJsonObject list = call(u"Browse"_s, {false, id, home});
    QCOMPARE(list["entries"_L1].toArray().size(), 12);
    QCOMPARE(call(u"Search"_s, {false, u"file 1"_s})["count"_L1].toInt(), 3);
    GOOD(call(u"Compare"_s, {false, id, home}));
    QVERIFY(QFile::remove(QFile::decodeName(m_world->at("home/file 5"))));
    QVERIFY(!state().contains("triedAt"_L1));
    call(u"Restore"_s, {false, json({{"snapshot"_L1, id}, {"time"_L1, one["time"_L1]}, {"way"_L1, "beside"_L1}, {"paths"_L1, QJsonArray{QString(home + u"/file%205"_s)}}})});
    QVERIFY(rests());
    QCOMPARE(m_world->read(m_world->at("home/file 5")), World::noise(200'000, 5));
    QVERIFY(state()["triedAt"_L1].toInteger() > 0);
    QCOMPARE(m_bell.said.size(), 1); // no window is open
    QVERIFY(state()["restored"_L1].isObject());
    call(u"Seen"_s);
    QVERIFY(!state().contains("restored"_L1));
}

void tst_service::otherComputer() // an empty home, the disk and the password
{
    m_world->fill();
    made();
    backup();
    const auto before = World::picture(m_world->at("home"));
    const QByteArray disk = m_world->at("disk"), home = m_world->at("home");
    m_service.reset();
    World fresh;
    m_around = around(fresh.at(""), std::make_shared<Purse>());
    begin();
    QVERIFY(!state()["made"_L1].toBool());
    const QString target = json(Target{.kind = Target::Folder, .path = disk}.json());
    QCOMPARE(resultOf(call(u"Open"_s, {target, pipe("wrong")})), u"password"_s);
    GOOD(call(u"Open"_s, {target, pipe(Word)}));
    const QJsonObject one = call(u"Snapshots"_s, {true})["snapshots"_L1][0].toObject();
    call(u"Restore"_s, {true, json({{"snapshot"_L1, one["id"_L1]}, {"time"_L1, one["time"_L1]}, {"way"_L1, "fill"_L1}, {"paths"_L1, QJsonArray{Text::pack(home)}}, {"folder"_L1, Text::pack(fresh.at("home"))}})});
    QVERIFY(rests());
    QCOMPARE(state()["restored"_L1]["result"_L1].toString(), QString());
    auto was = before, is = World::picture(fresh.at("home"));
    was.remove(""), is.remove("");
    QCOMPARE(World::differ(was, is), QByteArray());
    call(u"Close"_s);
    QVERIFY(!state()["other"_L1].toBool());
    m_service.reset();
}

void tst_service::damagedThenRepaired()
{
    made();
    backup();
    QDirIterator all(QFile::decodeName(m_world->at("disk/data")), QDir::Files, QDirIterator::Subdirectories);
    while (all.hasNext())
        QVERIFY(QFile::remove(all.next()));
    m_ahead += 8 * Policy::Day; // time for a check
    call(u"Tick"_s);
    QVERIFY(rests());
    QVERIFY2(state()["damaged"_L1].toBool(), qPrintable(json(state())));
    QCOMPARE(m_bell.said.filter(u"damaged"_s).size(), 1);
    const int count = state()["count"_L1].toInt();
    m_ahead += Policy::Day;
    call(u"Tick"_s);
    QVERIFY(rests());
    QVERIFY(state()["damaged"_L1].toBool() && state()["count"_L1].toInt() == count + 1); // nothing goes while it is damaged
    call(u"Repair"_s);
    QVERIFY(rests());
    QVERIFY2(!state()["damaged"_L1].toBool(), qPrintable(json(state())));
    call(u"Check"_s, {true});
    QVERIFY(rests());
    QVERIFY(state()["problem"_L1].toObject().isEmpty());
}

void tst_service::leaves()
{
    made();
    backup();
    call(u"Leave"_s);
    QVERIFY(!state()["made"_L1].toBool());
    QTRY_COMPARE(QDir(m_purse->path).entryList(QDir::Files).size(), 0);
    QVERIFY(QFile::exists(QFile::decodeName(m_world->at("disk/config")))); // the backups stay
    m_ahead += 30 * Policy::Day;
    call(u"Tick"_s);
    QVERIFY(state()["job"_L1].toObject().isEmpty() && m_bell.said.isEmpty());
}

void tst_service::hidesThePassword() // from other programs of the computer and from all files
{
    for (int i = 0; i < 40; ++i)
        m_world->write("home/big " + QByteArray::number(i), World::noise(3'000'000, quint32(100 + i)));
    made();
    call(u"Backup"_s);
    int looked = 0;
    while (!state()["job"_L1].toObject().isEmpty())
        for (const QString &pid : QDir(u"/proc"_s).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            for (const char *file : {"cmdline", "environ"}) {
                QFile open(u"/proc/%1/%2"_s.arg(pid, QString::fromLatin1(file)));
                if (!open.open(QIODevice::ReadOnly))
                    continue;
                const QByteArray all = open.readAll();
                looked += all.contains("--password-file");
                QVERIFY2(!all.contains(Word), qPrintable(open.fileName()));
            }
    QVERIFY(looked > 0);
    for (const QByteArray &folder : {m_world->at("config"), m_world->at("state"), m_world->at("disk"), QFile::encodeName(Engine::cache())}) {
        QDirIterator all(QFile::decodeName(folder), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (all.hasNext()) {
            const QString name = all.next();
            QVERIFY2(!m_world->read(QFile::encodeName(name)).contains(Word), qPrintable(name));
        }
    }
}

void tst_service::killed() // at any moment, the service or restic. The next run goes on, and what is there is whole
{
    const int times = qMax(3, qEnvironmentVariableIntValue("MANY"));
    World &w = *m_world;
    QRandomGenerator random(quint32(qEnvironmentVariableIntValue("SEED")) + 42);
    made();
    m_service.reset();
    QHash<QString, QMap<QByteArray, QByteArray>> pictures; // how the home folder was in each good one
    QProcess child;
    const auto run = [&] {
        child.setProcessChannelMode(QProcess::ForwardedChannels);
        child.start(QCoreApplication::applicationFilePath(), {u"--service"_s, QFile::decodeName(w.at(""))});
        QVERIFY(QTest::qWaitFor([] { return QDBusConnection::sessionBus().interface()->isServiceRegistered(Name).value(); }, 10'000));
    };
    int cut = 0, went = 0;
    qint64 usual = 4000;
    for (int i = 0; i < times; ++i) {
        for (int k = 0; k < 4; ++k)
            w.write("home/file " + QByteArray::number(random.bounded(12)), World::noise(3'000'000 + 4 * int(random.bounded(200'000)), random.generate()));
        const auto picture = World::picture(w.at("home"));
        run();
        QElapsedTimer clock;
        clock.start();
        call(u"Backup"_s);
        QTest::qWait(int(random.bounded(quint32(usual))));
        const int whom = random.bounded(3);
        if (state()["job"_L1].toObject().isEmpty())
            ++went; // it was done before
        else {
            ++cut;
            if (whom != 1) // restic
                for (const QString &pid : QDir(u"/proc"_s).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                    QFile name(u"/proc/"_s + pid + u"/comm"_s);
                    if (name.open(QIODevice::ReadOnly) && name.readAll().trimmed() == "restic")
                        ::kill(pid.toInt(), SIGKILL);
                }
        }
        if (whom != 0) { // the service, too
            child.kill();
            child.waitForFinished();
            QTRY_VERIFY(!QDBusConnection::sessionBus().interface()->isServiceRegistered(Name).value());
            run();
        }
        QVERIFY(rests());
        clock.start();
        call(u"Backup"_s); // the next one
        QVERIFY(rests());
        usual = qMax<qint64>(500, clock.elapsed());
        const QJsonObject now = state();
        QVERIFY2(now["problem"_L1].toObject().isEmpty() && now["last"_L1]["result"_L1].toString().isEmpty(), qPrintable(json(now)));
        pictures[now["goodId"_L1].toString()] = picture;
        child.terminate();
        child.waitForFinished();
        QTRY_VERIFY(!QDBusConnection::sessionBus().interface()->isServiceRegistered(Name).value());
    }
    qInfo("%d cut off, %d were done before", cut, went);
    w.plan = Plan::from(QJsonDocument::fromJson(w.read(w.at("config/plan.json"))).object());
    GOOD(w.work().check(1)); // every byte
    QCOMPARE(QDir(QFile::decodeName(w.at("disk/locks"))).entryList(QDir::Files).size(), 0);
    int compared = 0;
    for (const QJsonValue &one : w.work().snapshots(false)["snapshots"_L1].toArray()) {
        const QString id = one["id"_L1].toString();
        if (!pictures.contains(id))
            continue;
        const QByteArray to = w.at("back ") + QByteArray::number(++compared);
        QVERIFY(QDir().mkdir(QFile::decodeName(to)));
        GOOD(w.restore(id, {w.at("home")}, u"fill"_s, to));
        auto was = pictures[id], is = World::picture(to);
        was.remove(""), is.remove("");
        QCOMPARE(World::differ(was, is), QByteArray());
    }
    QVERIFY(compared > 0);
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (argc == 3 && QByteArray(argv[1]) == "--service") {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        Service service(around(argv[2], std::make_shared<Purse>()));
        if (!service.claim())
            return 1;
        service.start();
        return app.exec();
    }
    tst_service test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_service.moc"
