// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSysInfo>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <linux/ioprio.h>
#include <linux/landlock.h>
#include <poll.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

Secret::Secret(QByteArray &&value)
    : m_value(value.cbegin(), value.cend())
{
    explicit_bzero(value.data(), size_t(value.size()));
}

Secret::~Secret() { explicit_bzero(m_value.data(), m_value.size()); }

std::shared_ptr<const Secret> Secret::read(int fd)
{
    QByteArray all(4096, 0); // longer ones aren't taken
    qsizetype size = 0;
    for (ssize_t got; size < all.size() && ((got = ::read(fd, all.data() + size, size_t(all.size() - size))) > 0 || (got < 0 && errno == EINTR));)
        size += qMax<ssize_t>(0, got);
    close(fd);
    if (size == all.size())
        size = 0;
    qsizetype begin = 0; // restic takes no space around a password that it reads from a file, so nobody shall believe in one
    while (size > 0 && isspace(uchar(all[size - 1])))
        --size;
    while (begin < size && isspace(uchar(all[begin])))
        ++begin;
    memmove(all.data(), all.constData() + begin, size_t(size - begin));
    explicit_bzero(all.data() + size - begin, size_t(all.size() - size + begin));
    all.truncate(size - begin); // in place
    return !all.isEmpty() ? std::make_shared<const Secret>(std::move(all)) : nullptr;
}

namespace
{
// Only below these folders something may be made, changed or removed. Reading stays as it was
int wall(int only)
{
    constexpr __u64 all = LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_DIR | LANDLOCK_ACCESS_FS_MAKE_REG | LANDLOCK_ACCESS_FS_MAKE_SOCK | LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK | LANDLOCK_ACCESS_FS_MAKE_SYM | LANDLOCK_ACCESS_FS_REMOVE_FILE | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REFER | LANDLOCK_ACCESS_FS_TRUNCATE;
    if (syscall(SYS_landlock_create_ruleset, nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION) < 3)
        return -1; // Linux before 6.2: restic alone keeps to its folder
    landlock_ruleset_attr rules{};
    rules.handled_access_fs = all;
    const int fd = int(syscall(SYS_landlock_create_ruleset, &rules, sizeof rules.handled_access_fs, 0));
    const auto allow = [fd](int folder, __u64 access) {
        landlock_path_beneath_attr rule{};
        rule.allowed_access = access;
        rule.parent_fd = folder;
        if (folder >= 0)
            syscall(SYS_landlock_add_rule, fd, LANDLOCK_RULE_PATH_BENEATH, &rule, 0);
    };
    allow(only, all);
    const Held::Fd cache(open(QFile::encodeName(Engine::cache()).constData(), O_PATH | O_DIRECTORY | O_CLOEXEC)), null(open("/dev/null", O_PATH | O_CLOEXEC));
    allow(cache, all);
    allow(null, LANDLOCK_ACCESS_FS_WRITE_FILE);
    return fd;
}

QByteArrayList surroundings(bool calm)
{
    QByteArrayList out{"LC_ALL=C.UTF-8", "TMPDIR=" + QFile::encodeName(Engine::cache()) + "/tmp", "RESTIC_PROGRESS_FPS=3"};
    if (calm)
        out << "GOMAXPROCS=2";
    // nothing else: a RESTIC_REPOSITORY of a terminal has no say here
    for (const char *name : {"HOME", "PATH", "USER", "LOGNAME", "TZ", "SSH_AUTH_SOCK", "XDG_RUNTIME_DIR", "ASAN_OPTIONS"})
        if (const char *value = getenv(name))
            out << QByteArray(name) + '=' + value;
    return out;
}

void note(pid_t pid)
{
    QFile file(Engine::notes());
    QByteArrayList lines = file.open(QIODevice::ReadOnly) ? file.readAll().split('\n') : QByteArrayList();
    file.close();
    lines.removeAll(QByteArray());
    lines = lines.last(qMin<qsizetype>(100, lines.size()));
    lines << QByteArray::number(pid) + ' ' + QByteArray::number(QDateTime::currentSecsSinceEpoch());
    if (QSaveFile out(Engine::notes()); out.open(QIODevice::WriteOnly)) {
        out.write(lines.join('\n') + '\n');
        out.commit();
    }
}

std::vector<char *> pointers(QByteArrayList &list)
{
    std::vector<char *> out;
    for (QByteArray &one : list)
        out.push_back(one.data());
    out.push_back(nullptr);
    return out;
}
}

QString Engine::word(Kind kind)
{
    static const char *const words[] = {"", "partial", "noRepository", "locked", "password", "full", "gone", "network", "hostKey", "refused", "readOnly", "denied", "damaged", "stopped", "engine", "other"};
    return QString::fromLatin1(words[kind]);
}

QString Engine::program() { return QStandardPaths::findExecutable(u"restic"_s); }

QString Engine::version()
{
    const Password nobody = std::make_shared<const Secret>(QByteArray("-"));
    const Answer answer = run({"/nonexistent", Held::Fd(), {}}, nobody, {.words = {"version"}});
    return answer.ok() ? QString::fromUtf8(answer.out).section(u' ', 1, 1) : QString();
}

