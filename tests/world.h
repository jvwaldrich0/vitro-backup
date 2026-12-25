// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "placing.h"
#include "text.h"
#include "work.h"

#include <QCryptographicHash>
#include <QProcess>
#include <QRandomGenerator>
#include <QDir>
#include <QDirIterator>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

// An invented home folder and a place for its backups, in a folder that goes away again. Nothing outside of it is read or written.
#define NEEDS_ENGINE \
    if (Engine::program().isEmpty()) \
    QSKIP("restic isn't installed, so nothing that needs it was tested")

struct World {
    QTemporaryDir top;
    Work::Around around;
    Plan plan;
    Password password = std::make_shared<const Secret>(QByteArray("correct horse battery"));
    std::atomic_bool stop = false;

    World()
    {
        // the cache and the state of the program are in here too
        static QTemporaryDir own;
        for (const char *name : {"XDG_CACHE_HOME", "XDG_STATE_HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME"})
            qputenv(name, own.filePath(QString::fromLatin1(name)).toUtf8());
        if (!top.isValid())
            qFatal("no temporary folder");
        QDir().mkpath(top.filePath(QStringLiteral("home")));
        QDir().mkpath(top.filePath(QStringLiteral("disk")));
        around.home = at("home");
        around.etc = QByteArray();
        plan.id = Plan::fresh();
        plan.system = false;
        plan.sources << at("home");
        plan.target.kind = Target::Folder;
        plan.target.path = at("disk");
    }
    QByteArray at(const QByteArray &name) const { return Mounts::real(QFile::encodeName(top.path())) + '/' + name; }
    void write(const QByteArray &name, const QByteArray &content) const
    {
        const QByteArray path = at(name);
        for (qsizetype slash = top.path().size(); (slash = path.indexOf('/', slash + 1)) > 0;) // Qt can't make folders with odd names
            mkdir(path.first(slash).constData(), 0755);
        const int fd = open(path.constData(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        if (fd < 0 || ::write(fd, content.constData(), size_t(content.size())) != content.size())
            qFatal("can't write %s: %s", path.constData(), strerror(errno));
        close(fd);
    }
    QByteArray read(const QByteArray &path) const
    {
        const int fd = open(path.constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        QByteArray out;
        char buffer[65536];
        for (ssize_t got; fd >= 0 && (got = ::read(fd, buffer, sizeof buffer)) > 0;)
            out.append(buffer, got);
        if (fd >= 0)
            close(fd);
        return out;
    }
    Work work() { return Work(around, plan, password, &stop); }
    bool create()
    {
        const QJsonObject out = work().create();
        if (!out["result"_L1].toString().isEmpty())
            qWarning() << out;
        return out["result"_L1].toString().isEmpty();
    }
    QJsonObject backup(qint64 files = 0, qint64 bytes = 0) { return work().backup(files, bytes); }
    QJsonObject restore(const QString &snapshot, const QByteArrayList &paths, const QString &way, const QByteArray &folder = {}, qint64 time = 1'760'000'000'000)
    {
        return work().restore({snapshot, time, paths, way, folder});
    }

    // Everything about a tree of files, one line for each, by its path below the root. What differs is easy to see
    static QMap<QByteArray, QByteArray> picture(const QByteArray &root, bool owners = false)
    {
        QMap<QByteArray, QByteArray> out;
        QHash<QByteArray, QByteArray> links;
        std::function<void(const QByteArray &, const QByteArray &)> walk = [&](const QByteArray &path, const QByteArray &name) {
            struct stat s;
            if (lstat(path.constData(), &s) != 0) {
                out[name] = "missing";
                return;
            }
            QByteArray line = QByteArray::number(s.st_mode, 8) + ' ' + QByteArray::number(qint64(s.st_mtim.tv_sec)) + '.' + QByteArray::number(qint64(s.st_mtim.tv_nsec));
            if (owners)
                line += " o" + QByteArray::number(s.st_uid) + ':' + QByteArray::number(s.st_gid);
            if (S_ISREG(s.st_mode)) {
                QCryptographicHash hash(QCryptographicHash::Sha256);
                const int fd = open(path.constData(), O_RDONLY | O_CLOEXEC);
                QByteArray buffer(1 << 20, 0);
                for (ssize_t got; fd >= 0 && (got = ::read(fd, buffer.data(), size_t(buffer.size()))) > 0;)
                    hash.addData(QByteArrayView(buffer).first(got));
                if (fd >= 0)
                    close(fd);
                line += ' ' + QByteArray::number(qint64(s.st_size)) + ' ' + (fd < 0 ? "unreadable" : hash.result().toHex());
                if (s.st_nlink > 1) { // called by the first of its names
                    const QByteArray node = QByteArray::number(quint64(s.st_dev)) + ':' + QByteArray::number(quint64(s.st_ino));
                    if (!links.contains(node))
                        links[node] = name;
                    line += " =" + links[node];
                }
            } else if (S_ISLNK(s.st_mode)) {
                char to[4096];
                line += " -> " + QByteArray(to, qMax<ssize_t>(0, readlink(path.constData(), to, sizeof to)));
            }
            QByteArray list(4096, 0), value(4096, 0);
            list.truncate(qMax<ssize_t>(0, llistxattr(path.constData(), list.data(), size_t(list.size()))));
            QByteArrayList names = list.split('\0');
            std::sort(names.begin(), names.end());
            for (const QByteArray &one : std::as_const(names))
                if (!one.isEmpty() && !one.startsWith("security."))
                    line += ' ' + one + '=' + value.first(qMax<ssize_t>(0, lgetxattr(path.constData(), one.constData(), value.data(), size_t(value.size())))).toHex();
            out[name] = line;
            if (S_ISDIR(s.st_mode)) {
                std::vector<std::string> inner;
                const Held::Fd fd(open(path.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
                if (fd < 0 || !Held::names(fd, inner))
                    out[name] += " closed";
                std::sort(inner.begin(), inner.end());
                for (const std::string &one : inner)
                    walk(path + '/' + QByteArray::fromStdString(one), name + '/' + QByteArray::fromStdString(one));
            }
        };
        walk(root, "");
        return out;
    }
    static QByteArray differ(const QMap<QByteArray, QByteArray> &a, const QMap<QByteArray, QByteArray> &b)
    {
        QByteArray out;
        for (auto it = a.cbegin(); it != a.cend(); ++it)
            if (b.value(it.key(), "not there") != it.value())
                out += '\n' + it.key().toPercentEncoding("/ ") + "\n  was " + it.value() + "\n  is  " + b.value(it.key(), "not there");
        for (auto it = b.cbegin(); it != b.cend(); ++it)
            if (!a.contains(it.key()))
                out += "\nmore: " + it.key().toPercentEncoding("/ ");
        return out;
    }
    // one of each kind of thing that a home folder can hold
    void fill() const
    {
        write("home/letter.txt", "Dear Ana,\n");
        write("home/Pictures/one.jpg", QByteArray(300'000, 'j') + "1");
        write("home/Pictures/two.jpg", noise(2'500'000));
        write("home/empty-file", "");
        write("home/private", "for me");
        chmod(at("home/private").constData(), 0600);
        write("home/run.sh", "#!/bin/sh\n");
        chmod(at("home/run.sh").constData(), 0755);
        write("home/read-only", "x");
        chmod(at("home/read-only").constData(), 0444);
        QDir().mkpath(QFile::decodeName(at("home/empty folder/deeper")));
        const QByteArrayList odd{"new\nline", "bad\xff\xfe name", QByteArray(255, 'n'), QByteArray("\xc3\xa9").repeated(127), "star*[a-z]?\\end", " spaces ", "$HOME;`id`", "-r", "--help", "..hidden", "back\\slash", "\"quoted'", "\x01\x7f"};
        for (const QByteArray &name : odd)
            write("home/odd/" + name, "content of " + name);
        write("home/odd/folder\xff\n/inner", "deep");
        link(at("home/letter.txt").constData(), at("home/Pictures/hard link").constData());
        link(at("home/letter.txt").constData(), at("home/hard link").constData());
        symlink("letter.txt", at("home/link").constData());
        symlink("/nowhere/at/all", at("home/broken").constData());
        symlink("bad\xff target", at("home/odd link").constData());
        const int fd = open(at("home/sparse").constData(), O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
        if (ftruncate(fd, 80'000'000) != 0 || pwrite(fd, "middle", 6, 40'000'000) != 6)
            qFatal("no sparse file");
        close(fd);
        mkfifo(at("home/pipe").constData(), 0640);
        setxattr(at("home/letter.txt").constData(), "user.comment", "h\0i", 3, 0);
        setxattr(at("home/empty folder").constData(), "user.color", "red", 3, 0);
        // an ACL that lets this very user in once more: version 2, then tag, rights, id for owner, a user, the group, the mask, others
        const auto entry = [](quint16 tag, quint16 rights, quint32 id) { return QByteArray(reinterpret_cast<const char *>(&tag), 2) + QByteArray(reinterpret_cast<const char *>(&rights), 2) + QByteArray(reinterpret_cast<const char *>(&id), 4); };
        const QByteArray acl = QByteArray("\2\0\0\0", 4) + entry(1, 6, ~0U) + entry(2, 4, getuid()) + entry(4, 4, ~0U) + entry(16, 4, ~0U) + entry(32, 0, ~0U);
        setxattr(at("home/private").constData(), "system.posix_acl_access", acl.constData(), size_t(acl.size()), 0);
        write("home/closed folder/file", "inside");
        const timespec times[2] = {{1'000'000'000, 1}, {999'999'999, 123'456'789}};
        utimensat(AT_FDCWD, at("home/Pictures/one.jpg").constData(), times, 0);
        utimensat(AT_FDCWD, at("home/link").constData(), times, AT_SYMLINK_NOFOLLOW);
        const timespec old[2] = {{-86400, 5}, {-86400, 5}}; // before 1970
        utimensat(AT_FDCWD, at("home/run.sh").constData(), old, 0);
        chmod(at("home/closed folder").constData(), 0555);
        utimensat(AT_FDCWD, at("home/closed folder").constData(), times, 0);
        utimensat(AT_FDCWD, at("home/Pictures").constData(), times, 0);
    }
    static QByteArray noise(qsizetype size, quint32 seed = 7)
    {
        QByteArray out(size, 0);
        QRandomGenerator random(seed);
        random.fillRange(reinterpret_cast<quint32 *>(out.data()), size / 4);
        return out;
    }
    ~World() // Qt can't remove odd names
    {
        const std::string all = at("").chopped(1).toStdString();
        Placing::wipe(AT_FDCWD, all);
    }
};
inline QString resultOf(const QJsonObject &o) { return o["result"_L1].toString(); }
#define GOOD(answer) \
    do { \
        const QJsonObject a_ = answer; \
        QVERIFY2(resultOf(a_).isEmpty(), QJsonDocument(a_).toJson().constData()); \
    } while (false)
