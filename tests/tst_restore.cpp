// SPDX-License-Identifier: GPL-3.0-or-later
// Backups with the real engine, and above all what comes back out of them.
#include "world.h"

#include <QProcess>
#include <csignal>
#include <linux/fs.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/statvfs.h>
#include <sys/un.h>
#include <thread>

using namespace Qt::StringLiterals;

class tst_restore : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { NEEDS_ENGINE; }
    void everything();
    void beside();
    void replaced();
    void readOnlyFolder();
    void fill();
    void oddNames();
    void elsewhere();
    void nothingLeftBehind();
    void cutOff();
    void unreadable();
    void vanishedAndChanged();
    void wrongPassword();
    void plainEngine();
    void compared();
    void searched();
    void damaged();
    void hole();
    void missingPack();
    void repaired();
    void locks();
    void cleaned();
    void stopped();
    void fullTarget();
    void fullDestination();
    void goneTarget();
};

void tst_restore::everything()
{
    World w;
    w.fill();
    QVERIFY(w.create());
    const auto before = World::picture(w.at("home"), true);
    const QJsonObject backup = w.backup();
    GOOD(backup);
    QCOMPARE(backup["unreadableCount"_L1].toInt(), 0);
    QVERIFY(backup["marked"_L1].toBool());
    QCOMPARE(World::differ(before, World::picture(w.at("home"), true)), QByteArray()); // the original wasn't touched
    // another computer: nothing but the target and the password
    QDir(Engine::cache()).removeRecursively();
    QDir().mkpath(Engine::cache() + u"/tmp"_s);
    QVERIFY(QDir().mkdir(QFile::decodeName(w.at("new"))));
    const QString id = backup["snapshot"_L1].toString();
    const QJsonObject out = w.restore(id, {w.at("home")}, u"fill"_s, w.at("new"));
    GOOD(out);
    QCOMPARE(out["rest"_L1].toString(), QString());
    auto was = before, is = World::picture(w.at("new"), true);
    was.remove(""), is.remove(""); // the home folder itself was there before
    QCOMPARE(World::differ(was, is), QByteArray());
    struct stat s;
    QCOMPARE(lstat(w.at("new/sparse").constData(), &s), 0);
    QCOMPARE(qint64(s.st_size), 80'000'000);
    QVERIFY2(s.st_blocks * 512 < 5'000'000, "the empty parts take room now");
}

void tst_restore::beside()
{
    World w;
    w.fill();
    QVERIFY(w.create());
    const QString id = w.backup()["snapshot"_L1].toString();
    w.write("home/letter.txt", "Changed since then\n");
    const auto before = World::picture(w.at("home/Pictures"));
    const QJsonObject file = w.restore(id, {w.at("home/letter.txt")}, u"beside"_s);
    GOOD(file);
    const QByteArray to = Text::unpack(file["places"_L1][0].toString());
    QCOMPARE(w.read(w.at("home/letter.txt")), QByteArray("Changed since then\n"));
    QCOMPARE(w.read(to), QByteArray("Dear Ana,\n"));
    QVERIFY2(to.startsWith(w.at("home/letter (2025-")) && to.endsWith(").txt"), to.constData());
    // once more: another name again
    const QByteArray second = Text::unpack(w.restore(id, {w.at("home/letter.txt")}, u"beside"_s)["places"_L1][0].toString());
    QVERIFY(second != to && w.read(second) == "Dear Ana,\n" && w.read(to) == "Dear Ana,\n");
    const QJsonObject folder = w.restore(id, {w.at("home/Pictures")}, u"beside"_s);
    GOOD(folder);
    QCOMPARE(World::differ(before, World::picture(w.at("home/Pictures"))), QByteArray());
    auto was = before, is = World::picture(Text::unpack(folder["places"_L1][0].toString()));
    was.remove("/hard link"), is.remove("/hard link"); // it has only one of its names in there
    QCOMPARE(World::differ(was, is), QByteArray());
    // what was deleted comes back under its own name
    QVERIFY(QFile::remove(QFile::decodeName(w.at("home/run.sh"))));
    QCOMPARE(Text::unpack(w.restore(id, {w.at("home/run.sh")}, u"beside"_s)["places"_L1][0].toString()), w.at("home/run.sh"));
}

