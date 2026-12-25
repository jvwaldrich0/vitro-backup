// SPDX-License-Identifier: GPL-3.0-or-later
#include "target.h"
#include "text.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <climits>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysmacros.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
const char *const Kinds[] = {"none", "folder", "disk", "sftp"};

QByteArray unescape(const QByteArray &field) // \040 is a space
{
    QByteArray out;
    for (qsizetype i = 0; i < field.size(); ++i)
        if (field[i] == '\\' && i + 3 < field.size()) {
            out += char(field.mid(i + 1, 3).toInt(nullptr, 8));
            i += 3;
        } else
            out += field[i];
    return out;
}
bool below(const QByteArray &path, const QByteArray &folder) { return path == folder || folder == "/" || path.startsWith(folder + '/'); }
QByteArray join(const QByteArray &a, const QByteArray &b) { return b.isEmpty() ? a : a == "/" ? '/' + b : a + '/' + b; }
QByteArray trimmed(QByteArray path)
{
    while (path.size() > 1 && path.endsWith('/'))
        path.chop(1);
    return path;
}
QString linked(const QByteArray &folder, const QByteArray &source) // the name of the link that leads to this device
{
    const QByteArray device = Mounts::real(source);
    const QFileInfoList links = QDir(QFile::decodeName(folder)).entryInfoList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &link : links)
        if (device.startsWith('/') && Mounts::real(QFile::encodeName(link.filePath())) == device)
            return link.fileName();
    return {};
}
}

QJsonObject Target::json() const
{
    return {{"kind"_L1, QLatin1StringView(Kinds[kind])}, {"path"_L1, Text::pack(path)}, {"source"_L1, source}, {"label"_L1, label}, {"user"_L1, user}, {"host"_L1, host}, {"port"_L1, port}};
}

Target Target::from(const QJsonObject &json)
{
    Target out;
    for (int i = 0; i < 4; ++i)
        if (json["kind"_L1].toString() == QLatin1StringView(Kinds[i]))
            out.kind = Kind(i);
    out.path = trimmed(Text::unpack(json["path"_L1].toString()));
    out.source = json["source"_L1].toString();
    out.label = json["label"_L1].toString();
    out.user = json["user"_L1].toString();
    out.host = json["host"_L1].toString();
    out.port = json["port"_L1].toInt();
    return out;
}

QString Target::name() const
{
    const QString where = Text::name(path);
    return kind == Disk ? (label.isEmpty() ? source : label) + (where.isEmpty() ? QString() : u" / "_s + where) : kind == Sftp ? (user.isEmpty() ? QString() : user + u'@') + host + u':' + where : where;
}

QByteArray Mounts::real(const QByteArray &path)
{
    char buffer[PATH_MAX];
    return realpath(path.constData(), buffer) ? QByteArray(buffer) : path;
}

QList<Mounts::One> Mounts::all() const
{
    QList<One> out;
    QFile file(QFile::decodeName(table));
    if (!file.open(QIODevice::ReadOnly))
        return out;
    for (const QByteArray &line : file.readAll().split('\n')) {
        const QByteArrayList f = line.split(' ');
        const qsizetype dash = f.indexOf("-");
        if (dash < 6 || f.size() < dash + 3)
            continue;
        out << One{f[0].toULongLong(), f[2], unescape(f[3]), unescape(f[4]), f[dash + 1], unescape(f[dash + 2])};
    }
    return out;
}

Mounts::One Mounts::at(const QByteArray &path) const
{
    One best;
    for (const One &one : all())
        if (below(path, one.path) && one.path.size() >= best.path.size()) // of two at one place the later one is seen
            best = one;
    return best;
}

QString Mounts::uuid(const QByteArray &source) const { return linked(uuids, source); }
QString Mounts::label(const QByteArray &source) const { return QString::fromUtf8(QByteArray(linked(labels, source).toUtf8().replace("\\x20", " "))); }

QStringList Mounts::drives(const QByteArray &path) const
{
    const QByteArray source = real(at(path).source);
    struct stat s;
    if (!source.startsWith('/') || stat(source.constData(), &s) != 0 || !S_ISBLK(s.st_mode))
        return {};
    QStringList out, open{QFileInfo(u"%1/%2:%3"_s.arg(QFile::decodeName(blocks)).arg(major(s.st_rdev)).arg(minor(s.st_rdev))).canonicalFilePath()};
    while (!open.isEmpty() && out.size() < 64) { // through encryption and LVM to what is below
        const QString one = open.takeLast();
        const QStringList slaves = QDir(one + u"/slaves"_s).entryList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot);
        for (const QString &slave : slaves)
            open << QFileInfo(one + u"/slaves/"_s + slave).canonicalFilePath();
        if (slaves.isEmpty() && !one.isEmpty())
            out << (QFile::exists(one + u"/partition"_s) ? one.section(u'/', 0, -2) : one);
    }
    return out;
}