QString Engine::cache()
{
    static const QString path = [] {
        const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + u"/vitro-backup"_s;
        QDir().mkpath(path + u"/tmp"_s);
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        return path;
    }();
    return path;
}

QString Engine::notes()
{
    static const QString path = [] {
        const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + u"/vitro-backup"_s;
        QDir().mkpath(path);
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        return path + u"/started"_s;
    }();
    return path;
}

bool Engine::ours(const QJsonObject &lock)
{
    const qint64 pid = lock["pid"_L1].toInteger(), time = QDateTime::fromString(lock["time"_L1].toString(), Qt::ISODateWithMs).toSecsSinceEpoch();
    if (pid <= 0 || lock["hostname"_L1].toString() != QSysInfo::machineHostName())
        return false;
    QFile file(notes());
    if (!file.open(QIODevice::ReadOnly))
        return false;
    qint64 started = 0; // the last one with this number
    for (const QByteArray &line : file.readAll().split('\n'))
        if (line.startsWith(QByteArray::number(pid) + ' '))
            started = line.sliced(line.indexOf(' ') + 1).toLongLong();
    if (!started || time < started - 120)
        return false; // many computers have the same name
    QFile name(u"/proc/%1/comm"_s.arg(pid));
    return !name.open(QIODevice::ReadOnly) || name.readAll().trimmed() != "restic";
}

Engine::Kind Engine::judge(int code, const QByteArray &text)
{
    const auto says = [&text](std::initializer_list<const char *> words) { return std::any_of(words.begin(), words.end(), [&](const char *w) { return text.contains(w); }); };
    if (code == 0)
        return Fine;
    if (code == 130)
        return Stopped;
    if (code == 11)
        return Locked;
    if (code == 12)
        return WrongPassword;
    if (says({"no space left on device", "disk quota exceeded"}))
        return Full;
    if (says({"input/output error", "transport endpoint", "stale NFS file handle", "stale file handle", "no such device", "structure needs cleaning"}))
        return Gone;
    if (says({"Host key verification failed", "host key"}))
        return HostKey;
    if (says({"Permission denied (", "Too many authentication failures"}))
        return Refused;
    if (says({"unable to start the sftp session", "ssh command exited", "connection lost", "Could not resolve hostname", "Connection refused", "Connection timed out", "No route to host", "Network is unreachable", "Connection closed", "subsystem request failed"}))
        return Network;
    if (code == 10)
        return NoRepository;
    if (says({"ciphertext verification failed", "invalid data returned", "repository contains errors", "not found in repository", "not found in index", "does not match id", "hash mismatch", "unable to load index", "load index", "wrong data returned", "unexpected EOF"}))
        return Damaged;
    if (says({"read-only file system"}))
        return ReadOnly;
    if (code == 3)
        return Partial;
    if (says({"permission denied"}))
        return Denied;
    return Other;
}