void tst_restore::replaced()
{
    World w;
    w.fill();
    QVERIFY(w.create());
    const QString id = w.backup()["snapshot"_L1].toString();
    const auto old = World::picture(w.at("home/Pictures"));
    w.write("home/Pictures/one.jpg", "edited");
    w.write("home/Pictures/three.jpg", "made since then");
    const auto edited = World::picture(w.at("home/Pictures"));
    const QJsonObject out = w.restore(id, {w.at("home/Pictures")}, u"replace"_s);
    GOOD(out);
    QCOMPARE(Text::unpack(out["places"_L1][0].toString()), w.at("home/Pictures"));
    auto was = old, is = World::picture(w.at("home/Pictures"));
    was.remove("/hard link"), is.remove("/hard link");
    QCOMPARE(World::differ(was, is), QByteArray());
    const QByteArray kept = Text::unpack(out["kept"_L1][0].toString());
    QVERIFY2(kept.startsWith(w.at("home/Pictures (replaced ")), kept.constData());
    QCOMPARE(World::differ(edited, World::picture(kept)), QByteArray()); // nothing of what was there is lost
    // a file in the place of a folder, too
    QVERIFY(QFile::remove(QFile::decodeName(w.at("home/run.sh"))) && QDir().mkdir(QFile::decodeName(w.at("home/run.sh"))));
    GOOD(w.restore(id, {w.at("home/run.sh")}, u"replace"_s));
    QCOMPARE(w.read(w.at("home/run.sh")), QByteArray("#!/bin/sh\n"));
}

void tst_restore::readOnlyFolder() // a folder that can't be written to can only be moved with a trick
{
    World w;
    w.fill();
    QVERIFY(w.create());
    const QString id = w.backup()["snapshot"_L1].toString();
    const auto before = World::picture(w.at("home/closed folder"));
    const QJsonObject beside = w.restore(id, {w.at("home/closed folder")}, u"beside"_s);
    GOOD(beside);
    QCOMPARE(World::differ(before, World::picture(Text::unpack(beside["places"_L1][0].toString()))), QByteArray());
    const QJsonObject replaced = w.restore(id, {w.at("home/closed folder")}, u"replace"_s);
    GOOD(replaced);
    QCOMPARE(World::differ(before, World::picture(w.at("home/closed folder"))), QByteArray());
    QCOMPARE(World::differ(before, World::picture(Text::unpack(replaced["kept"_L1][0].toString()))), QByteArray());
}

void tst_restore::fill()
{
    World w;
    w.fill();
    QVERIFY(w.create());
    const QString id = w.backup()["snapshot"_L1].toString();
    w.write("home/letter.txt", "newer");
    QVERIFY(QFile::remove(QFile::decodeName(w.at("home/Pictures/two.jpg"))));
    QVERIFY(QFile::remove(QFile::decodeName(w.at("home/private"))));
    // a link where a folder was: nothing may go through it
    QVERIFY(QDir(QFile::decodeName(w.at("home/empty folder"))).removeRecursively());
    QDir().mkpath(QFile::decodeName(w.at("outside")));
    symlink(w.at("outside").constData(), w.at("home/empty folder").constData());
    const QJsonObject out = w.restore(id, {w.at("home")}, u"fill"_s);
    GOOD(out);
    QCOMPARE(w.read(w.at("home/letter.txt")), QByteArray("newer"));
    QCOMPARE(w.read(w.at("home/Pictures/two.jpg")), World::noise(2'500'000));
    QCOMPARE(w.read(w.at("home/private")), QByteArray("for me"));
    QVERIFY(QDir(QFile::decodeName(w.at("outside"))).isEmpty());
    const QByteArray rest = Text::unpack(out["rest"_L1].toString());
    QVERIFY2(rest.startsWith(w.at("home/Restored ")), rest.constData());
    QCOMPARE(w.read(rest + "/letter.txt"), QByteArray("Dear Ana,\n"));
    QVERIFY(QFileInfo(QFile::decodeName(rest + "/empty folder/deeper")).isDir());
    QVERIFY(!QFile::exists(QFile::decodeName(rest + "/private")));
}

void tst_restore::oddNames() // one by one, as they come from the list that the window shows
{
    World w;
    w.fill();
    QVERIFY(w.create());
    const QString id = w.backup()["snapshot"_L1].toString();
    QVERIFY(QDir().mkdir(QFile::decodeName(w.at("out"))));
    const QJsonArray all = w.work().browse(id, w.at("home/odd"))["entries"_L1].toArray();
    QCOMPARE(all.size(), 14);
    for (const QJsonValue &one : all) {
        const QByteArray path = Text::unpack(one["path"_L1].toString());
        QVERIFY2(one["now"_L1].toString() == (one["type"_L1].toString() == "dir"_L1 ? "there"_L1 : "same"_L1), QJsonDocument(one.toObject()).toJson());
        GOOD(w.restore(id, {path}, u"folder"_s, w.at("out")));
    }
    auto was = World::picture(w.at("home/odd")), is = World::picture(w.at("out"));
    was.remove(""), is.remove("");
    QCOMPARE(World::differ(was, is), QByteArray());
}

