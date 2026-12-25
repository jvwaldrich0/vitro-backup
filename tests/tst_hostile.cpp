// SPDX-License-Identifier: GPL-3.0-or-later
// A repository that somebody made to do harm: whatever it holds, nothing is written outside of the chosen folder.
#undef QT_NO_CAST_FROM_ASCII
#include "world.h"
#include "forge.h"

class tst_hostile : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { NEEDS_ENGINE; }
    void names_data();
    void names();
    void walled();
    void deep();
    void lies();
    void noise();
};

static QString only(World &w)
{
    const QJsonObject all = w.work().snapshots(true);
    return all["snapshots"][0]["id"].toString();
}

void tst_hostile::names_data()
{
    QTest::addColumn<QString>("kind");
    for (const char *kind : {"honest", "up", "absolute", "slash", "dot", "dots", "empty", "nul", "link then folder", "folder then link", "link then file", "through a link", "device"})
        QTest::newRow(kind) << QString(kind);
}

void tst_hostile::names()
{
    QFETCH(QString, kind);
    World w;
    w.write("outside/mine", "untouched");
    w.write("home/there", "untouched");
    w.write("elsewhere/x", "");
    const QString outside = QFile::decodeName(w.at("outside"));
    {
        Forge forge(QFile::decodeName(w.at("disk")), "correct horse battery");
        const QString evil = forge.file("evil");
        const QJsonObject file{{"content", QJsonArray{evil}}, {"size", 4}};
        const auto folder = [&](const QString &name, const QJsonArray &nodes) { return Forge::node(name, "dir", {{"subtree", forge.tree(nodes)}}); };
        const auto to = [&](const QString &name, const QString &target) { return Forge::node(name, "symlink", {{"linktarget", target}}); };
        QJsonArray inner;
        if (kind == "up")
            inner = {Forge::node("../../../outside/mine", "file", file), Forge::node("../mine", "file", file)};
        else if (kind == "absolute")
            inner = {Forge::node(outside + "/mine", "file", file)};
        else if (kind == "slash")
            inner = {to("a", outside), Forge::node("a/mine", "file", file)};
        else if (kind == "dot")
            inner = {folder(".", {Forge::node("mine", "file", file)})};
        else if (kind == "dots")
            inner = {folder("..", {folder("..", {folder("outside", {Forge::node("mine", "file", file)})})})};
        else if (kind == "empty")
            inner = {folder("", {Forge::node("mine", "file", file)})};
        else if (kind == "nul")
            inner = {Forge::node("a\\x00b", "file", file), Forge::node("..\\x00", "dir", {{"subtree", forge.tree({Forge::node("mine", "file", file)})}})};
        else if (kind == "link then folder")
            inner = {to("a", outside), folder("a", {Forge::node("mine", "file", file), Forge::node("new", "file", file)})};
        else if (kind == "folder then link")
            inner = {folder("a", {Forge::node("mine", "file", file), Forge::node("new", "file", file)}), to("a", outside)};
        else if (kind == "link then file")
            inner = {to("a", outside + "/mine"), Forge::node("a", "file", file)};
        else if (kind == "through a link")
            inner = {to("a", outside), folder("b", {to("c", "../a/mine"), Forge::node("d", "file", file)})};
        else if (kind == "device")
            inner = {Forge::node("a", "dev", {{"device", 259}}), Forge::node("b", "chardev", {{"device", 259}}), Forge::node("c", "socket")};
        else
            inner = {Forge::node("good", "file", file)};
        forge.snapshot(forge.tree({folder("evil", inner), Forge::node("plain", "file", file)}), "/");
    }
    const auto before = World::picture(w.at("outside")), home = World::picture(w.at("home"));
    const QString id = only(w);
    QVERIFY(!id.isEmpty());
    for (const QByteArray &path : QByteArrayList{"/evil", "/plain"})
        for (const char *way : {"beside", "fill", "replace"}) {
            const QByteArray into = w.at("elsewhere/") + way + path.sliced(1);
            QVERIFY(QDir().mkdir(QFile::decodeName(into)));
            if (path == "/plain" && way == QByteArray("fill"))
                continue;
            const QJsonObject out = w.restore(id, {path}, way, into);
            if (path == "/plain" || kind == "honest") {
                GOOD(out);
                QCOMPARE(w.read(into + (path == "/plain" ? "/plain" : way == QByteArray("fill") ? "/good" : "/evil/good")), QByteArray("evil"));
            }
        }
    w.work().browse(id, "/evil");
    w.work().browse(id, "/evil/..");
    w.work().compare(id, "/evil");
    w.work().search("mine");
    QCOMPARE(World::differ(before, World::picture(w.at("outside"))), QByteArray());
    QCOMPARE(World::differ(home, World::picture(w.at("home"))), QByteArray());
    QCOMPARE(QDir(QFile::decodeName(w.at(""))).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), (QStringList{"disk", "elsewhere", "home", "outside"}));
    QDirIterator all(QFile::decodeName(w.at("elsewhere")), QDir::AllEntries | QDir::System | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (all.hasNext()) {
        struct stat s;
        QCOMPARE(lstat(QFile::encodeName(all.next()).constData(), &s), 0);
        QVERIFY(!S_ISBLK(s.st_mode) && !S_ISCHR(s.st_mode));
    }
}