// Is the disk that this folder is on still there? restic itself would try again for a quarter of an hour
static bool vanished(int folder)
{
    const Held::Fd again(openat(folder, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (again < 0 && (errno == EIO || errno == ENODEV || errno == ESTALE || errno == ENOTCONN))
        return true;
    struct stat s;
    return fstat(folder, &s) == 0 && major(s.st_dev) != 0 && access("/sys/dev/block", F_OK) == 0 && access(("/sys/dev/block/" + QByteArray::number(major(s.st_dev)) + ':' + QByteArray::number(minor(s.st_dev))).constData(), F_OK) != 0;
}

Engine::Answer Engine::run(const Place &place, const Password &password, const Order &order)
{
    Answer answer;
    const QString path = program();
    if (path.isEmpty())
        return {-1, NotInstalled, {}, {}};
    if (!password)
        return {-1, WrongPassword, {}, {}};
    QByteArrayList words{QFile::encodeName(path), "-r", place.folder >= 0 ? QByteArray("/proc/self/fd/3") : place.repository, "--password-file", "/proc/self/fd/4", "--cache-dir", QFile::encodeName(cache()) + "/restic"};
    for (QByteArray option : place.options) // restic reads each as a line of CSV
        words << "-o" << '"' + option.replace('"', "\"\"") + '"';
    words += order.words;
    QByteArrayList around = surroundings(order.calm);
    const std::vector<char *> argv = pointers(words), envp = pointers(around);

    const QByteArray temporary = QFile::encodeName(cache()) + "/tmp";
    int secret[2], out[2], err[2];
    if (pipe2(secret, O_CLOEXEC) != 0)
        return answer;
    Held::Fd secretOut(secret[0]), secretIn(secret[1]);
    if (pipe2(out, O_CLOEXEC) != 0)
        return answer;
    Held::Fd outOut(out[0]), outIn(out[1]);
    if (pipe2(err, O_CLOEXEC) != 0)
        return answer;
    Held::Fd errOut(err[0]), errIn(err[1]);
    if (write(secretIn, password->data(), password->size()) != ssize_t(password->size())) // it fits into the pipe
        return answer;
    secretIn = Held::Fd();
    const Held::Fd rules(order.only >= 0 ? wall(order.only) : -1);
    const pid_t parent = getpid(), child = fork();
    if (child == 0) { // only what is allowed after a fork of a program with threads
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (getppid() != parent)
            _exit(126);
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, nullptr);
        signal(SIGPIPE, SIG_DFL);
        setpgid(0, 0);
        // out of the way first, as the numbers may be the ones that are wanted
        const int in = fcntl(open("/dev/null", O_RDONLY), F_DUPFD, 20), o = fcntl(outIn, F_DUPFD, 20), e = fcntl(errIn, F_DUPFD, 20), s = fcntl(secretOut, F_DUPFD, 20), f = place.folder >= 0 ? fcntl(place.folder, F_DUPFD, 20) : -1, r = rules >= 0 ? fcntl(rules, F_DUPFD, 20) : -1, w = order.only >= 0 ? fcntl(order.only, F_DUPFD, 20) : -1;
        dup2(in, 0), dup2(o, 1), dup2(e, 2), dup2(s, 4);
        f >= 0 ? dup2(f, 3) : close(3);
        w >= 0 ? dup2(w, 5) : close(5);
        if (chdir(temporary.constData()) != 0) // it leaves copies of damaged files where it is
            _exit(126);
        if (order.calm) {
            setpriority(PRIO_PROCESS, 0, 19);
            syscall(SYS_ioprio_set, IOPRIO_WHO_PROCESS, 0, IOPRIO_PRIO_VALUE(IOPRIO_CLASS_IDLE, 0));
        }
        if (order.only >= 0) {
            prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
            if (r >= 0 && syscall(SYS_landlock_restrict_self, r, 0) != 0)
                _exit(126);
        }
        syscall(SYS_close_range, 6, ~0U, 0);
        execve(argv[0], argv.data(), envp.data());
        _exit(127);
    }
    if (child < 0)
        return answer;
    outIn = Held::Fd(), errIn = Held::Fd(), secretOut = Held::Fd();
    if (order.locks)
        note(child);

    QByteArray tail, rest[2]; // tail: what it complained about
    const auto take = [&](int which, bool last) {
        QByteArray &from = rest[which];
        for (qsizetype at; (at = from.indexOf('\n')) >= 0 || (last && !from.isEmpty());) {
            const QByteArray line = at < 0 ? from : from.first(at);
            from.remove(0, at < 0 ? from.size() : at + 1);
            const QJsonObject object = line.startsWith("{\"message_type\"") ? QJsonDocument::fromJson(line).object() : QJsonObject();
            const QString type = object["message_type"_L1].toString();
            if (type == "error"_L1 || type == "exit_error"_L1) {
                const QString said = object["message"_L1].isString() ? object["message"_L1].toString() : object["error"_L1]["message"_L1].toString();
                tail += said.toUtf8() + '\n';
                if (type == "exit_error"_L1)
                    answer.problem = said.section(u'\n', 0, 0); // the rest is for its programmers
            } else if (object.isEmpty() && which == 1)
                tail += line + '\n';
            if (tail.size() > 60'000)
                tail = tail.last(40'000);
            if (!object.isEmpty() && order.line)
                order.line(object);
            else if (which == 0)
                answer.out += line + '\n';
        }
    };
    QElapsedTimer asked, looked;
    looked.start();
    bool gone = false;
    pollfd both[2] = {{outOut, POLLIN, 0}, {errOut, POLLIN, 0}};
    while (both[0].fd >= 0 || both[1].fd >= 0) {
        poll(both, 2, order.stop ? 150 : 2000);
        if (!gone && place.folder >= 0 && looked.elapsed() > 2000) {
            gone = vanished(place.folder);
            looked.start();
        }
        if (gone || (order.stop && *order.stop)) {
            if (!asked.isValid()) {
                kill(child, SIGINT); // it puts its lock away
                asked.start();
            } else if (asked.elapsed() > (gone ? 3000 : 15'000))
                kill(-child, SIGKILL); // with the ssh that it waits for
        }
        for (int i = 0; i < 2; ++i) {
            if (both[i].fd < 0 || !both[i].revents)
                continue;
            char buffer[65536];
            const ssize_t got = read(both[i].fd, buffer, sizeof buffer);
            if (got > 0)
                rest[i].append(buffer, got);
            else if (got == 0 || errno != EINTR)
                both[i].fd = -1;
            take(i, both[i].fd < 0);
        }
    }
    int status = 0;
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) { }
    answer.code = WIFEXITED(status) ? WEXITSTATUS(status) : -WTERMSIG(status);
    answer.kind = gone && answer.code != 0 ? Gone : asked.isValid() && answer.code != 0 ? Stopped : answer.code == 127 ? NotInstalled : judge(answer.code, tail);
    if (answer.kind == Gone && gone)
        answer.problem.clear(); // only that it was stopped
    else if (answer.problem.isEmpty())
        answer.problem = QString::fromUtf8(tail).trimmed().section(u'\n', -1);
    if (answer.code < 0 && answer.kind != Stopped && answer.kind != Gone)
        answer.problem = u"restic was ended by signal %1"_s.arg(-answer.code);
    return answer;
}