void tst_restore::elsewhere() // its folder isn't there any more
{
    World w;
    w.write("home/a/b/c.txt", "text");
    QVERIFY(w.create());
    const QString id = w.backup()["snapshot"_L1].toString();
    QVERIFY(QDir(QFile::decodeName(w.at("home/a"))).removeRecursively());
    const QByteArray home = w.at("home"), gone = w.at("home/a/b/c.txt");
    QCOMPARE(Work::into(gone, u"beside"_s, {}, home), home); // what the window says before
    QCOMPARE(Work::into(gone, u"replace"_s, {}, home), w.at("home/a/b"));
    QCOMPARE(Work::into(gone, u"fill"_s, {}, home), gone);
    QCOMPARE(Work::into(gone, u"folder"_s, "/chosen", home), QByteArray("/chosen"));
    QCOMPARE(Work::into(w.at("home/a"), u"beside"_s, {}, "/other"), home);
    const QJsonObject out = w.restore(id, {w.at("home/a/b/c.txt")}, u"beside"_s);
    GOOD(out);
    QCOMPARE(Text::unpack(out["places"_L1][0].toString()), w.at("home/c.txt")); // the answer says where
    QCOMPARE(resultOf(w.restore(id, {w.at("home/a/b/c.txt")}, u"replace"_s)), u"denied"_s); // but never replaces something there
    QCOMPARE(resultOf(w.restore(id, {w.at("home/not/there")}, u"beside"_s)).isEmpty(), false);
    QCOMPARE(resultOf(w.restore(id, {w.at("home/nothing")}, u"beside"_s)), u"missing"_s);
}

