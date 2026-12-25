// SPDX-License-Identifier: GPL-3.0-or-later
#include "survey.h"
#include "held.h"
#include "text.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QSet>
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
bool below(const QByteArray &path, const QByteArray &folder) { return path == folder || folder == "/" || path.startsWith(folder + '/'); }

struct Walk {
    const Survey::Wanted &wanted;
    Survey &out;
    const std::atomic_bool *stop;
    const std::function<void(qint64, qint64)> &progress;
    const qint64 since;
    QSet<QByteArray> excluded;
    int ticks = 0;

    struct Sum {
        qint64 bytes = 0, files = 0;
    };

    bool starts(int folder, const char *name, const QByteArray &with) const // a small file begins with this
    {
        const Held::Fd fd(openat(folder, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
        QByteArray head(with.size(), 0);
        return fd >= 0 && read(fd, head.data(), size_t(head.size())) == head.size() && head == with;
    }
    // Why this folder is left out, or empty
    QString why(int parent, const std::string &name, const QByteArray &path) const
    {
        if (excluded.contains(path))
            return u"chosen"_s;
        if (path == wanted.repository)
            return u"backup"_s;
        const QByteArray &home = wanted.home;
        if (wanted.caches && (path == home + "/.cache" || (path.startsWith(home + "/.var/app/") && path.endsWith("/cache") && path.count('/') == home.count('/') + 4)))
            return u"cache"_s;
        if (wanted.trash && (path == home + "/.local/share/Trash" || path == home + "/.Trash-" + QByteArray::number(getuid())))
            return u"trash"_s;
        if (wanted.flatpaks && path == home + "/.local/share/flatpak")
            return u"flatpak"_s;
        const Held::Fd fd(openat(parent, name.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
        if (fd < 0)
            return {};
        const auto has = [&](const char *n) { return faccessat(fd, n, F_OK, AT_SYMLINK_NOFOLLOW) == 0; };
        if (wanted.caches && has("CACHEDIR.TAG") && starts(fd, "CACHEDIR.TAG", "Signature: 8a477f597d28d172789f06886806bc55"))
            return u"cache"_s;
        if ((has("config") && has("keys") && has("snapshots") && has("index") && has("data")) || (has("README") && has("config") && has("data") && starts(fd, "README", "This is a Borg Backup repository")))
            return u"backup"_s;
        return {};
    }
    static bool machine(const std::string &name)
    {
        for (const char *end : {".qcow2", ".qcow", ".vdi", ".vmdk", ".vhd", ".vhdx"})
            if (name.size() > strlen(end) && name.ends_with(end))
                return true;
        return false;
    }
    bool stopped() const { return stop && *stop; }

    // left: only count, as it is part of what is left out
    Sum folder(int fd, const QByteArray &path, const Held::Entry &on, bool left, int depth)
    {
        Sum sum;
        std::vector<std::string> names;
        if (!Held::names(fd, names)) {
            if (!left)
                out.unreadable << path;
            return sum;
        }
        if (!left)
            ++out.folders;
        std::sort(names.begin(), names.end());
        for (const std::string &name : names) {
            if (stopped()) {
                out.stopped = true;
                return sum;
            }
            const QByteArray full = (path == "/" ? path : path + '/') + QByteArray(name.data(), qsizetype(name.size()));
            Held::Entry entry;
            if (!Held::look(fd, name, entry)) {
                if (errno != ENOENT && !left)
                    out.unreadable << full;
                continue;
            }
            Sum one;
            bool gone = left; // isn't kept
            if (entry.folder()) {
                const bool other = entry.mount != on.mount || entry.dev != on.dev; // a subvolume too, as restic does it
                const QString reason = left ? QString() : other ? u"mount"_s : why(fd, name, full);
                gone = gone || !reason.isEmpty();
                const Held::Fd inner(other ? -1 : openat(fd, name.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
                if (inner >= 0)
                    one = folder(inner, full, on, gone, depth + 1);
                else if (!gone && !other && errno != ENOENT)
                    unread(full);
                if (!reason.isEmpty())
                    out.left.append({full, reason, reason == "mount"_L1 ? -1 : one.bytes, one.files});
            } else {
                one.files = 1;
                one.bytes = entry.regular() ? entry.length : 0;
                if (!left && excluded.contains(full)) {
                    out.left.append({full, u"chosen"_s, one.bytes, 1});
                    gone = true;
                } else if (!left && S_ISSOCK(entry.mode)) {
                    gone = true; // nothing is in it, and programs make them anew
                } else if (!left && entry.regular() && machine(name)) {
                    if (wanted.machines) {
                        out.left.append({full, u"machine"_s, one.bytes, 1});
                        gone = true;
                    } else
                        out.machines += one.bytes;
                }
                if (!gone && entry.regular() && faccessat(fd, name.c_str(), R_OK, AT_EACCESS) != 0 && errno == EACCES) {
                    unread(full);
                    gone = true;
                }
                if (!gone && entry.link())
                    link(fd, name, full, depth);
                if (!gone) {
                    ++out.files;
                    out.bytes += one.bytes;
                    if (since && entry.regular() && entry.changed >= since)
                        out.changed << full;
                }
                if (progress && (++ticks & 0xfff) == 0)
                    progress(out.files, out.bytes);
            }
            if (depth == 0)
                out.tops.append({full, one.bytes, one.files, entry.folder(), gone});
            sum.bytes += one.bytes;
            sum.files += one.files;
        }
        return sum;
    }
    void unread(const QByteArray &path)
    {
        if (below(path, "/etc")) // that only root reads these is how it has to be. They are left out, and it is said
            out.left.append({path, u"root"_s, -1, 1});
        else
            out.unreadable << path;
    }
    void link(int fd, const std::string &name, const QByteArray &full, int depth)
    { // a folder like ~/Pictures can be a link to another disk: what is behind it isn't kept
        struct stat s;
        if (depth > 1 || fstatat(fd, name.c_str(), &s, AT_NO_AUTOMOUNT) != 0 || !S_ISDIR(s.st_mode))
            return;
        char buffer[PATH_MAX];
        const QByteArray to = realpath(full.constData(), buffer) ? QByteArray(buffer) : QByteArray();
        if (!to.isEmpty() && std::none_of(wanted.sources.cbegin(), wanted.sources.cend(), [&](const QByteArray &source) { return below(to, source); }) && !below(full, "/etc"))
            out.left.append({full, u"link"_s, -1, 0});
    }
};
}

Survey Survey::look(const Wanted &wanted, const std::atomic_bool *stop, const std::function<void(qint64, qint64)> &progress, qint64 since)
{
    Survey out;
    Walk walk{wanted, out, stop, progress, since, QSet<QByteArray>(wanted.excluded.cbegin(), wanted.excluded.cend())};
    for (const QByteArray &source : wanted.sources) {
        const Held::Fd fd(open(source.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
        Held::Entry entry;
        if (fd >= 0 && Held::look(fd, "", entry)) {
            out.sources << source;
            walk.folder(fd, source, entry, false, 0);
        } else {
            struct stat s;
            if (lstat(source.constData(), &s) == 0 && S_ISREG(s.st_mode) && access(source.constData(), R_OK) == 0) { // one file
                out.sources << source;
                out.files += 1;
                out.bytes += s.st_size;
                out.tops.append({source, s.st_size, 1, false, false});
            } else
                out.missing << source;
        }
    }
    return out;
}

QByteArrayList Survey::patterns() const
{
    QByteArrayList all;
    for (const Left &one : left)
        if (one.why != "link"_L1) // the link itself is kept
            all << Text::literal(one.path);
    return all;
}

bool Survey::keeps(const QByteArray &path) const
{
    return std::any_of(sources.cbegin(), sources.cend(), [&](const QByteArray &s) { return below(path, s); }) && std::none_of(left.cbegin(), left.cend(), [&](const Left &l) { return l.why != "link"_L1 && below(path, l.path); });
}

QJsonObject Survey::json(qsizetype most) const
{
    const auto names = [most](const QByteArrayList &list) {
        QJsonArray out;
        for (const QByteArray &one : list.first(qMin(most, list.size())))
            out << QJsonObject{{"path"_L1, Text::pack(one)}, {"name"_L1, Text::name(one)}};
        return out;
    };
    QJsonArray topList, leftList;
    QList<Top> bySize = tops;
    std::stable_sort(bySize.begin(), bySize.end(), [](const Top &a, const Top &b) { return a.bytes > b.bytes; });
    for (const Top &one : bySize.first(qMin(most, bySize.size())))
        topList << QJsonObject{{"path"_L1, Text::pack(one.path)}, {"name"_L1, Text::name(one.path)}, {"bytes"_L1, one.bytes}, {"files"_L1, one.files}, {"folder"_L1, one.folder}, {"left"_L1, one.left}};
    QList<Left> big = left;
    std::stable_sort(big.begin(), big.end(), [](const Left &a, const Left &b) { return a.bytes > b.bytes; });
    QHash<QString, qint64> sums, counts;
    for (const Left &one : big) {
        sums[one.why] += qMax<qint64>(0, one.bytes);
        ++counts[one.why];
        if (leftList.size() < most)
            leftList << QJsonObject{{"path"_L1, Text::pack(one.path)}, {"name"_L1, Text::name(one.path)}, {"why"_L1, one.why}, {"bytes"_L1, one.bytes}, {"files"_L1, one.files}};
    }
    QJsonObject whys;
    for (auto it = sums.cbegin(); it != sums.cend(); ++it)
        whys[it.key()] = QJsonObject{{"bytes"_L1, it.value()}, {"count"_L1, counts[it.key()]}};
    return {{"bytes"_L1, bytes}, {"files"_L1, files}, {"folders"_L1, folders}, {"machines"_L1, machines}, {"tops"_L1, topList}, {"left"_L1, leftList}, {"leftCount"_L1, left.size()}, {"whys"_L1, whys}, {"unreadable"_L1, names(unreadable)}, {"unreadableCount"_L1, unreadable.size()}, {"missing"_L1, names(missing)}};
}

QList<Busy> databases(const Survey &survey, const QByteArray &proc)
{
    QList<Busy> out;
    QSet<QByteArray> seen;
    const QStringList all = QDir(QFile::decodeName(proc)).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &pid : all) {
        if (pid.isEmpty() || !pid.front().isDigit())
            continue;
        const QByteArray folder = proc + '/' + pid.toLatin1();
        const Held::Fd fds(open((folder + "/fd").constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
        std::vector<std::string> numbers;
        if (fds < 0 || !Held::names(fds, numbers)) // of somebody else
            continue;
        for (const std::string &number : numbers) {
            char to[PATH_MAX];
            const ssize_t size = readlinkat(fds, number.c_str(), to, sizeof to);
            const QByteArray path(to, qMax<ssize_t>(0, size));
            if (!path.startsWith('/') || path.endsWith(" (deleted)") || seen.contains(path) || !survey.keeps(path))
                continue;
            seen << path;
            QByteArray database;
            const QByteArray parent = path.first(path.lastIndexOf('/'));
            if (path.endsWith("/LOCK") && access((parent + "/CURRENT").constData(), F_OK) == 0)
                database = parent; // LevelDB, RocksDB
            else if (const Held::Fd fd(open(path.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK)); fd >= 0) {
                char head[16];
                if (read(fd, head, 16) == 16 && memcmp(head, "SQLite format 3", 16) == 0)
                    database = path;
            }
            if (database.isEmpty())
                continue;
            QFile name(QFile::decodeName(folder) + u"/comm"_s);
            out.append({database, name.open(QIODevice::ReadOnly) ? QString::fromUtf8(name.readAll()).trimmed() : QString()});
        }
    }
    return out;
}
