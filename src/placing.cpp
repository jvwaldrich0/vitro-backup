// SPDX-License-Identifier: GPL-3.0-or-later
#include "placing.h"
#include "engine.h"
#include "text.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
int into(int at, const char *name) { return openat(at, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC); }
bool move(int from, const char *old, int to, const char *name, unsigned how = RENAME_NOREPLACE)
{
    if (syscall(SYS_renameat2, from, old, to, name, how) == 0)
        return true;
    if (errno != EACCES)
        return false;
    // a folder that can't be written to can't get another parent either: for a moment it can
    struct stat a, b;
    const bool first = fstatat(from, old, &a, AT_SYMLINK_NOFOLLOW) == 0 && S_ISDIR(a.st_mode) && !(a.st_mode & S_IWUSR) && a.st_uid == geteuid();
    const bool second = how == RENAME_EXCHANGE && fstatat(to, name, &b, AT_SYMLINK_NOFOLLOW) == 0 && S_ISDIR(b.st_mode) && !(b.st_mode & S_IWUSR) && b.st_uid == geteuid();
    if (first)
        fchmodat(from, old, (a.st_mode & 07777) | S_IRWXU, AT_SYMLINK_NOFOLLOW);
    if (second)
        fchmodat(to, name, (b.st_mode & 07777) | S_IRWXU, AT_SYMLINK_NOFOLLOW);
    const bool ok = (first || second) && syscall(SYS_renameat2, from, old, to, name, how) == 0;
    const int error = first || second ? errno : EACCES;
    if (first)
        fchmodat(ok ? to : from, ok ? name : old, a.st_mode & 07777, AT_SYMLINK_NOFOLLOW);
    if (second)
        fchmodat(ok ? from : to, ok ? old : name, b.st_mode & 07777, AT_SYMLINK_NOFOLLOW);
    errno = error;
    return ok;
}
bool save(const QString &path, const QByteArray &content) // on the disk before anything else happens
{
    const QByteArray name = QFile::encodeName(path), fresh = name + ".new";
    const Held::Fd fd(open(fresh.constData(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600));
    return fd >= 0 && write(fd, content.constData(), size_t(content.size())) == content.size() && fsync(fd) == 0 && rename(fresh.constData(), name.constData()) == 0;
}

// Moves what is in one folder to another where the name is free, and goes into the folders that both have
qint64 merge(int from, int to, bool *all)
{
    qint64 count = 0;
    std::vector<std::string> names;
    if (!Held::names(from, names)) {
        *all = false;
        return 0;
    }
    struct stat own, times;
    const bool closed = fstat(from, &own) == 0 && !(own.st_mode & S_IWUSR) && fchmod(from, (own.st_mode & 07777) | S_IRWXU) == 0;
    const bool timed = fstat(to, &times) == 0;
    for (const std::string &name : names) {
        if (move(from, name.c_str(), to, name.c_str())) {
            ++count;
            continue;
        }
        const Held::Fd a(into(from, name.c_str())), b(errno == EEXIST ? into(to, name.c_str()) : -1);
        bool inner = a >= 0 && b >= 0;
        if (inner)
            count += merge(a, b, &inner);
        if (inner)
            unlinkat(from, name.c_str(), AT_REMOVEDIR); // empty now
        else
            *all = false;
    }
    if (timed) { // the folder itself is as old as it was
        const timespec both[2] = {times.st_atim, times.st_mtim};
        futimens(to, both);
    }
    if (closed)
        fchmod(from, own.st_mode & 07777);
    return count;
}
}

QString Placing::pending() { return Engine::notes().section(u'/', 0, -2) + u"/restoring.json"_s; }

Placing::Placing(const QByteArray &parent, Way way, const QDateTime &from)
    : m_parent(parent)
    , m_stage(".vitro-backup-" + QByteArray::number(QRandomGenerator::system()->generate64(), 36))
    , m_folder(open(parent.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC))
    , m_way(way)
    , m_from(from)
{
    if (m_folder < 0)
        return;
    note("writing");
    if (mkdirat(m_folder, m_stage.constData(), 0700) != 0)
        return;
    m_outer = Held::Fd(into(m_folder, m_stage.constData()));
    if (m_outer >= 0 && mkdirat(m_outer, Inner, 0700) == 0)
        m_inner = Held::Fd(into(m_outer, Inner));
}