void tst_hostile::walled() // even a restic that wanted to couldn't write anywhere else
{
    World w;
    w.write("home/a", "1");
    QVERIFY(w.create());
    const QString id = w.backup()["snapshot"].toString();
    QVERIFY(QDir().mkdir(QFile::decodeName(w.at("only"))) && QDir().mkdir(QFile::decodeName(w.at("not here"))));
    const Held::Fd only(open(w.at("only").constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    const auto restore = [&](const QByteArray &to) {
        const auto reach = Targets::reach(w.plan.target, {});
        return Engine::run(reach.place, w.password, {.words = {"restore", "--no-lock", id.toLatin1() + ':' + w.at("home"), "--target", to}, .only = only});
    };
    QVERIFY(!restore(w.at("not here/x")).ok());
    QVERIFY(!restore("/dev/shm/vitro-backup-test").ok());
    QVERIFY(!QFile::exists("/dev/shm/vitro-backup-test"));
    QVERIFY(QDir(QFile::decodeName(w.at("not here"))).isEmpty());
    QVERIFY(restore(QByteArray(Engine::Only) + "in").ok());
    QCOMPARE(w.read(w.at("only/in/a")), QByteArray("1"));
}

void tst_hostile::deep() // folders in folders, more than a path or a stack holds
{
    World w;
    {
        Forge forge(QFile::decodeName(w.at("disk")), "correct horse battery");
        QString tree = forge.tree({});
        for (int i = 0; i < 3000; ++i)
            tree = forge.tree({Forge::node("d", "dir", {{"subtree", tree}})});
        forge.snapshot(forge.tree({Forge::node("plain", "file", {{"content", QJsonArray{forge.file("x")}}, {"size", 1}}), Forge::node("top", "dir", {{"subtree", tree}})}), "/");
    }
    const QString id = only(w);
    QVERIFY(QDir().mkdir(QFile::decodeName(w.at("into"))));
    w.restore(id, {"/top"}, "folder", w.at("into")); // however it ends
    w.work().compare(id, "/top");
    GOOD(w.restore(id, {"/plain"}, "folder", w.at("into")));
    QCOMPARE(w.read(w.at("into/plain")), QByteArray("x"));
    for (const QString &name : QDir(QFile::decodeName(w.at("into"))).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot))
        QVERIFY2(!name.startsWith(".vitro-backup-"), qPrintable(name)); // and what it left can be taken away
}

void tst_hostile::lies() // sizes, times and types that aren't true
{
    World w;
    {
        Forge forge(QFile::decodeName(w.at("disk")), "correct horse battery");
        const QString x = forge.file("x");
        const auto file = [&](qint64 size, const char *time = "2026-01-01T00:00:00Z") { return QJsonObject{{"content", QJsonArray{x}}, {"size", size}, {"mtime", time}}; };
        forge.snapshot(forge.tree({ // in this order, or restic takes none of it
                           Forge::node("\\x1b[31mred\\n", "file", file(1)),
                           Forge::node("folder", "dir", {{"subtree", QString(64, 'b')}}),
                           Forge::node("huge", "file", file(4'000'000'000'000'000'000)),
                           Forge::node("minus", "file", file(0)),
                           Forge::node("never", "file", file(1, "0001-01-01T00:00:00Z")),
                           Forge::node("nothing", "file", {{"content", QJsonArray{QString(64, 'a')}}, {"size", 5}}),
                           Forge::node("what", "nonsense"),
                           Forge::node("when", "file", file(1, "9999-12-31T23:59:59Z")),
                       }),
            "/", "2999-01-01T00:00:00Z");
    }
    const QString id = only(w);
    const QJsonObject list = w.work().browse(id, "/");
    GOOD(list);
    QCOMPARE(list["entries"].toArray().size(), 8);
    for (const QJsonValue &one : list["entries"].toArray())
        QVERIFY2(!one["name"].toString().contains(QChar(27)) && !one["name"].toString().contains('\n'), "a name with orders for a terminal");
    QVERIFY(QDir().mkdir(QFile::decodeName(w.at("into"))));
    for (const char *path : {"/huge", "/minus", "/when", "/never", "/what", "/nothing", "/folder"})
        w.restore(id, {path}, "folder", w.at("into"));
    QVERIFY(!QFile::exists(QFile::decodeName(w.at("into/nothing")))); // it doesn't pretend to be whole
    w.work().compare(id, "/");
}

void tst_hostile::noise() // answers that aren't what they should be, and files that are none
{
    World w;
    w.write("home/a", "1");
    QVERIFY(w.create());
    GOOD(w.backup());
    for (const char *folder : {"disk/snapshots", "disk/index", "disk/keys"}) {
        const QString path = QFile::decodeName(w.at(folder));
        for (const QString &name : QDir(path).entryList(QDir::Files)) {
            QFile file(path + '/' + name);
            file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
            const QByteArray was = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
            file.close();
            for (const QByteArray &now : {QByteArray(), was.first(was.size() / 2), World::noise(4096)}) {
                QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
                file.write(now);
                file.close();
                QVERIFY(!resultOf(w.work().check(1)).isEmpty());
                w.work().snapshots(false);
            }
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write(was);
            file.close();
        }
    }
    GOOD(w.work().check(1));
}

QTEST_GUILESS_MAIN(tst_hostile)
#include "tst_hostile.moc"