static QByteArrayList hidden(const QByteArray &folder)
{
    std::vector<std::string> names;
    const Held::Fd fd(open(folder.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    Held::names(fd, names);
    QByteArrayList out;
    for (const std::string &one : names)
        if (one.starts_with(".vitro-backup-"))
            out << QByteArray::fromStdString(one);
    return out;
}

void tst_restore::nothingLeftBehind()
{
    World w;
    w.fill();
    QVERIFY(w.create());
    const QString id = w.backup()["snapshot"_L1].toString();
    GOOD(w.restore(id, {w.at("home/Pictures"), w.at("home/closed folder"), w.at("home/link")}, u"beside"_s));
    QCOMPARE(hidden(w.at("home")), QByteArrayList());
    QCOMPARE(QDir(Engine::cache() + u"/tmp"_s).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size(), 0);
}

void tst_restore::cutOff() // what a kill at the worst moment leaves is put right at the next start
{
    World w;
    QDir().mkpath(QFile::decodeName(w.at("home")));
    const QString note = Engine::notes().section(u'/', 0, -2) + u"/restoring.json"_s;
    for (const char *when : {"writing", "before", "after", "filling"}) {
        w.write("home/file", "the one that was there");
        struct stat s;
        QCOMPARE(lstat(w.at("home/file").constData(), &s), 0);
        w.write("home/.vitro-backup-x/restored/file", "from the backup");
        const QByteArray phase = QByteArray(when) == "writing" || QByteArray(when) == "filling" ? when : "placing";
        if (QByteArray(when) == "after")
            QCOMPARE(renameat2(AT_FDCWD, w.at("home/.vitro-backup-x/restored/file").constData(), AT_FDCWD, w.at("home/file").constData(), RENAME_EXCHANGE), 0);
        QFile file(note);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(QJsonObject{{"phase"_L1, QString::fromLatin1(phase)}, {"parent"_L1, Text::pack(w.at("home"))}, {"stage"_L1, ".vitro-backup-x"_L1}, {"name"_L1, phase == "filling" ? "Restored"_L1 : "file"_L1}, {"kept"_L1, "file%20(replaced)"_L1}, {"ino"_L1, QString::number(s.st_ino)}, {"dev"_L1, QString::number(s.st_dev)}}).toJson());
        file.close();
        const QStringList said = Placing::tidy();
        QVERIFY(!QFile::exists(note));
        QCOMPARE(hidden(w.at("home")), QByteArrayList());
        const bool after = QByteArray(when) == "after";
        QCOMPARE(w.read(w.at("home/file")), QByteArray(after ? "from the backup" : "the one that was there"));
        if (after)
            QCOMPARE(w.read(w.at("home/file (replaced)")), QByteArray("the one that was there"));
        if (phase == "filling")
            QCOMPARE(w.read(w.at("home/Restored/file")), QByteArray("from the backup"));
        QCOMPARE(said.size(), after || phase == "filling" ? 1 : 0);
        QVERIFY(QDir(QFile::decodeName(w.at("home"))).removeRecursively());
    }
}

void tst_restore::unreadable()
{
    if (geteuid() == 0)
        QSKIP("root reads everything");
    World w;
    w.write("home/fine", "1");
    w.write("home/secret", "2");
    w.write("home/shut/file", "3");
    chmod(w.at("home/secret").constData(), 0);
    chmod(w.at("home/shut").constData(), 0);
    QVERIFY(w.create());
    const QJsonObject out = w.backup();
    QCOMPARE(resultOf(out), u"partial"_s);
    QCOMPARE(out["unreadableCount"_L1].toInt(), 2);
    QVERIFY(!out.contains("marked"_L1)); // it never counts as a good one
    const QJsonArray list = w.work().snapshots(false)["snapshots"_L1].toArray();
    QCOMPARE(list.size(), 1);
    QVERIFY(!list[0]["complete"_L1].toBool());
    // said before the first backup too, and leaving them out makes it complete
    QCOMPARE(w.work().survey()["unreadableCount"_L1].toInt(), 2);
    w.plan.excluded << w.at("home/secret") << w.at("home/shut");
    GOOD(w.backup());
}

void tst_restore::vanishedAndChanged()
{
    World w;
    w.write("home/steady", "same");
    for (int i = 0; i < 40; ++i)
        w.write("home/big/" + QByteArray::number(i), World::noise(4'000'000, quint32(i)));
    QVERIFY(w.create());
    std::atomic_bool enough = false;
    std::thread busy([&] {
        for (int i = 0; !enough; ++i) {
            w.write("home/log", QByteArray::number(i));
            w.write("home/temporary/" + QByteArray::number(i), "x");
            unlink(w.at("home/temporary/" + QByteArray::number(i - 3)).constData());
            usleep(500);
        }
    });
    const QJsonObject out = w.backup();
    enough = true;
    busy.join();
    GOOD(out); // files that programs delete meanwhile aren't missing
    const QJsonArray changed = out["changed"_L1].toArray();
    QVERIFY2(changed.contains(Text::name(w.at("home/log"))), QJsonDocument(out).toJson());
    QVERIFY(!changed.contains(Text::name(w.at("home/steady"))));
}

void tst_restore::wrongPassword()
{
    World w;
    w.write("home/a", "1");
    QVERIFY(w.create());
    w.password = std::make_shared<const Secret>(QByteArray("wrong"));
    QCOMPARE(resultOf(w.backup()), u"password"_s);
    QCOMPARE(resultOf(w.work().probe()), u"password"_s);
    w.password = nullptr;
    const QJsonObject there = w.work().probe(); // that it is one is seen without a password
    GOOD(there);
    QVERIFY(there["exists"_L1].toBool());
}

void tst_restore::plainEngine() // the way that the README shows, without this program
{
    World w;
    w.fill();
    QVERIFY(w.create());
    GOOD(w.backup());
    QProcess restic;
    QProcessEnvironment around = QProcessEnvironment::systemEnvironment();
    around.insert(u"RESTIC_PASSWORD"_s, u"correct horse battery"_s);
    restic.setProcessEnvironment(around);
    restic.start(u"restic"_s, {u"-r"_s, QFile::decodeName(w.at("disk")), u"--no-cache"_s, u"restore"_s, u"latest:"_s + QFile::decodeName(w.at("home")), u"--target"_s, QFile::decodeName(w.at("plain"))});
    QVERIFY(restic.waitForFinished(60'000));
    QCOMPARE(restic.exitCode(), 0);
    auto was = World::picture(w.at("home")), is = World::picture(w.at("plain"));
    was.remove(""), is.remove("");
    QCOMPARE(World::differ(was, is), QByteArray());
}

void tst_restore::compared()
{
    World w;
    w.fill();
    QVERIFY(w.create());
    const QString id = w.backup()["snapshot"_L1].toString();
    w.write("home/Pictures/one.jpg", "edited");
    w.write("home/Pictures/new\xff.jpg", "new");
    QVERIFY(QFile::remove(QFile::decodeName(w.at("home/Pictures/two.jpg"))));
    const QJsonObject out = w.work().compare(id, w.at("home/Pictures"));
    GOOD(out);
    QCOMPARE(out["changed"_L1]["names"_L1].toArray(), QJsonArray{Text::name(w.at("home/Pictures/one.jpg"))});
    QCOMPARE(out["gone"_L1]["names"_L1].toArray(), QJsonArray{Text::name(w.at("home/Pictures/two.jpg"))});
    QCOMPARE(out["fresh"_L1]["files"_L1].toInt(), 1);
    QCOMPARE(out["same"_L1]["files"_L1].toInt(), 1);
    const QJsonObject odd = w.work().compare(id, w.at("home/odd")); // names that restic can't print are still found
    QCOMPARE(odd["same"_L1]["files"_L1].toInt(), 14);
    QCOMPARE(odd["fresh"_L1]["files"_L1].toInt(), 0);
    const QJsonObject list = w.work().browse(id, w.at("home/Pictures"));
    QCOMPARE(list["freshCount"_L1].toInt(), 1);
    for (const QJsonValue &one : list["entries"_L1].toArray())
        QCOMPARE(one["now"_L1].toString(), one["name"_L1] == "one.jpg"_L1 ? u"changed"_s : one["name"_L1] == "two.jpg"_L1 ? u"gone"_s : u"same"_s);
}

void tst_restore::searched()
{
    World w;
    w.fill();
    QVERIFY(w.create());
    GOOD(w.backup());
    w.write("home/letter.txt", "Dear Ana, once more\n");
    GOOD(w.backup());
    const QJsonObject out = w.work().search(u"LETTER"_s);
    GOOD(out);
    QCOMPARE(out["count"_L1].toInt(), 1);
    QCOMPARE(out["hits"_L1][0]["versions"_L1].toArray().size(), 2);
    QCOMPARE(w.work().search(u"*[a-z]?\\"_s)["count"_L1].toInt(), 1); // no pattern, just these letters
    QCOMPARE(w.work().search(u"--help"_s)["count"_L1].toInt(), 1);
    // one that is found by a name with losses is restored all the same
    const QJsonObject bad = w.work().search(u"name"_s);
    QCOMPARE(bad["count"_L1].toInt(), 1);
    const QJsonObject back = w.restore(bad["hits"_L1][0]["versions"_L1][0]["snapshot"_L1].toString(), {Text::unpack(bad["hits"_L1][0]["path"_L1].toString())}, u"folder"_s, w.at("disk/.."));
    GOOD(back);
    QCOMPARE(w.read(w.at("bad\xff\xfe name")), QByteArray("content of bad\xff\xfe name"));
}

static QByteArray pack(const World &w, bool biggest) // a file with data in the repository
{
    QByteArray best;
    qint64 size = -1;
    QDirIterator all(QFile::decodeName(w.at("disk/data")), QDir::Files, QDirIterator::Subdirectories);
    while (all.hasNext()) {
        const QFileInfo one(all.next());
        if (size < 0 || (one.size() > size) == biggest) {
            size = one.size();
            best = QFile::encodeName(one.filePath());
        }
    }
    return best;
}

static void flip(const QByteArray &file, off_t at)
{
    chmod(file.constData(), 0644);
    const Held::Fd fd(open(file.constData(), O_RDWR | O_CLOEXEC));
    char byte;
    QCOMPARE(pread(fd, &byte, 1, at), 1);
    byte ^= 1;
    QCOMPARE(pwrite(fd, &byte, 1, at), 1);
}

void tst_restore::damaged() // one byte is wrong
{
    World w;
    for (int i = 0; i < 6; ++i)
        w.write("home/f" + QByteArray::number(i), World::noise(700'000, quint32(i)));
    w.write("home/long", World::noise(40'000'000, 99));
    QVERIFY(w.create());
    const QString id = w.backup()["snapshot"_L1].toString();
    flip(pack(w, true), 5000);
    const QJsonObject check = w.work().check(1);
    QCOMPARE(resultOf(check), u"damaged"_s);
    QCOMPARE(check["packs"_L1].toArray().size(), 1);
    // it says which file, never gives it out as whole, and gives all others
    const auto before = World::picture(w.at("home"));
    const QJsonObject out = w.restore(id, {w.at("home")}, u"replace"_s);
    QCOMPARE(resultOf(out), u"partial"_s);
    const int damaged = out["damaged"_L1].toArray().size(), lost = out["lost"_L1].toArray().size();
    QCOMPARE(damaged + lost, 1);
    QCOMPARE(out["kept"_L1].toArray().size(), 0);
    QCOMPARE(World::differ(before, World::picture(w.at("home"))), QByteArray()); // so it doesn't replace anything
    const QByteArray to = Text::unpack(out["places"_L1][0].toString());
    int same = w.read(to + "/long") == World::noise(40'000'000, 99), marked = 0;
    for (int i = 0; i < 6; ++i)
        same += w.read(to + "/f" + QByteArray::number(i)) == World::noise(700'000, quint32(i));
    for (const QString &name : QDir(QFile::decodeName(to)).entryList(QDir::Files))
        marked += name.contains(u"(damaged "_s);
    QCOMPARE(same, 6);
    QCOMPARE(marked, damaged);
    QCOMPARE(QDir(QFile::decodeName(to)).entryList(QDir::Files).size(), 7 - lost); // nothing under its own name that isn't whole
}

void tst_restore::hole() // a big file of which one part is gone comes back under another name
{
    World w;
    const QByteArray whole = World::noise(60'000'000, 7);
    w.write("home/long", whole);
    QVERIFY(w.create());
    const QString id = w.backup()["snapshot"_L1].toString();
    flip(pack(w, true), 5000);
    for (const QString &way : {u"beside"_s, u"replace"_s}) {
        const QJsonObject out = w.restore(id, {w.at("home/long")}, way);
        QCOMPARE(resultOf(out), u"partial"_s);
        QCOMPARE(out["damaged"_L1].toArray().size(), 1);
        const QByteArray to = Text::unpack(out["places"_L1][0].toString());
        QVERIFY2(to.contains("(damaged "), to.constData());
        const QByteArray found = w.read(to);
        QVERIFY(found.size() == whole.size() && found != whole); // what could be read is there
        QCOMPARE(w.read(w.at("home/long")), whole);
    }
}

void tst_restore::missingPack()
{
    World w;
    w.write("home/a", World::noise(900'000));
    QVERIFY(w.create());
    const QString id = w.backup()["snapshot"_L1].toString();
    QVERIFY(QFile::remove(QFile::decodeName(pack(w, true))));
    QCOMPARE(resultOf(w.work().check(10)), u"damaged"_s); // whichever part is read
    const QString result = resultOf(w.restore(id, {w.at("home/a")}, u"replace"_s));
    QVERIFY2(result == "damaged"_L1 || result == "partial"_L1, qPrintable(result));
    QCOMPARE(w.read(w.at("home/a")), World::noise(900'000));
}

void tst_restore::repaired()
{
    World w;
    w.write("home/kept", World::noise(900'000, 1));
    QVERIFY(w.create());
    const QString first = w.backup()["snapshot"_L1].toString();
    QVERIFY(!first.isEmpty());
    w.write("home/second", World::noise(900'000, 2));
    GOOD(w.backup());
    // what is still here is stored again
    QDirIterator all(QFile::decodeName(w.at("disk/data")), QDir::Files, QDirIterator::Subdirectories);
    while (all.hasNext())
        if (QFileInfo one(all.next()); one.size() > 500'000)
            QVERIFY(QFile::remove(one.filePath()));
    QCOMPARE(resultOf(w.work().check(1)), u"damaged"_s);
    QJsonObject out = w.work().repair();
    GOOD(out);
    QVERIFY(!out["lost"_L1].toBool());
    GOOD(w.work().check(1));
    GOOD(w.restore(first, {w.at("home/kept")}, u"beside"_s));
    // and what isn't, is lost and said so
    for (const char *name : {"home/kept", "home/second"})
        QVERIFY(QFile::remove(QFile::decodeName(w.at(name))));
    const QByteArray big = pack(w, true);
    QVERIFY(QFile::remove(QFile::decodeName(big)));
    out = w.work().repair();
    GOOD(out);
    QVERIFY(out["lost"_L1].toBool());
    GOOD(w.work().check(1));
}

static QString top(const World &w) { return QFile::decodeName(w.at("home")).chopped(5); }
static qint64 holderPid(World &w) // who holds the only lock
{
    QProcess list;
    list.start(u"bash"_s, {u"-c"_s, u"id=$(restic -r \"$1/disk\" --password-file \"$1/word\" --no-cache --no-lock list locks); restic -r \"$1/disk\" --password-file \"$1/word\" --no-cache --no-lock cat lock $id"_s, u"list"_s, top(w)});
    list.waitForFinished(20'000);
    return QJsonDocument::fromJson(list.readAllStandardOutput()).object()["pid"_L1].toInteger();
}

void tst_restore::locks()
{
    World w;
    w.write("home/a", "1");
    QVERIFY(w.create());
    const QJsonObject first = w.backup();
    GOOD(first);
    // a lock of this computer, of a process that isn't there: restic would take it away without asking
    QProcess holder;
    holder.start(u"bash"_s, {u"-c"_s, u"mkfifo \"$1/hold\"; exec 9<>\"$1/hold\"; printf 'correct horse battery' > \"$1/word\"; exec restic -r \"$1/disk\" --password-file \"$1/word\" --no-cache backup --stdin --quiet <&9"_s, u"hold"_s, top(w)});
    const QString locks = QFile::decodeName(w.at("disk/locks"));
    QTRY_VERIFY_WITH_TIMEOUT(!QDir(locks).entryList(QDir::Files).isEmpty(), 15'000);
    GOOD(w.backup()); // another one that only adds is in nobody's way
    QCOMPARE(resultOf(w.work().check(10)), u"locked"_s); // and one that works there is never disturbed
    const qint64 living = holder.processId(), now = QDateTime::currentSecsSinceEpoch();
    QJsonObject lock{{"pid"_L1, living}, {"time"_L1, QDateTime::fromSecsSinceEpoch(now).toString(Qt::ISODate)}, {"hostname"_L1, QSysInfo::machineHostName()}};
    const auto note = [](qint64 pid, qint64 at) {
        QFile notes(Engine::notes());
        return notes.open(QIODevice::Append) && notes.write(QByteArray::number(pid) + ' ' + QByteArray::number(at) + '\n') > 0;
    };
    QVERIFY(note(living, now - 5));
    QVERIFY(!Engine::ours(lock)); // it is one of ours, but it works
    kill(pid_t(living), SIGKILL);
    holder.waitForFinished();
    QVERIFY(Engine::ours(lock)); // the same one, dead
    lock["hostname"_L1] = u"another-computer"_s;
    QVERIFY(!Engine::ours(lock));
    QVERIFY(QFile::remove(Engine::notes()) && note(1, now - 5)); // forgotten
    // it is dead now, but this program didn't start it: it could be one of another computer with the same name
    const QJsonObject held = w.work().check(10);
    QCOMPARE(resultOf(held), u"locked"_s);
    QVERIFY(held["detail"_L1].toString().contains(QSysInfo::machineHostName()));
    QCOMPARE(QDir(locks).entryList(QDir::Files).size(), 1);
    // written down as one of ours
    const qint64 pid = holderPid(w);
    QVERIFY(pid > 0);
    QVERIFY(note(pid, now - 5));
    GOOD(w.work().check(10));
    QCOMPARE(QDir(locks).entryList(QDir::Files).size(), 0);
}

void tst_restore::cleaned()
{
    World w;
    w.plan.keep = {2, 0, 0, 0};
    QVERIFY(w.create());
    // backups of ten days, made by hand with the times of then
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (int day = 10; day > 0; --day) {
        w.write("home/a", QByteArray::number(day));
        QProcess restic;
        QProcessEnvironment around = QProcessEnvironment::systemEnvironment();
        around.insert(u"RESTIC_PASSWORD"_s, u"correct horse battery"_s);
        restic.setProcessEnvironment(around);
        QStringList words{u"-r"_s, QFile::decodeName(w.at("disk")), u"backup"_s, u"-q"_s, u"--tag"_s, u"vitro-backup"_s, u"--tag"_s, u"plan-"_s + w.plan.id, u"--time"_s, QDateTime::fromMSecsSinceEpoch(now - day * Policy::Day).toString(u"yyyy-MM-dd HH:mm:ss"_s), QFile::decodeName(w.at("home"))};
        if (day != 1) // the last one before today wasn't complete
            words.insert(3, u"--tag=complete"_s);
        restic.start(u"restic"_s, words);
        QVERIFY(restic.waitForFinished(30'000) && restic.exitCode() == 0);
    }
    { // of another computer in the same repository
        World other;
        other.around = w.around;
        other.plan = w.plan;
        other.plan.id = Plan::fresh();
        GOOD(other.backup());
    }
    w.write("home/a", "today");
    const QString good = w.backup()["snapshot"_L1].toString();
    const QJsonObject before = w.work().clean(good, true, false);
    GOOD(before);
    QCOMPARE(before["leaving"_L1].toArray().size(), 8); // two days stay, and the incomplete one
    QCOMPARE(w.work().snapshots(true)["snapshots"_L1].toArray().size(), 12); // nothing went by looking
    QCOMPARE(w.work().clean(QString(), false, false)["leaving"_L1].toArray().size(), 0); // without a good one nothing goes
    const QJsonObject after = w.work().clean(good, false, true);
    GOOD(after);
    QCOMPARE(after["leaving"_L1].toArray(), before["leaving"_L1].toArray()); // what was shown, and nothing else
    QVERIFY(after["pruned"_L1].toBool());
    QCOMPARE(w.work().snapshots(true)["snapshots"_L1].toArray().size(), 4);
    GOOD(w.work().check(1));
    GOOD(w.restore(good, {w.at("home/a")}, u"beside"_s));
}

void tst_restore::stopped()
{
    World w;
    for (int i = 0; i < 60; ++i)
        w.write("home/" + QByteArray::number(i), World::noise(4'000'000, quint32(i)));
    QVERIFY(w.create());
    std::thread later([&] { usleep(1'200'000); w.stop = true; });
    const QJsonObject out = w.backup();
    later.join();
    w.stop = false;
    if (!resultOf(out).isEmpty()) { // a fast disk is done before
        QCOMPARE(resultOf(out), u"stopped"_s);
        QCOMPARE(QDir(QFile::decodeName(w.at("disk/locks"))).entryList(QDir::Files).size(), 0);
    }
    GOOD(w.backup());
    GOOD(w.work().check(1));
}

void tst_restore::fullTarget()
{
    const QByteArray small = qgetenv("SMALL"); // a folder on a disk of its own, of some 40 MB
    if (small.isEmpty())
        QSKIP("this needs a small disk: SMALL=folder");
    World w;
    for (int i = 0; i < 20; ++i)
        w.write("home/" + QByteArray::number(i), World::noise(4'000'000, quint32(i)));
    w.plan.target.path = small + "/target";
    QVERIFY(QDir().mkpath(QFile::decodeName(w.plan.target.path)));
    QVERIFY(w.create());
    QCOMPARE(resultOf(w.backup()), u"full"_s);
    GOOD(w.work().check(1)); // what is there is in order
    w.plan.excluded << QByteArrayList{w.at("home/1"), w.at("home/2"), w.at("home/3")};
    for (int i = 4; i < 20; ++i)
        w.plan.excluded << w.at("home/" + QByteArray::number(i));
    const QJsonObject next = w.backup();
    GOOD(next);
    GOOD(w.restore(next["snapshot"_L1].toString(), {w.at("home/0")}, u"beside"_s));
    QVERIFY(QDir(QFile::decodeName(w.plan.target.path)).removeRecursively());
}

void tst_restore::fullDestination()
{
    const QByteArray small = qgetenv("SMALL");
    if (small.isEmpty())
        QSKIP("this needs a small disk: SMALL=folder");
    World w;
    w.write("home/big", World::noise(80'000'000));
    QVERIFY(w.create());
    const QString id = w.backup()["snapshot"_L1].toString();
    QCOMPARE(resultOf(w.restore(id, {w.at("home/big")}, u"folder"_s, small)), u"full"_s);
    QCOMPARE(hidden(small), QByteArrayList()); // the disk isn't left full
    QVERIFY(!QFile::exists(QFile::decodeName(small + "/big")));
}

void tst_restore::goneTarget()
{
    World w;
    w.write("home/a", "1");
    QVERIFY(w.create());
    GOOD(w.backup());
    QVERIFY(QDir().rename(QFile::decodeName(w.at("disk")), QFile::decodeName(w.at("away"))));
    QCOMPARE(resultOf(w.backup()), u"folder"_s);
    QVERIFY(QDir().mkdir(QFile::decodeName(w.at("disk")))); // the empty mount folder
    QCOMPARE(resultOf(w.backup()), u"noRepository"_s);
    QCOMPARE(QDir(QFile::decodeName(w.at("disk"))).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).size(), 0); // nothing is written there
    World other; // a link or a plan changed by hand can put the place inside of what is copied, after the start
    other.write("home/a", "1");
    QVERIFY(other.create());
    other.plan.sources = {other.at("disk")};
    QCOMPARE(resultOf(other.backup()), u"inside"_s);
}

QTEST_GUILESS_MAIN(tst_restore)
#include "tst_restore.moc"
