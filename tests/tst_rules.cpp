// SPDX-License-Identifier: GPL-3.0-or-later
// Decisions and the reading of folders: all that needs no engine.
#include "vault.h"
#include "world.h"

#include <sys/socket.h>
#include <sys/un.h>

class tst_rules : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void text();
    void besides();
    void when();
    void lateness();
    void shrunk();
    void leaving();
    void plan();
    void surveyed();
    void sinceThen();
    void databases();
    void reached();
    void described();
    void insides();
    void hosts();
    void judged();
    void secret();
};

constexpr qint64 Now = 1'790'000'000'000;

void tst_rules::text()
{
    const QByteArray odd("a/\xff\n %41\"\\\x01\xc3\xa9\xf0\x9f\x98\x80");
    QCOMPARE(Text::unpack(Text::pack(odd)), odd);
    QCOMPARE(Text::name("a\nb\x1b[31m\xe2\x80\xae"), u"a␊b␛[31m<U+202E>"_s);
    QCOMPARE(Text::lossy("a\xff\xc3\xa9\xe2\x82"), QByteArray("a\xef\xbf\xbd\xc3\xa9\xef\xbf\xbd\xef\xbf\xbd"));
    QCOMPARE(Text::unquote(u"a\\n\\xff\\\\\\\"\\u00e9\\U0001f600é"_s), QByteArray("a\n\xff\\\"\xc3\xa9\xf0\x9f\x98\x80\xc3\xa9"));
    QCOMPARE(Text::literal("/a*[b]?\\"), QByteArray("/a\\*\\[b\\]\\?\\\\"));
}

void tst_rules::besides()
{
    const QDateTime time(QDate(2026, 12, 24), QTime(9, 5));
    QCOMPARE(Placing::beside("letter.txt", time, {}, 1), QByteArray("letter (2026-12-24 09.05).txt"));
    QCOMPARE(Placing::beside("a.tar.gz", time, {}, 2), QByteArray("a (2026-12-24 09.05, 2).tar.gz"));
    QCOMPARE(Placing::beside(".bashrc", time, "replaced", 1), QByteArray(".bashrc (replaced 2026-12-24 09.05)"));
    for (const QByteArray &name : {QByteArray(255, 'n'), QByteArray("\xc3\xa9").repeated(127), QByteArray(250, 'n') + ".txt", QByteArray(255, '\xff')}) {
        const QByteArray out = Placing::beside(name, time, "replaced", 12);
        QVERIFY(out.size() <= 255 && out != name);
        QVERIFY(QString::fromUtf8(out).contains(QChar(0xfffd)) == name.contains('\xff') || name.contains('\xff'));
    }
}