Placing::~Placing()
{
    const int error = errno;
    m_inner = Held::Fd();
    if (m_outer >= 0) {
        m_outer = Held::Fd();
        if (m_keep || !wipe(m_folder, m_stage.toStdString()))
            return; // tidy() has another look at the next start
    }
    QFile::remove(pending());
    errno = error;
}

void Placing::note(const char *phase, const QByteArray &name, const QByteArray &kept, quint64 ino, quint64 dev)
{
    save(pending(), QJsonDocument(QJsonObject{{"phase"_L1, QLatin1StringView(phase)}, {"parent"_L1, Text::pack(m_parent)}, {"stage"_L1, Text::pack(m_stage)}, {"name"_L1, Text::pack(name)}, {"kept"_L1, Text::pack(kept)}, {"ino"_L1, QString::number(ino)}, {"dev"_L1, QString::number(dev)}}).toJson(QJsonDocument::Compact));
}

QByteArray Placing::beside(const QByteArray &name, const QDateTime &from, const QByteArray &word, int number)
{
    const QByteArray mark = " (" + (word.isEmpty() ? QByteArray() : word + ' ') + from.toString(u"yyyy-MM-dd HH.mm"_s).toLatin1() + (number > 1 ? ", " + QByteArray::number(number) : QByteArray()) + ')';
    qsizetype dot = name.lastIndexOf('.');
    if (dot <= 0 || name.size() - dot > 12 || name.sliced(dot).contains(' '))
        dot = name.size();
    if (const qsizetype before = name.lastIndexOf('.', dot - 1); before > 0 && name.sliced(before, dot - before) == ".tar")
        dot = before;
    QByteArray base = name.first(dot);
    const QByteArray end = name.sliced(dot);
    const qsizetype room = 255 - mark.size() - end.size();
    if (base.size() > room) {
        base.truncate(room);
        while (!base.isEmpty() && (uchar(base.back()) & 0xc0) == 0x80) // not in the middle of a letter
            base.chop(1);
        if (!base.isEmpty() && uchar(base.back()) >= 0xc0)
            base.chop(1);
    }
    return base + mark + end;
}

QByteArray Placing::place(const QByteArray &as, const QByteArray &wanted, QByteArray *kept, QString *problem)
{
    syncfs(m_inner); // what gets its name is on the disk
    const QByteArray name = wanted.isEmpty() ? as : wanted;
    const auto fail = [&] {
        *problem = QString::fromLocal8Bit(strerror(errno));
        return QByteArray();
    };
    if (m_way == Replace) {
        Held::Entry there;
        if (Held::look(m_folder, name.toStdString(), there)) {
            const QDateTime now = QDateTime::currentDateTime();
            QByteArray other;
            Held::Entry any;
            for (int i = 1; i < 1000 && (other.isEmpty() || Held::look(m_folder, other.toStdString(), any)); ++i)
                other = beside(name, now, "replaced", i);
            note("placing", as, other, there.ino, there.dev);
            m_keep = true;
            if (!move(m_inner, as.constData(), m_folder, name.constData(), RENAME_EXCHANGE)) { // at every moment one of them is there
                m_keep = false;
                return fail();
            }
            if (!move(m_inner, as.constData(), m_folder, other.constData())) {
                if (move(m_inner, as.constData(), m_folder, name.constData(), RENAME_EXCHANGE)) // back
                    m_keep = false;
                return fail();
            }
            m_keep = false;
            fsync(m_folder);
            *kept = m_parent + '/' + other;
            return m_parent + '/' + name;
        }
    }
    QByteArray to = name;
    for (int i = 1; !move(m_inner, as.constData(), m_folder, to.constData()); ++i) {
        if (errno != EEXIST || i > 999)
            return fail();
        to = beside(name, m_from, {}, i);
    }
    fsync(m_folder);
    return m_parent + '/' + to;
}

