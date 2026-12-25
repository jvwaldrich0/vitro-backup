// SPDX-License-Identifier: GPL-3.0-or-later
#include "work.h"
#include "placing.h"
#include "text.h"

#include <QDir>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
constexpr const char *Own = "vitro-backup"; // the folder that is made where other things are too
constexpr qsizetype Most = 200; // names in an answer; the counts are always whole

qint64 when(const QJsonValue &time) // ms. Qt would round the nanoseconds of restic, and files are compared by this
{
    QString text = time.toString();
    if (const qsizetype dot = text.indexOf(u'.'); dot > 0) {
        qsizetype end = dot + 1;
        while (end < text.size() && text[end].isDigit())
            ++end;
        text.replace(dot, end - dot, u'.' + text.sliced(dot + 1, end - dot - 1).leftJustified(3, u'0', true));
    }
    return QDateTime::fromString(text, Qt::ISODateWithMs).toMSecsSinceEpoch();
}
qint64 modified(const Held::Entry &entry) { return entry.modified >= 0 ? entry.modified / 1'000'000 : (entry.modified - 999'999) / 1'000'000; }
QByteArray parentOf(const QByteArray &path) { const qsizetype at = path.lastIndexOf('/'); return at <= 0 ? QByteArray("/") : path.first(at); }
QByteArray nameOf(const QByteArray &path) { return path.sliced(path.lastIndexOf('/') + 1); }
QByteArray join(const QByteArray &folder, const QByteArray &name) { return folder == "/" ? '/' + name : folder + '/' + name; }
bool hex(const QString &id) { return id.size() == 64 && std::all_of(id.cbegin(), id.cend(), [](QChar c) { return c.isDigit() || (c >= u'a' && c <= u'f'); }); }
QByteArray at(const QString &snapshot, const QByteArray &path) { return path == "/" ? snapshot.toLatin1() : snapshot.toLatin1() + ':' + path; }
QJsonArray shown(const QByteArrayList &list)
{
    QJsonArray out;
    for (const QByteArray &one : list.first(qMin(Most, list.size())))
        out << Text::name(one);
    return out;
}
// how a node of a backup stands to what is there now
QString now(int folder, const QByteArray &name, const QString &type, qint64 size, qint64 time)
{
    Held::Entry entry;
    if (folder < 0 || !Held::look(folder, name.toStdString(), entry))
        return u"gone"_s;
    const QString kind = entry.folder() ? u"dir"_s : entry.link() ? u"symlink"_s : entry.regular() ? u"file"_s : u"other"_s;
    if (type != kind && !(kind == "other"_L1 && type != "dir"_L1 && type != "file"_L1 && type != "symlink"_L1))
        return u"changed"_s;
    if (type == "dir"_L1)
        return u"there"_s;
    return type != "file"_L1 || (entry.length == size && modified(entry) == time) ? u"same"_s : u"changed"_s;
}
}

Work::Work(const Around &around, const Plan &plan, Password password, const std::atomic_bool *stop, Progress progress)
    : m_around(around)
    , m_plan(plan)
    , m_password(std::move(password))
    , m_stop(stop)
    , m_progress(std::move(progress))
{
}

QJsonObject Work::failed(const QString &result, const QString &detail) { return {{"result"_L1, result}, {"detail"_L1, detail}}; }

QJsonObject Work::from(const Engine::Answer &answer) const
{
    return {{"result"_L1, Engine::word(answer.kind)}, {"detail"_L1, answer.ok() ? QString() : answer.problem}};
}

void Work::tell(const QString &phase, double percent, const QJsonObject &more)
{
    if (!m_progress)
        return;
    QJsonObject out = more;
    out["phase"_L1] = phase;
    out["percent"_L1] = percent;
    m_progress(out);
}

Engine::Answer Work::run(QByteArrayList words, const std::function<void(const QJsonObject &)> &line, bool locks, int only)
{
    return Engine::run(m_reach.place, m_password, {.words = std::move(words), .line = line, .stop = m_stop, .calm = m_calm, .only = only, .locks = locks});
}

QJsonObject Work::open()
{
    m_reach = Targets::reach(m_plan.target, m_around.mounts);
    if (!m_reach.waits.isEmpty())
        return failed(m_reach.waits);
    if (!m_reach.remote)
        for (const QByteArray &source : m_plan.sources)
            if (Targets::inside(m_reach.place.folder, source))
                return failed(u"inside"_s, Text::name(source));
    if (Engine::program().isEmpty())
        return failed(u"engine"_s);
    return {};
}

QJsonObject Work::loosen()
{
    const Engine::Answer list = run({"list", "locks", "--no-lock"});
    if (!list.ok())
        return from(list);
    QStringList others;
    int mine = 0;
    for (const QByteArray &id : list.out.split('\n')) {
        if (id.isEmpty())
            continue;
        const Engine::Answer lock = run({"cat", "lock", id, "--no-lock"});
        const QJsonObject who = QJsonDocument::fromJson(lock.out).object();
        if (who.isEmpty())
            continue; // it is gone already
        if (Engine::ours(who))
            ++mine;
        else
            others << u"%1, %2"_s.arg(who["hostname"_L1].toString(), QDateTime::fromMSecsSinceEpoch(when(who["time"_L1])).toString(Qt::ISODate));
    }
    if (!others.isEmpty())
        return failed(u"locked"_s, others.join(u'\n'));
    if (mine) // each one is of a process that doesn't exist any more, which is what this looks for too
        if (const Engine::Answer gone = run({"unlock"}); !gone.ok())
            return from(gone);
    return {};
}

QJsonObject Work::unlock()
{
    if (const QJsonObject no = open(); !no.isEmpty())
        return no;
    return from(run({"unlock", "--remove-all"}));
}

Survey::Wanted Work::wanted() const
{
    Survey::Wanted out;
    out.sources = m_plan.sources;
    if (m_plan.system) {
        for (const QByteArray &extra : {m_around.etc, QFile::encodeName(m_around.lists)}) {
            const bool inside = std::any_of(out.sources.cbegin(), out.sources.cend(), [&](const QByteArray &s) { return extra == s || extra.startsWith(s + '/') || s == "/"; });
            if (!inside && !extra.isEmpty() && QFile::exists(QFile::decodeName(extra)))
                out.sources << extra;
        }
    }
    out.excluded = m_plan.excluded;
    out.home = m_around.home;
    out.repository = m_reach.path;
    out.caches = m_plan.caches;
    out.trash = m_plan.trash;
    out.flatpaks = m_plan.flatpaks;
    out.machines = m_plan.machines;
    return out;
}

void Work::lists()
{
    if (!m_plan.system || m_around.lists.isEmpty())
        return;
    QDir().mkpath(m_around.lists);
    static const struct { const char *file; const char *program; QStringList words; } all[] = {
        {"packages.txt", "pacman", {u"-Qqen"_s}},
        {"packages-foreign.txt", "pacman", {u"-Qqem"_s}},
        {"flatpak.txt", "flatpak", {u"list"_s, u"--app"_s, u"--columns=application,origin,installation"_s}},
        {"services.txt", "systemctl", {u"list-unit-files"_s, u"--state=enabled"_s, u"--no-legend"_s, u"--no-pager"_s}},
        {"services-user.txt", "systemctl", {u"--user"_s, u"list-unit-files"_s, u"--state=enabled"_s, u"--no-legend"_s, u"--no-pager"_s}},
    };
    for (const auto &one : all) {
        QProcess process;
        process.setStandardErrorFile(QProcess::nullDevice());
        process.start(QString::fromLatin1(one.program), one.words, QIODevice::ReadOnly);
        if (!process.waitForFinished(20'000) || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
            continue; // the list from before stays
        const QByteArray said = process.readAllStandardOutput();
        const QString path = m_around.lists + u'/' + QString::fromLatin1(one.file);
        QFile old(path);
        if (old.open(QIODevice::ReadOnly) && old.readAll() == said)
            continue;
        if (QSaveFile file(path); file.open(QIODevice::WriteOnly)) {
            file.write(said);
            file.commit();
        }
    }
}

QJsonObject Work::probe()
{
    if (m_plan.target.kind == Target::Folder) // on a disk of its own it is found by the number of the disk
        m_plan.target = Targets::describe(m_plan.target.path, m_around.mounts);
    Target &target = m_plan.target;
    m_reach = Targets::reach(target, m_around.mounts);
    if (!m_reach.waits.isEmpty())
        return failed(m_reach.waits);
    QJsonObject out{{"result"_L1, QString()}, {"free"_L1, -1}, {"same"_L1, false}, {"remote"_L1, m_reach.remote}};
    bool exists = false;
    if (!m_reach.remote) {
        for (const QByteArray &source : m_plan.sources)
            if (Targets::inside(m_reach.place.folder, source))
                return failed(u"inside"_s, Text::name(source));
        for (const QByteArray &source : m_plan.sources)
            out["same"_L1] = out["same"_L1].toBool() || Targets::same(m_reach.path, source, m_around.mounts);
        exists = Targets::holds(m_reach.place.folder);
        if (!exists && !Targets::empty(m_reach.place.folder)) { // other things are here
            const Held::Fd own(openat(m_reach.place.folder, Own, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
            exists = own >= 0 && Targets::holds(own);
            if (own >= 0 && !exists && !Targets::empty(own))
                return failed(u"taken"_s, Text::name(m_reach.path + '/' + Own));
            target.path = target.path.isEmpty() ? QByteArray(Own) : target.path + '/' + Own;
            m_reach.path += QByteArray("/") + Own;
        }
        struct statvfs s;
        if (fstatvfs(m_reach.place.folder, &s) == 0)
            out["free"_L1] = double(s.f_bavail) * double(s.f_frsize);
        if (!exists && faccessat(m_reach.place.folder, ".", W_OK, AT_EACCESS) != 0)
            return failed(u"denied"_s);
    }
    out["exists"_L1] = exists;
    out["target"_L1] = target.json();
    out["name"_L1] = target.name();
    out["place"_L1] = m_reach.remote ? target.name() : Text::name(m_reach.path); // in full, as it is right now
    if (Engine::program().isEmpty())
        return failed(u"engine"_s);
    if (m_reach.remote || (exists && m_password)) {
        if (!m_reach.remote)
            m_reach = Targets::reach(target, m_around.mounts);
        const Password any = m_password ? m_password : std::make_shared<const Secret>(QByteArray("-"));
        const Engine::Answer answer = Engine::run(m_reach.place, any, {.words = {"cat", "config", "--no-lock", "--json"}, .stop = m_stop});
        if (answer.kind == Engine::NoRepository)
            exists = false;
        else if (answer.ok() || (answer.kind == Engine::WrongPassword && !m_password))
            exists = true;
        else
            return from(answer);
        out["exists"_L1] = exists;
    }
    return out;
}

QJsonObject Work::create()
{
    m_reach = Targets::reach(m_plan.target, m_around.mounts);
    if (m_reach.waits == "folder"_L1 || (m_plan.target.kind == Target::Disk && !m_reach.waits.isEmpty() && nameOf('/' + m_plan.target.path) == Own)) { // our own folder isn't there yet
        Target above = m_plan.target;
        if (nameOf('/' + above.path) != Own)
            return failed(m_reach.waits);
        above.path.chop(qMin(above.path.size(), qsizetype(strlen(Own)) + (above.path.size() > qsizetype(strlen(Own)) ? 1 : 0)));
        const Targets::Reach parent = Targets::reach(above, m_around.mounts);
        if (!parent.waits.isEmpty())
            return failed(parent.waits);
        if (mkdirat(parent.place.folder, Own, 0700) != 0 && errno != EEXIST)
            return failed(errno == ENOSPC ? u"full"_s : errno == EROFS ? u"readOnly"_s : u"denied"_s, QString::fromLocal8Bit(strerror(errno)));
    }
    if (const QJsonObject no = open(); !no.isEmpty())
        return no;
    if (!m_reach.remote && (Targets::holds(m_reach.place.folder) || !Targets::empty(m_reach.place.folder)))
        return failed(u"taken"_s, Text::name(m_reach.path));
    if (const Engine::Answer made = run({"init", "--json"}); !made.ok())
        return from(made);
    return from(run({"cat", "config", "--no-lock", "--json"})); // it opens again
}

QJsonObject Work::survey()
{
    m_reach = Targets::reach(m_plan.target, m_around.mounts); // it may be missing
    lists();
    const Survey found = Survey::look(wanted(), m_stop, [this](qint64 files, qint64 bytes) { tell(u"looking"_s, -1, {{"files"_L1, files}, {"bytes"_L1, bytes}}); });
    if (found.stopped)
        return failed(u"stopped"_s);
    QJsonObject out = found.json();
    QJsonArray busy;
    for (const Busy &one : databases(found, m_around.proc))
        busy << QJsonObject{{"name"_L1, Text::name(one.path)}, {"program"_L1, one.program}};
    out["busy"_L1] = busy;
    out["result"_L1] = QString();
    return out;
}

QJsonObject Work::mark(const QString &snapshot)
{
    if (const QJsonObject no = open(); !no.isEmpty())
        return no;
    QString fresh = snapshot;
    const Engine::Answer answer = run({"tag", "--json", "--add", "complete", snapshot.toLatin1()}, [&](const QJsonObject &line) {
        if (line["message_type"_L1].toString() == "changed"_L1 && line["old_snapshot_id"_L1].toString() == snapshot)
            fresh = line["new_snapshot_id"_L1].toString();
    }, true);
    QJsonObject out = from(answer);
    out["snapshot"_L1] = fresh;
    return out;
}

QJsonObject Work::backup(qint64 oldFiles, qint64 oldBytes)
{
    QElapsedTimer clock;
    clock.start();
    tell(u"looking"_s);
    if (const QJsonObject no = open(); !no.isEmpty())
        return no;
    // a lock that a crash left is in nobody's way here, but the marking and the cleaning afterwards need it gone
    const QJsonObject held = loosen();
    if (const QString why = held["result"_L1].toString(); !why.isEmpty() && why != "locked"_L1)
        return held;
    lists();
    const Survey found = Survey::look(wanted(), m_stop, [this](qint64 files, qint64 bytes) { tell(u"looking"_s, -1, {{"files"_L1, files}, {"bytes"_L1, bytes}}); });
    if (found.stopped)
        return failed(u"stopped"_s);
    if (found.sources.isEmpty())
        return failed(u"nothing"_s);
    QByteArrayList words{"backup", "--json", "--no-scan", "--one-file-system", "--tag", "vitro-backup", "--tag", "plan-" + m_plan.id.toLatin1()};
    const QByteArrayList without = found.patterns();
    for (const QByteArray &one : without)
        words << "--exclude" << one;
    words << "--" << found.sources;

    struct timespec start;
    clock_gettime(CLOCK_REALTIME_COARSE, &start); // the clock that the times of files come from
    QJsonObject summary;
    QByteArrayList bad;
    QSet<QByteArray> seen;
    int healed = 0, vanished = 0, errors = 0;
    const Engine::Answer answer = run(words, [&](const QJsonObject &line) {
        const QString type = line["message_type"_L1].toString();
        if (type == "status"_L1) {
            const double bytes = line["bytes_done"_L1].toDouble(), files = line["files_done"_L1].toDouble();
            const QJsonArray current = line["current_files"_L1].toArray();
            // small files take long too, so both count
            const double part = (found.bytes > 0 ? bytes / double(found.bytes) : 1) * 0.8 + (found.files > 0 ? files / double(found.files) : 1) * 0.2;
            tell(u"copying"_s, qBound(0.0, part * 100, 99.0), {{"bytes"_L1, bytes}, {"files"_L1, files}, {"total"_L1, found.bytes}, {"item"_L1, current.isEmpty() ? QString() : Text::name(current.first().toString().toUtf8())}});
        } else if (type == "summary"_L1)
            summary = line;
        else if (type == "error"_L1) {
            const QByteArray item = line["item"_L1].toString().toUtf8();
            struct stat s;
            if (item.isEmpty() || seen.contains(item))
                return;
            seen << item;
            ++errors;
            if (line["error"_L1]["message"_L1].toString().contains("not found in the repository index; storing the file again"_L1))
                ++healed; // it was damaged there, and is whole again
            else if (!item.contains("\xef\xbf\xbd") && lstat(item.constData(), &s) != 0 && errno == ENOENT)
                ++vanished; // deleted meanwhile, as programs do with temporary files
            else
                bad << item;
        }
    }, true);
    if (answer.kind != Engine::Fine && answer.kind != Engine::Partial && answer.code != 3)
        return from(answer);
    const QString id = summary["snapshot_id"_L1].toString();
    if (!hex(id))
        return failed(u"other"_s, answer.problem);
    for (const QByteArray &one : found.missing)
        bad << one;

    tell(u"finishing"_s, 99);
    QByteArrayList changed = Survey::look(wanted(), m_stop, nullptr, start.tv_sec * 1'000'000'000LL + start.tv_nsec).changed;
    const QByteArray own = QFile::encodeName(Engine::notes().section(u'/', 0, -2)) + '/', cache = QFile::encodeName(Engine::cache()) + '/', lists = m_around.lists.isEmpty() ? own : QFile::encodeName(m_around.lists) + '/';
    changed.removeIf([&](const QByteArray &one) { return one.startsWith(own) || one.startsWith(cache) || one.startsWith(lists); });
    QJsonArray busy;
    const QList<Busy> open = databases(found, m_around.proc);
    for (const Busy &one : open.first(qMin(Most, open.size())))
        busy << QJsonObject{{"name"_L1, Text::name(one.path)}, {"program"_L1, one.program}};

    const qint64 files = summary["total_files_processed"_L1].toInteger(), bytes = summary["total_bytes_processed"_L1].toInteger();
    // without an error that can be named, an exit code that isn't 0 is never good
    const bool complete = bad.isEmpty() && (answer.code == 0 || errors > 0);
    QJsonObject out{{"result"_L1, complete ? QString() : u"partial"_s}, {"detail"_L1, complete ? QString() : answer.problem}, {"snapshot"_L1, id}, {"files"_L1, files}, {"bytes"_L1, bytes}, {"added"_L1, summary["data_added_packed"_L1]}, {"seconds"_L1, clock.elapsed() / 1000},
        {"unreadable"_L1, shown(bad)}, {"unreadableCount"_L1, bad.size()}, {"changed"_L1, shown(changed)}, {"changedCount"_L1, changed.size()}, {"busy"_L1, busy}, {"healed"_L1, healed}, {"vanished"_L1, vanished}, {"left"_L1, found.left.size()}, {"shrunk"_L1, Policy::shrunk(files, bytes, oldFiles, oldBytes)}};
    if (complete) {
        const QJsonObject marked = mark(id);
        out["marked"_L1] = marked["result"_L1].toString().isEmpty();
        if (hex(marked["snapshot"_L1].toString()))
            out["snapshot"_L1] = marked["snapshot"_L1];
    }
    return out;
}

QJsonObject Work::snapshots(bool all)
{
    if (const QJsonObject no = open(); !no.isEmpty())
        return no;
    m_calm = false;
    QByteArrayList words{"snapshots", "--json", "--no-lock"};
    if (!all)
        words << "--tag" << "plan-" + m_plan.id.toLatin1();
    const Engine::Answer answer = run(words);
    QJsonObject out = from(answer);
    QJsonArray list;
    for (const Snapshot &one : Snapshot::read(answer.out))
        list << one.json();
    out["snapshots"_L1] = list;
    return out;
}

QJsonObject Work::clean(const QString &lastGood, bool pretend, bool prune)
{
    tell(u"cleaning"_s);
    if (const QJsonObject no = open(); !no.isEmpty())
        return no;
    if (!pretend)
        if (const QJsonObject held = loosen(); !held.isEmpty())
            return held;
    const QByteArray plan = "plan-" + m_plan.id.toLatin1();
    const Engine::Answer all = run({"snapshots", "--json", "--no-lock", "--tag", plan});
    if (!all.ok())
        return from(all);
    // restic applies the rules, to the complete ones only: an incomplete one must not push a good one out
    const Engine::Answer rules = run(QByteArrayList{"forget", "--dry-run", "--json", "--no-lock", "--group-by", "", "--tag", plan + ",complete"} + Policy::words(m_plan.keep));
    if (!rules.ok())
        return from(rules);
    QStringList byRules;
    for (const QJsonValue &group : QJsonDocument::fromJson(rules.out).array())
        for (const QJsonValue &one : group["remove"_L1].toArray())
            byRules << one["id"_L1].toString();
    const QList<Snapshot> mine = Snapshot::read(all.out);
    QString refused;
    const QStringList leaving = Policy::leaving(mine, byRules, lastGood, QDateTime::currentMSecsSinceEpoch(), &refused);
    QJsonArray list;
    for (const Snapshot &one : mine)
        if (leaving.contains(one.id))
            list << one.json();
    QJsonObject out{{"result"_L1, QString()}, {"refused"_L1, refused}, {"leaving"_L1, list}, {"stay"_L1, mine.size() - list.size()}, {"removed"_L1, 0}, {"pruned"_L1, false}};
    if (pretend || !refused.isEmpty())
        return out;
    if (!leaving.isEmpty()) {
        QByteArrayList words{"forget", "--json"};
        for (const QString &id : leaving)
            words << id.toLatin1();
        if (const Engine::Answer gone = run(words, nullptr, true); !gone.ok())
            return from(gone);
        out["removed"_L1] = leaving.size();
    }
    if (prune) {
        QByteArrayList words{"prune"};
        struct statvfs s;
        if (!m_reach.remote && fstatvfs(m_reach.place.folder, &s) == 0 && double(s.f_bavail) * double(s.f_frsize) < 2e9)
            words << "--max-repack-size" << "0"; // there is no room to put anything together anew, only to delete
        if (const Engine::Answer done = run(words, nullptr, true); !done.ok())
            return from(done);
        out["pruned"_L1] = true;
    }
    return out;
}

QJsonObject Work::check(int parts)
{
    tell(u"checking"_s);
    if (const QJsonObject no = open(); !no.isEmpty())
        return no;
    if (const QJsonObject held = loosen(); !held.isEmpty())
        return held;
    const QByteArray part = parts > 1 ? "--read-data-subset=" + QByteArray::number(m_around.check % parts + 1) + '/' + QByteArray::number(parts) : QByteArray("--read-data");
    QJsonObject summary;
    const Engine::Answer answer = run({"check", "--json", part}, [&](const QJsonObject &line) {
        if (line["message_type"_L1].toString() == "summary"_L1)
            summary = line;
    }, true);
    QJsonObject out = from(answer);
    if (answer.kind == Engine::Other && summary["num_errors"_L1].toInt() > 0)
        out["result"_L1] = u"damaged"_s;
    out["packs"_L1] = summary["broken_packs"_L1].toArray();
    return out;
}

QJsonObject Work::repair()
{
    if (const QJsonObject no = open(); !no.isEmpty())
        return no;
    if (const QJsonObject held = loosen(); !held.isEmpty())
        return held;
    tell(u"repairing"_s, 5);
    if (const Engine::Answer index = run({"repair", "index"}, nullptr, true); !index.ok())
        return from(index);
    tell(u"repairing"_s, 20);
    QJsonObject state = check(1); // all of it
    if (state["result"_L1].toString() != "damaged"_L1 && !state["result"_L1].toString().isEmpty())
        return state;
    QByteArrayList packs{"repair", "packs"};
    for (const QJsonValue &one : state["packs"_L1].toArray())
        if (hex(one.toString()))
            packs << one.toString().toLatin1();
    if (packs.size() > 2)
        if (const Engine::Answer done = run(packs, nullptr, true); !done.ok())
            return from(done);
    // what is still on this computer is stored again
    const QJsonObject fresh = backup(0, 0);
    if (const QString result = fresh["result"_L1].toString(); !result.isEmpty() && result != "partial"_L1)
        return fresh;
    tell(u"repairing"_s, 80);
    state = check(1);
    QJsonObject out{{"result"_L1, QString()}, {"lost"_L1, false}, {"backup"_L1, fresh}};
    if (state["result"_L1].toString() == "damaged"_L1) { // the rest exists nowhere any more
        out["lost"_L1] = true;
        if (const Engine::Answer cut = run({"repair", "snapshots", "--forget"}, nullptr, true); !cut.ok())
            return from(cut);
        state = check(1);
    }
    out["result"_L1] = state["result"_L1];
    out["detail"_L1] = state["detail"_L1];
    return out;
}

QJsonArray Work::tree(const QString &snapshot, const QByteArray &path, Engine::Answer *answer)
{
    if (!hex(snapshot) || !path.startsWith('/'))
        return {};
    *answer = run({"cat", "tree", at(snapshot, path), "--no-lock"});
    return QJsonDocument::fromJson(answer->out).object()["nodes"_L1].toArray();
}

QJsonObject Work::browse(const QString &snapshot, const QByteArray &path)
{
    m_calm = false;
    if (const QJsonObject no = open(); !no.isEmpty())
        return no;
    Engine::Answer answer;
    const QJsonArray nodes = tree(snapshot, path, &answer);
    QJsonObject out = from(answer);
    if (!answer.ok())
        return out;
    const Held::Fd folder(::open(path.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    QSet<QByteArray> names;
    QJsonArray entries;
    for (const QJsonValue &node : nodes) {
        const QByteArray name = Text::unquote(node["name"_L1].toString());
        names << name;
        const QString type = node["type"_L1].toString();
        const qint64 size = node["size"_L1].toInteger(), time = when(node["mtime"_L1]);
        QJsonObject one{{"name"_L1, Text::name(name)}, {"path"_L1, Text::pack(join(path, name))}, {"type"_L1, type}, {"size"_L1, size}, {"time"_L1, time}, {"now"_L1, now(folder, name, type, size, time)}};
        if (type == "symlink"_L1)
            one["to"_L1] = Text::name(node["linktarget"_L1].toString().toUtf8());
        entries << one;
    }
    QByteArrayList fresh;
    std::vector<std::string> there;
    if (folder >= 0 && Held::names(folder, there))
        for (const std::string &one : there)
            if (const QByteArray name = QByteArray::fromStdString(one); !names.contains(name))
                fresh << name;
    out["entries"_L1] = entries;
    out["fresh"_L1] = shown(fresh);
    out["freshCount"_L1] = fresh.size();
    return out;
}

QJsonObject Work::search(const QString &words)
{
    m_calm = false;
    if (const QJsonObject no = open(); !no.isEmpty())
        return no;
    const Engine::Answer answer = run({"find", "--json", "--no-lock", "--ignore-case", "--", '*' + Text::literal(words.trimmed().toUtf8()) + '*'});
    QJsonObject out = from(answer);
    if (!answer.ok())
        return out;
    struct Hit {
        QString type;
        QJsonArray versions; // in which backups
    };
    QHash<QString, Hit> hits;
    for (const QJsonValue &group : QJsonDocument::fromJson(answer.out).array())
        for (const QJsonValue &match : group["matches"_L1].toArray()) {
            Hit &hit = hits[match["path"_L1].toString()];
            hit.type = match["type"_L1].toString();
            hit.versions << QJsonObject{{"snapshot"_L1, group["snapshot"_L1]}, {"size"_L1, match["size"_L1].toInteger()}, {"time"_L1, when(match["mtime"_L1])}};
        }
    QStringList paths = hits.keys();
    std::sort(paths.begin(), paths.end(), [](const QString &a, const QString &b) { // the ones with short paths are likelier
        const qsizetype x = a.count(u'/'), y = b.count(u'/');
        return x != y ? x < y : a < b;
    });
    QJsonArray list;
    for (const QString &path : paths.first(qMin<qsizetype>(500, paths.size())))
        list << QJsonObject{{"path"_L1, Text::pack(path.toUtf8())}, {"name"_L1, Text::name(nameOf(path.toUtf8()))}, {"folder"_L1, Text::name(parentOf(path.toUtf8()))}, {"type"_L1, hits[path].type}, {"versions"_L1, hits[path].versions}};
    out["hits"_L1] = list;
    out["count"_L1] = paths.size();
    return out;
}

QJsonObject Work::compare(const QString &snapshot, const QByteArray &path)
{
    m_calm = false;
    if (const QJsonObject no = open(); !no.isEmpty())
        return no;
    if (!hex(snapshot) || !path.startsWith('/'))
        return failed(u"other"_s);
    struct Count {
        qint64 files = 0, bytes = 0;
        QByteArrayList names;
        void add(const QByteArray &path, qint64 size) { ++files; bytes += size; if (names.size() < Most) names << path; }
    } same, changed, gone, fresh;
    QSet<QByteArray> known;
    const auto add = [&](const QByteArray &full, const QString &type, qint64 size, qint64 time) {
        known << full;
        const Held::Fd folder(::open(parentOf(full).constData(), O_PATH | O_DIRECTORY | O_CLOEXEC));
        const QString state = now(folder, nameOf(full), type, size, time);
        if (type != "dir"_L1)
            (state == "same"_L1 ? same : state == "gone"_L1 ? gone : changed).add(full, size);
    };
    Engine::Answer answer;
    QJsonObject self;
    if (path != "/") {
        for (const QJsonValue &node : tree(snapshot, parentOf(path), &answer))
            if (const QByteArray name = Text::unquote(node["name"_L1].toString()); name == nameOf(path) || Text::lossy(name) == nameOf(path))
                self = node.toObject();
        if (self.isEmpty())
            return answer.ok() ? failed(u"missing"_s) : from(answer);
    }
    const QString type = path == "/" ? u"dir"_s : self["type"_L1].toString();
    if (type != "dir"_L1)
        add(path, type, self["size"_L1].toInteger(), when(self["mtime"_L1]));
    else {
        // names that aren't UTF-8 are printed with losses: they are looked up with the same losses
        QHash<QByteArray, QByteArray> odd;
        std::vector<QByteArray> open{path};
        QByteArrayList there;
        while (!open.empty()) {
            const QByteArray folder = open.back();
            open.pop_back();
            const Held::Fd fd(::open(folder.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
            std::vector<std::string> names;
            if (fd < 0 || !Held::names(fd, names))
                continue;
            for (const std::string &one : names) {
                const QByteArray full = join(folder, QByteArray::fromStdString(one)), printed = Text::lossy(full);
                Held::Entry entry;
                if (!Held::look(fd, one, entry))
                    continue;
                if (printed != full)
                    odd[printed] = full;
                if (entry.folder())
                    open.push_back(full);
                else
                    there << full;
            }
        }
        const QByteArray base = path == "/" ? QByteArray() : path;
        answer = run({"ls", "--json", "--no-lock", "--recursive", at(snapshot, path)}, nullptr);
        for (qsizetype from = 0; answer.ok() && from < answer.out.size();) {
            qsizetype to = answer.out.indexOf('\n', from);
            if (to < 0)
                to = answer.out.size();
            const QJsonObject node = QJsonDocument::fromJson(answer.out.sliced(from, to - from)).object();
            from = to + 1;
            if (node["struct_type"_L1].toString() != "node"_L1)
                continue;
            const QByteArray full = base + node["path"_L1].toString().toUtf8();
            add(odd.value(full, full), node["type"_L1].toString(), node["size"_L1].toInteger(), when(node["mtime"_L1]));
        }
        if (!answer.ok())
            return from(answer);
        for (const QByteArray &one : there)
            if (!known.contains(one))
                fresh.add(one, 0);
    }
    const auto json = [](const Count &count) { return QJsonObject{{"files"_L1, count.files}, {"bytes"_L1, count.bytes}, {"names"_L1, shown(count.names)}}; };
    Held::Entry entry;
    const Held::Fd parent(::open(parentOf(path).constData(), O_PATH | O_DIRECTORY | O_CLOEXEC));
    QJsonObject out{{"result"_L1, QString()}, {"type"_L1, type}, {"same"_L1, json(same)}, {"changed"_L1, json(changed)}, {"gone"_L1, json(gone)}, {"fresh"_L1, json(fresh)}, {"bytes"_L1, same.bytes + changed.bytes + gone.bytes}, {"files"_L1, same.files + changed.files + gone.files}, {"there"_L1, parent >= 0 && path != "/" && Held::look(parent, nameOf(path).toStdString(), entry)}};
    struct statvfs s;
    if (statvfs(m_around.home.constData(), &s) == 0)
        out["free"_L1] = double(s.f_bavail) * double(s.f_frsize);
    return out;
}

QByteArray Work::into(const QByteArray &path, const QString &way, const QByteArray &folder, const QByteArray &home)
{
    if (!folder.isEmpty())
        return folder;
    const QByteArray own = way == "fill"_L1 ? path : parentOf(path);
    return way != "fill"_L1 && way != "replace"_L1 && access(own.constData(), W_OK | X_OK) != 0 ? home : own;
}

QJsonObject Work::restore(const Wish &wish)
{
    m_calm = false;
    tell(u"restoring"_s, 0);
    if (const QJsonObject no = open(); !no.isEmpty())
        return no;
    if (!hex(wish.snapshot) || wish.paths.isEmpty())
        return failed(u"other"_s);
    const Placing::Way way = wish.way == "replace"_L1 ? Placing::Replace : wish.way == "fill"_L1 ? Placing::Fill : Placing::Beside;
    const QDateTime time = QDateTime::fromMSecsSinceEpoch(wish.time);
    QJsonArray places, keptOnes, damagedOnes, lost, errors; // lost: there was nothing of them to be read
    qint64 files = 0, bytes = 0, errorCount = 0, filled = 0;
    QByteArray rest;
    for (qsizetype i = 0; i < wish.paths.size(); ++i) {
        const QByteArray &path = wish.paths[i];
        if (!path.startsWith('/') || path == "/")
            return failed(u"other"_s);
        const QByteArray parent = into(path, wish.way, wish.folder, m_around.home);
        // the name as it really is: one that was found by searching can have lost some bytes
        Engine::Answer answer;
        QJsonObject self;
        QByteArray name;
        for (const QJsonValue &node : tree(wish.snapshot, parentOf(path), &answer))
            if (const QByteArray raw = Text::unquote(node["name"_L1].toString()); self.isEmpty() && (raw == nameOf(path) || Text::lossy(raw) == nameOf(path))) {
                self = node.toObject();
                name = raw;
            }
        if (!answer.ok())
            return from(answer);
        if (!Held::plain(name.toStdString()))
            return failed(u"missing"_s, Text::name(path));
        Placing placing(parent, way, time);
        if (!placing.ok())
            return failed(errno == ENOSPC ? u"full"_s : errno == EROFS ? u"readOnly"_s : u"denied"_s, Text::name(parent));
        const bool inner = way == Placing::Fill; // what is in the folder, not the folder
        QByteArrayList words{"restore", "--json", "--no-lock", "--sparse", "--verify", "--exclude-xattr", "security.*", "--exclude-xattr", "trusted.*", "--target", QByteArray(Engine::Only) + Placing::Inner};
        if (inner)
            words << at(wish.snapshot, path);
        else
            words << "--include" << '/' + Text::literal(name) << at(wish.snapshot, parentOf(path));
        QByteArrayList bad;
        answer = run(words, [&](const QJsonObject &line) {
            const QString type = line["message_type"_L1].toString();
            if (type == "status"_L1) {
                tell(u"restoring"_s, qBound(0.0, (double(i) + line["percent_done"_L1].toDouble()) * 100 / double(wish.paths.size()), 99.0), {{"files"_L1, line["files_restored"_L1]}, {"bytes"_L1, line["bytes_restored"_L1]}, {"total"_L1, line["total_bytes"_L1]}});
            } else if (type == "summary"_L1) {
                files += line["files_restored"_L1].toInteger();
                bytes += line["bytes_restored"_L1].toInteger();
            } else if (type == "error"_L1) {
                const QString said = line["error"_L1]["message"_L1].toString();
                if (said.startsWith("lchown "_L1))
                    return; // only root gives files to somebody else, see the README
                ++errorCount;
                const QByteArray item = line["item"_L1].toString().toUtf8();
                if (errors.size() < Most)
                    errors << QString(Text::name(item) + u": "_s + said);
                if (!item.isEmpty() && item != "/" && !bad.contains(item))
                    bad << item;
            }
        }, false, placing.outer());
        if (answer.kind == Engine::Stopped || answer.kind == Engine::Full || answer.kind == Engine::Gone || answer.kind == Engine::Network || answer.kind == Engine::WrongPassword || answer.kind == Engine::NoRepository || answer.kind == Engine::NotInstalled || answer.code < 0)
            return from(answer); // and the hidden folder goes away again
        if (answer.code != 0 && errorCount == 0 && !answer.problem.contains("There were"_L1))
            return from(answer);
        if (files == 0 && errorCount > 0) {
            std::vector<std::string> made;
            Held::names(placing.folder(), made);
            if (made.empty())
                return failed(u"damaged"_s, errors.first().toString());
        }
        QByteArray called = name;
        for (const QByteArray &item : bad)
            if (const QByteArray renamed = placing.damaged(item); !renamed.isEmpty()) {
                damagedOnes << Text::name(renamed);
                if (!renamed.contains('/'))
                    called = renamed;
            } else
                lost << Text::name(item);
        tell(u"placing"_s, 99);
        QString problem;
        if (inner) {
            QByteArray left;
            filled += placing.fill(QByteArray("Restored ") + QDateTime::currentDateTime().toString(u"yyyy-MM-dd HH.mm"_s).toLatin1(), &left, &problem);
            if (!left.isEmpty())
                rest = left;
            places << Text::pack(parent);
        } else {
            QByteArray kept;
            // what isn't whole never takes the place of the one that is there
            if (way == Placing::Replace && errorCount) {
                std::vector<std::string> made;
                Held::names(placing.folder(), made);
                if (made.empty())
                    return failed(u"damaged"_s, errors.first().toString());
                const QByteArray to = placing.place(called, Placing::beside(called, time, {}, 1), &kept, &problem);
                if (!to.isEmpty())
                    places << Text::pack(to);
            } else if (const QByteArray to = placing.place(called, {}, &kept, &problem); !to.isEmpty())
                places << Text::pack(to);
            if (!kept.isEmpty())
                keptOnes << Text::pack(kept);
        }
        if (!problem.isEmpty())
            return failed(u"denied"_s, problem);
    }
    return {{"result"_L1, errorCount ? u"partial"_s : QString()}, {"places"_L1, places}, {"kept"_L1, keptOnes}, {"rest"_L1, Text::pack(rest)}, {"filled"_L1, filled}, {"files"_L1, files}, {"bytes"_L1, bytes}, {"errors"_L1, errors}, {"errorCount"_L1, errorCount}, {"damaged"_L1, damagedOnes}, {"lost"_L1, lost}};
}