void tst_rules::when()
{
    using namespace Policy;
    QCOMPARE(next(0, {}, Now), 0); // never by itself
    QCOMPARE(next(24, {.since = Now - 5}, Now), Now - 5); // the first one at once
    const qint64 daily = next(24, {.good = Now, .tried = Now, .since = 1}, Now);
    QVERIFY(daily > Now + 22 * Hour && daily <= Now + 24 * Hour);
    QVERIFY(next(1, {.good = Now, .tried = Now}, Now) > Now + 50 * 60'000);
    QVERIFY(next(24, {.good = Now + 40 * Day, .tried = Now + 40 * Day}, Now) <= Now); // the clock was set back
    // after a failure it tries again soon, then less often, but once a day at least
    qint64 before = 0;
    for (int failures = 1; failures < 40; ++failures) {
        const qint64 wait = next(24, {.good = Now - 3 * Day, .tried = Now, .failures = failures}, Now) - Now;
        QVERIFY(wait > 50 * 60'000 && wait <= Day && wait >= before);
        before = wait;
    }
    QVERIFY(next(24 * 7, {.good = Now - 30 * Day, .tried = Now, .failures = 30}, Now) <= Now + Day);
}

void tst_rules::lateness()
{
    using namespace Policy;
    QVERIFY(!late(24, {.good = Now - 2 * Day}, Now));
    QVERIFY(late(24, {.good = Now - 4 * Day}, Now));
    QVERIFY(late(1, {.good = Now - 25 * Hour}, Now));
    QVERIFY(!late(24 * 7, {.good = Now - 13 * Day}, Now) && late(24 * 7, {.good = Now - 15 * Day}, Now));
    QVERIFY(!late(0, {.good = Now - 400 * Day}, Now));
    QVERIFY(late(24, {.since = Now - 4 * Day}, Now)); // there never was one
}

void tst_rules::shrunk()
{
    QVERIFY(!Policy::shrunk(100, 1e9, 0, 0)); // the first one
    QVERIFY(!Policy::shrunk(60, 6e8, 100, 1e9));
    QVERIFY(Policy::shrunk(40, 1e9, 100, 1e9));
    QVERIFY(Policy::shrunk(100, 4e8, 100, 1e9));
    QVERIFY(!Policy::shrunk(1, 10, 3, 100)); // too few to say anything
}

void tst_rules::leaving()
{
    const auto one = [](const QString &id, qint64 time, bool complete) {
        Snapshot s;
        s.id = id;
        s.time = time;
        if (complete)
            s.tags << u"complete"_s;
        return s;
    };
    const QList<Snapshot> all{one(u"e"_s, Now, true), one(u"d"_s, Now - Policy::Day, false), one(u"c"_s, Now - 2 * Policy::Day, true), one(u"b"_s, Now - 40 * Policy::Day, false), one(u"a"_s, Now - 50 * Policy::Day, true)};
    QString refused;
    QCOMPARE(Policy::leaving(all, {u"a"_s, u"c"_s}, u"e"_s, Now, &refused), (QStringList{u"c"_s, u"b"_s, u"a"_s}));
    QCOMPARE(refused, QString());
    QCOMPARE(Policy::leaving(all, {u"a"_s, u"c"_s, u"d"_s, u"e"_s}, u"e"_s, Now, &refused).contains(u"e"_s), false); // whatever the rules say
    QCOMPARE(Policy::leaving(all, {u"a"_s}, {}, Now, &refused), QStringList()); // no good one is known
    QCOMPARE(Policy::leaving(all, {u"a"_s}, u"gone"_s, Now, &refused), QStringList());
    QCOMPARE(Policy::leaving(all, {u"a"_s}, u"c"_s, Now, &refused), QStringList()); // a newer one that isn't known
    QCOMPARE(refused, u"clock"_s);
    refused.clear();
    QCOMPARE(Policy::leaving(all, {u"a"_s}, u"e"_s, Now - 30 * Policy::Day, &refused), QStringList()); // backups of the future
    QCOMPARE(refused, u"clock"_s);
}

void tst_rules::plan()
{
    Plan plan = Plan::usual("/home/ana");
    plan.id = Plan::fresh();
    plan.target = {.kind = Target::Disk, .path = "a b\xff", .source = u"1234-ABCD"_s, .label = u"Stick"_s};
    plan.excluded << "/home/ana/x\n";
    plan.hours = 168;
    plan.keep = {1, 2, 3, 4};
    QCOMPARE(Plan::from(plan.json()).json(), plan.json());
    QVERIFY(plan.made() && !Plan::from({}).made());
    const Plan odd = Plan::from({{"id"_L1, "../../x"_L1}, {"hours"_L1, -5}, {"sources"_L1, QJsonArray{"relative"_L1, "/a/../etc"_L1, "/fine/"_L1, "/fine"_L1, 7}}, {"keep"_L1, QJsonObject{{"daily"_L1, 0}, {"weekly"_L1, -3}, {"monthly"_L1, 1e9}}}});
    QCOMPARE(odd.id, QString());
    QCOMPARE(odd.hours, 0);
    QCOMPARE(odd.sources, QByteArrayList{"/fine"});
    QCOMPARE(odd.keep.daily, 1); // something always stays
    QCOMPARE(odd.keep.weekly, 0);
    QCOMPARE(odd.keep.monthly, 1000);
}

void tst_rules::surveyed()
{
    World w;
    w.fill();
    w.write("home/.cache/thing", QByteArray(1000, 'c'));
    w.write("home/.local/share/Trash/files/old", QByteArray(500, 't'));
    w.write("home/.local/share/flatpak/app", "f");
    w.write("home/.var/app/org.example.App/cache/x", "x");
    w.write("home/.var/app/org.example.App/data/x", "kept");
    w.write("home/build/CACHEDIR.TAG", "Signature: 8a477f597d28d172789f06886806bc55\n");
    w.write("home/build/big", "b");
    w.write("home/fake/CACHEDIR.TAG", "something else");
    w.write("home/vm/disk.qcow2", QByteArray(2000, 'v'));
    w.write("home/other/config", "");
    for (const char *name : {"keys", "snapshots", "index", "data"})
        w.write(QByteArray("home/other/") + name + "/x", "");
    w.write("behind/x", "");
    symlink(w.at("behind").constData(), w.at("home/Music").constData());
    const int socket = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_un name{.sun_family = AF_UNIX, .sun_path = {}};
    qstrncpy(name.sun_path, w.at("home/socket").constData(), sizeof name.sun_path);
    QCOMPARE(bind(socket, reinterpret_cast<const sockaddr *>(&name), sizeof name), 0);
    close(socket);

    Survey::Wanted wanted{.sources = {w.at("home")}, .excluded = {w.at("home/run.sh")}, .home = w.at("home"), .repository = {}, .machines = true};
    const auto why = [&](const Survey &survey) {
        QMap<QByteArray, QString> out;
        for (const Survey::Left &one : survey.left)
            out[one.path.sliced(w.at("home/").size())] = one.why;
        return out;
    };
    const Survey some = Survey::look(wanted);
    QCOMPARE(why(some), (QMap<QByteArray, QString>{{".cache", u"cache"_s}, {".local/share/Trash", u"trash"_s}, {".local/share/flatpak", u"flatpak"_s}, {".var/app/org.example.App/cache", u"cache"_s}, {"build", u"cache"_s}, {"vm/disk.qcow2", u"machine"_s}, {"other", u"backup"_s}, {"run.sh", u"chosen"_s}, {"Music", u"link"_s}}));
    for (const Survey::Left &one : some.left)
        if (one.why == "trash"_L1)
            QCOMPARE(one.bytes, 500); // how much that is, is said too
    QVERIFY(!some.keeps(w.at("home/.cache/thing")) && some.keeps(w.at("home/.cachefile")) && !some.keeps(w.at("else")) && some.keeps(w.at("home/Music")));
    QVERIFY(some.unreadable.isEmpty() && !some.patterns().contains(w.at("home/Music")));
    // nothing of it without these rules, but backups are never put into backups
    wanted.caches = wanted.trash = wanted.flatpaks = wanted.machines = false;
    wanted.excluded.clear();
    const Survey all = Survey::look(wanted);
    QCOMPARE(why(all), (QMap<QByteArray, QString>{{"other", u"backup"_s}, {"Music", u"link"_s}}));
    QCOMPARE(all.machines, 2000);
    QVERIFY(all.bytes > some.bytes + 3000);
    wanted.sources << w.at("nowhere");
    QCOMPARE(Survey::look(wanted).missing, QByteArrayList{w.at("nowhere")});
}

void tst_rules::sinceThen()
{
    World w;
    w.write("home/old", "1");
    QTest::qWait(30);
    timespec time;
    clock_gettime(CLOCK_REALTIME_COARSE, &time);
    w.write("home/new", "2");
    QCOMPARE(Survey::look({.sources = {w.at("home")}, .excluded = {}, .home = w.at("home"), .repository = {}}, nullptr, nullptr, time.tv_sec * 1'000'000'000LL + time.tv_nsec).changed, QByteArrayList{w.at("home/new")});
}

void tst_rules::databases()
{
    World w;
    w.write("home/history.sqlite", QByteArray("SQLite format 3\0", 16) + QByteArray(100, 'x'));
    w.write("home/letter", "hello");
    const Held::Fd open1(open(w.at("home/history.sqlite").constData(), O_RDWR | O_CLOEXEC)), open2(open(w.at("home/letter").constData(), O_RDWR | O_CLOEXEC));
    const Survey survey = Survey::look({.sources = {w.at("home")}, .excluded = {}, .home = w.at("home"), .repository = {}});
    const QList<Busy> busy = ::databases(survey);
    QCOMPARE(busy.size(), 1);
    QCOMPARE(busy.first().path, w.at("home/history.sqlite"));
    QVERIFY(busy.first().program.startsWith("tst_rules"_L1));
}

// a computer of its own: "/dev/a1" is a disk with the UUID 1234, mounted on "stick" or not
static Mounts table(World &w, bool mounted, const QByteArray &source = {})
{
    QDir().mkpath(QFile::decodeName(w.at("uuid")));
    QDir().mkpath(QFile::decodeName(w.at("stick/deep")));
    w.write("dev/a1", "");
    symlink(w.at("dev/a1").constData(), w.at("uuid/1234").constData());
    struct statx s;
    statx(AT_FDCWD, w.at("stick").constData(), 0, STATX_MNT_ID, &s);
    w.write("table", "1 0 0:1 / / rw - tmpfs none rw\n" + (mounted ? QByteArray::number(quint64(s.stx_mnt_id)) + " 1 8:1 / " + w.at("stick") + " rw,relatime shared:1 - ext4 " + (source.isEmpty() ? w.at("dev/a1") : source) + " rw\n" : QByteArray()));
    return {.table = w.at("table"), .uuids = w.at("uuid"), .labels = w.at("nolabels"), .blocks = w.at("noblocks")};
}

void tst_rules::reached()
{
    World w;
    const Target disk{.kind = Target::Disk, .path = "deep", .source = u"1234"_s};
    QCOMPARE(Targets::reach(disk, table(w, false)).waits, u"disk"_s); // the empty folder is there, the disk isn't
    const Targets::Reach reach = Targets::reach(disk, table(w, true));
    QCOMPARE(reach.waits, QString());
    QCOMPARE(reach.path, w.at("stick/deep"));
    QCOMPARE(Targets::reach(disk, table(w, true, "/dev/other")).waits, u"disk"_s); // another disk in its place
    QCOMPARE(Targets::reach({.kind = Target::Disk, .path = "gone", .source = u"1234"_s}, table(w, true)).waits, u"disk"_s);
    QCOMPARE(Targets::reach({.kind = Target::Disk, .path = "deep", .source = u"../uuid/1234"_s}, table(w, true)).waits, u"disk"_s);
    const Target folder{.kind = Target::Folder, .path = w.at("stick"), .source = u"//server/share"_s};
    QCOMPARE(Targets::reach(folder, table(w, true, "//server/share")).waits, QString());
    QCOMPARE(Targets::reach(folder, table(w, false)).waits, u"folder"_s); // the share isn't mounted
}

void tst_rules::described()
{
    World w;
    const Mounts mounts = table(w, true);
    const Target disk = Targets::describe(w.at("stick/deep/"), mounts);
    QCOMPARE(disk.kind, Target::Disk);
    QCOMPARE(disk.source, u"1234"_s);
    QCOMPARE(disk.path, QByteArray("deep"));
    QCOMPARE(Targets::describe(w.at("home"), mounts).kind, Target::Folder);
}

void tst_rules::insides()
{
    World w;
    w.write("home/deep/er/x", "");
    symlink(w.at("home/deep").constData(), w.at("way in").constData());
    const auto inside = [&](const char *folder) { return Targets::inside(Held::Fd(open(w.at(folder).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)), w.at("home")); };
    QVERIFY(inside("home") && inside("home/deep/er") && inside("way in"));
    QVERIFY(!inside("disk"));
    QVERIFY(Targets::same(w.at("disk"), w.at("home"), {}));
}

void tst_rules::hosts()
{
    const auto good = [](const QString &host, const QString &user = {}, const QByteArray &path = "/backup") { return Targets::plausible({.kind = Target::Sftp, .path = path, .user = user, .host = host}); };
    QVERIFY(good(u"nas.local"_s) && good(u"192.168.0.2"_s, u"ana"_s) && good(u"[fe80::1%eth0]"_s));
    QVERIFY(!good(u"-oProxyCommand=evil"_s) && !good(u"nas"_s, u"-l"_s) && !good(u"a b"_s) && !good(u"a;b"_s) && !good(u"a'b"_s) && !good(u"nas\nx"_s) && !good({}) && !good(u"nas"_s, {}, "relative") && !good(u"nas"_s, {}, "/a\nb"));
    const QByteArrayList words = Targets::ssh({.kind = Target::Sftp, .path = "/x", .user = u"ana"_s, .host = u"nas"_s, .port = 2222});
    QVERIFY(words.contains("-oStrictHostKeyChecking=yes") && words.contains("-oBatchMode=yes"));
}

void tst_rules::judged()
{
    using namespace Engine;
    QCOMPARE(judge(0, "no space left on device"), Fine);
    QCOMPARE(judge(12, {}), WrongPassword);
    QCOMPARE(judge(11, {}), Engine::Locked);
    QCOMPARE(judge(10, {}), NoRepository);
    QCOMPARE(judge(3, {}), Partial);
    QCOMPARE(judge(1, "write: no space left on device"), Full);
    QCOMPARE(judge(1, "read: input/output error"), Gone);
    QCOMPARE(judge(1, "Host key verification failed."), HostKey);
    QCOMPARE(judge(1, "Permission denied (publickey,password)."), Refused);
    QCOMPARE(judge(1, "ssh: connect to host x port 22: Connection refused"), Network);
    QCOMPARE(judge(1, "Fatal: repository contains errors"), Damaged);
    QCOMPARE(judge(1, "who knows"), Other);
    QVERIFY(word(Fine).isEmpty() && !word(Other).isEmpty());
}

void tst_rules::secret()
{
    int ends[2];
    QCOMPARE(pipe2(ends, O_CLOEXEC), 0);
    QCOMPARE(write(ends[1], " my word\n", 9), 9);
    close(ends[1]);
    const Password password = Secret::read(ends[0]);
    QVERIFY(password);
    QCOMPARE(QByteArray(password->data(), qsizetype(password->size())), QByteArray("my word"));
}

QTEST_GUILESS_MAIN(tst_rules)
#include "tst_rules.moc"