Targets::Reach Targets::reach(const Target &target, const Mounts &mounts)
{
    Reach out;
    if (target.kind == Target::Sftp) {
        out.remote = true;
        if (!plausible(target)) {
            out.waits = u"folder"_s;
            return out;
        }
        out.path = target.path;
        out.place.repository = "sftp:" + target.host.toUtf8() + ':' + target.path;
        QByteArray command;
        for (const QByteArray &word : ssh(target)) // restic takes it apart again, no shell sees it
            command += (command.isEmpty() ? "" : " ") + (word.contains(' ') ? '\'' + word + '\'' : word);
        out.place.options << "sftp.command=" + command;
        return out;
    }
    QByteArray path = target.path;
    Mounts::One mount;
    if (target.kind == Target::Disk) {
        out.waits = u"disk"_s;
        const QByteArray device = Mounts::real(mounts.uuids + '/' + target.source.toUtf8());
        if (target.source.isEmpty() || target.source.contains(u'/'))
            return out;
        for (const Mounts::One &one : mounts.all())
            if (one.root == "/" && one.source.startsWith('/') && Mounts::real(one.source) == device && device != mounts.uuids + '/' + target.source.toUtf8())
                mount = one;
        if (mount.path.isEmpty())
            return out;
        path = join(mount.path, target.path);
    } else {
        out.waits = u"folder"_s;
        mount = mounts.at(path);
        if (path.isEmpty() || (!target.source.isEmpty() && mount.source != target.source.toUtf8()))
            return out; // the disk that was there isn't, or there is another one now
    }
    Held::Fd folder(open(path.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    Held::Entry entry;
    if (folder < 0 || !Held::look(folder, "", entry) || (target.kind == Target::Disk && entry.mount != mount.id))
        return out;
    out.waits.clear();
    out.path = path;
    out.place.folder = std::move(folder);
    return out;
}

Target Targets::describe(const QByteArray &folder, const Mounts &mounts)
{
    Target out;
    out.path = trimmed(Mounts::real(folder));
    const Mounts::One mount = mounts.at(out.path), root = mounts.at("/");
    out.kind = Target::Folder;
    out.source = QString::fromUtf8(mount.source);
    const QString uuid = mounts.uuid(mount.source);
    if (uuid.isEmpty() || mount.root != "/" || mount.source == root.source)
        return out;
    out.kind = Target::Disk;
    out.source = uuid;
    out.label = mounts.label(mount.source);
    if (out.label.isEmpty())
        out.label = Text::name(mount.path.sliced(mount.path.lastIndexOf('/') + 1));
    out.path = out.path == mount.path ? QByteArray() : out.path.sliced(mount.path.size() + 1);
    return out;
}

bool Targets::holds(int folder) { return faccessat(folder, "config", F_OK, 0) == 0 && faccessat(folder, "keys", F_OK, 0) == 0 && faccessat(folder, "data", F_OK, 0) == 0; }

bool Targets::empty(int folder)
{
    std::vector<std::string> names;
    return Held::names(folder, names) && std::all_of(names.begin(), names.end(), [](const std::string &n) { return n == "lost+found" || n.starts_with(".Trash-"); });
}

bool Targets::inside(int folder, const QByteArray &source)
{
    Held::Fd at(fcntl(folder, F_DUPFD_CLOEXEC, 0));
    struct stat wanted, here, before{};
    if (stat(source.constData(), &wanted) != 0)
        return false;
    for (int depth = 0; at >= 0 && depth < 4096 && fstat(at, &here) == 0; ++depth) {
        if (here.st_dev == wanted.st_dev && here.st_ino == wanted.st_ino)
            return true;
        if (depth > 0 && here.st_dev == before.st_dev && here.st_ino == before.st_ino)
            return false; // the top
        before = here;
        at = Held::Fd(openat(at, "..", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    }
    return false;
}

bool Targets::same(const QByteArray &target, const QByteArray &source, const Mounts &mounts)
{
    struct stat a, b;
    if (stat(target.constData(), &a) == 0 && stat(source.constData(), &b) == 0 && a.st_dev == b.st_dev)
        return true;
    const QStringList mine = mounts.drives(source);
    for (const QString &drive : mounts.drives(target))
        if (mine.contains(drive))
            return true;
    return false;
}

QJsonArray Targets::disks(const Mounts &mounts, const QByteArray &home)
{
    static const QSet<QByteArray> kinds{"ext2", "ext3", "ext4", "btrfs", "xfs", "f2fs", "vfat", "exfat", "ntfs", "ntfs3", "fuseblk", "bcachefs", "zfs"};
    QJsonArray out;
    QSet<QByteArray> seen{mounts.at("/").source, mounts.at(home).source};
    for (const Mounts::One &one : mounts.all()) {
        struct statvfs s;
        if (!kinds.contains(one.type) || one.root != "/" || one.path.startsWith("/boot") || one.path.startsWith("/efi") || seen.contains(one.source) || access(one.path.constData(), R_OK | X_OK) != 0 || statvfs(one.path.constData(), &s) != 0 || (s.f_flag & ST_RDONLY))
            continue;
        seen << one.source;
        const Target target = describe(one.path, mounts);
        out << QJsonObject{{"path"_L1, Text::pack(one.path)}, {"name"_L1, target.kind == Target::Disk ? target.label : Text::name(one.path)}, {"free"_L1, double(s.f_bavail) * double(s.f_frsize)}, {"size"_L1, double(s.f_blocks) * double(s.f_frsize)}, {"writable"_L1, access(one.path.constData(), W_OK) == 0}, {"same"_L1, same(one.path, home, mounts)}};
    }
    return out;
}

bool Targets::plausible(const Target &target)
{
    static const QRegularExpression host(u"^[A-Za-z0-9_\\[][A-Za-z0-9._:%\\]-]{0,253}$"_s), user(u"^[A-Za-z0-9_][A-Za-z0-9._@+-]{0,63}$"_s);
    return host.match(target.host).hasMatch() && (target.user.isEmpty() || user.match(target.user).hasMatch()) && target.port >= 0 && target.port < 65536 && target.path.startsWith('/') && !target.path.contains('\n') && !target.path.contains('\0');
}

QString Targets::known() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + u"/vitro-backup/known_hosts"_s; }

QByteArrayList Targets::ssh(const Target &target)
{
    // it never asks for anything, as nobody may be there to answer
    QByteArrayList out{QFile::encodeName(QStandardPaths::findExecutable(u"ssh"_s)), "-oBatchMode=yes", "-oStrictHostKeyChecking=yes", "-oConnectTimeout=20", "-oServerAliveInterval=15", "-oServerAliveCountMax=4", "-oControlMaster=no", "-oControlPath=none", "-oClearAllForwardings=yes", "-oPermitLocalCommand=no", "-oUserKnownHostsFile=~/.ssh/known_hosts \"" + QFile::encodeName(known()) + '"'};
    if (target.port)
        out << "-p" << QByteArray::number(target.port);
    if (!target.user.isEmpty())
        out << "-l" << target.user.toUtf8();
    return out << target.host.toUtf8() << "-s" << "sftp";
}

QJsonObject Targets::scan(const Target &target)
{
    if (!plausible(target))
        return {{"problem"_L1, u"name"_s}};
    // what ~/.ssh/config makes of the name
    QProcess tell;
    tell.start(u"ssh"_s, {u"-G"_s, target.host});
    tell.waitForFinished(10'000);
    QString host = target.host, port = QString::number(target.port ? target.port : 22), alias;
    for (const QByteArray &line : tell.readAllStandardOutput().split('\n')) {
        const QString key = QString::fromUtf8(line).section(u' ', 0, 0), value = QString::fromUtf8(line).section(u' ', 1);
        if (key == "hostname"_L1)
            host = value;
        else if (key == "port"_L1 && !target.port)
            port = value;
        else if (key == "hostkeyalias"_L1)
            alias = value;
    }
    if (host.startsWith(u'-'))
        return {{"problem"_L1, u"name"_s}};
    QProcess ask;
    ask.start(u"ssh-keyscan"_s, {u"-T"_s, u"15"_s, u"-t"_s, u"ed25519,ecdsa,rsa"_s, u"-p"_s, port, u"--"_s, host});
    ask.waitForFinished(40'000);
    QByteArray lines;
    for (QByteArray line : ask.readAllStandardOutput().split('\n'))
        if (!line.isEmpty() && !line.startsWith('#')) {
            if (!alias.isEmpty())
                line = alias.toUtf8() + line.sliced(qMax<qsizetype>(0, line.indexOf(' ')));
            lines += line + '\n';
        }
    if (lines.isEmpty())
        return {{"problem"_L1, u"network"_s}};
    QProcess print;
    print.start(u"ssh-keygen"_s, {u"-lf"_s, u"-"_s});
    print.write(lines);
    print.closeWriteChannel();
    print.waitForFinished(10'000);
    QStringList prints;
    for (const QByteArray &line : print.readAllStandardOutput().split('\n'))
        if (const QString text = QString::fromUtf8(line); !text.isEmpty())
            prints << text.section(u' ', 1, 1) + u' ' + text.section(u' ', -1);
    return {{"host"_L1, host}, {"fingerprint"_L1, prints.join(u'\n')}, {"lines"_L1, QString::fromUtf8(lines)}};
}

bool Targets::trust(const QString &lines)
{
    QDir().mkpath(QFileInfo(known()).path());
    QFile file(known());
    return file.open(QIODevice::Append) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) && file.write(lines.toUtf8()) > 0 && file.flush();
}