qint64 Placing::fill(const QByteArray &rest, QByteArray *restPath, QString *problem)
{
    syncfs(m_inner);
    note("filling", rest);
    bool all = true;
    const qint64 count = merge(m_inner, m_folder, &all);
    if (!all) {
        QByteArray to = rest;
        for (int i = 2; !move(m_outer, Inner, m_folder, to.constData()); ++i) {
            if (errno != EEXIST || i > 999) {
                *problem = QString::fromLocal8Bit(strerror(errno));
                m_keep = true;
                return count;
            }
            to = rest + ' ' + QByteArray::number(i);
        }
        *restPath = m_parent + '/' + to;
    }
    fsync(m_folder);
    return count;
}

QByteArray Placing::damaged(const QByteArray &path)
{
    Held::Fd at(fcntl(m_inner, F_DUPFD_CLOEXEC, 0));
    const QByteArrayList parts = path.split('/');
    QByteArray full;
    for (qsizetype i = 0; i < parts.size() && at >= 0; ++i) {
        if (parts[i].isEmpty())
            continue;
        QByteArray real;
        std::vector<std::string> names;
        Held::names(at, names);
        for (const std::string &one : names)
            if (const QByteArray name = QByteArray::fromStdString(one); name == parts[i] || Text::lossy(name) == parts[i])
                real = name;
        if (real.isEmpty())
            return {};
        if (i + 1 < parts.size()) {
            full += real + '/';
            at = Held::Fd(into(at, real.constData()));
            continue;
        }
        Held::Entry entry;
        if (!Held::look(at, real.toStdString(), entry) || !entry.regular())
            return {};
        const QByteArray name = beside(real, m_from, "damaged", 1);
        return move(at, real.constData(), at, name.constData()) ? full + name : QByteArray();
    }
    return {};
}

bool Placing::wipe(int parent, const std::string &name)
{
    if (unlinkat(parent, name.c_str(), 0) == 0 || errno == ENOENT)
        return true;
    Held::Fd fd(into(parent, name.c_str()));
    if (fd < 0 && errno == EACCES && fchmodat(parent, name.c_str(), 0700, AT_SYMLINK_NOFOLLOW) == 0) // a folder without rights was restored as one
        fd = Held::Fd(into(parent, name.c_str()));
    if (fd < 0)
        return false;
    fchmod(fd, 0700);
    std::vector<std::string> names;
    bool all = Held::names(fd, names);
    for (const std::string &one : names)
        all = wipe(fd, one) && all;
    return all && unlinkat(parent, name.c_str(), AT_REMOVEDIR) == 0;
}

QStringList Placing::tidy()
{
    QStringList said;
    QFile file(pending());
    if (!file.open(QIODevice::ReadOnly))
        return said;
    const QJsonObject was = QJsonDocument::fromJson(file.readAll()).object();
    const QByteArray parent = Text::unpack(was["parent"_L1].toString()), stage = Text::unpack(was["stage"_L1].toString()), name = Text::unpack(was["name"_L1].toString());
    const QString phase = was["phase"_L1].toString();
    const Held::Fd folder(open(parent.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (folder < 0) // its disk isn't here: another time
        return said;
    if (stage.startsWith(".vitro-backup-") && !stage.contains('/')) {
        const Held::Fd outer(into(folder, stage.constData())), inner(outer >= 0 ? into(outer, Inner) : -1);
        const auto rescue = [&](int from, const QByteArray &old, const QByteArray &wanted) {
            QByteArray to = wanted;
            for (int i = 2; !move(from, old.constData(), folder, to.constData()); ++i) {
                if (errno != EEXIST || i > 999)
                    return false;
                to = wanted + ' ' + QByteArray::number(i);
            }
            said << Text::name(parent + '/' + to);
            return true;
        };
        bool good = true;
        if (phase == "placing"_L1 && inner >= 0) {
            Held::Entry entry;
            if (Held::look(inner, name.toStdString(), entry) && QString::number(entry.ino) == was["ino"_L1].toString() && QString::number(entry.dev) == was["dev"_L1].toString())
                good = rescue(inner, name, Text::unpack(was["kept"_L1].toString())); // the one that was there before
        } else if (phase == "filling"_L1 && inner >= 0)
            good = rescue(outer, Inner, name);
        if (!good || !wipe(folder, stage.toStdString()))
            return said;
    }
    file.remove();
    return said;
}
