// SPDX-License-Identifier: GPL-3.0-or-later
#include "service.h"
#include "placing.h"
#include "text.h"
#include "words.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDir>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
const QString Bell = u"org.freedesktop.Notifications"_s, BellPath = u"/org/freedesktop/Notifications"_s;
constexpr int LocalParts = 10, RemoteParts = 50; // a check reads one of so many parts of the data, and the next one the next part

QVariant ask(const QString &service, const QString &path, const QString &interface, const QString &name)
{
    const auto call = QDBusMessage::createMethodCall(service, path, u"org.freedesktop.DBus.Properties"_s, u"Get"_s) << interface << name;
    const QDBusMessage reply = QDBusConnection::systemBus().call(call, QDBus::Block, 2000);
    return reply.type() == QDBusMessage::ReplyMessage ? reply.arguments().value(0).value<QDBusVariant>().variant() : QVariant();
}
QString compact(const QJsonObject &o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
QJsonObject parsed(const QString &text) { return QJsonDocument::fromJson(text.toUtf8()).object(); }
QJsonObject load(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}
bool store(const QString &path, const QJsonObject &what)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) && file.write(QJsonDocument(what).toJson()) > 0 && file.commit();
}
Password taken(const QDBusUnixFileDescriptor &from) // the pipe has all of it already, or its writer is gone
{
    if (!from.isValid())
        return nullptr;
    const int fd = fcntl(from.fileDescriptor(), F_DUPFD_CLOEXEC, 0);
    fcntl(fd, F_SETFL, O_NONBLOCK); // somebody who keeps it open doesn't stop the service
    return Secret::read(fd);
}
bool waiting(const QString &word) { return word == "disk"_L1 || word == "folder"_L1; }
}

Service::Around Service::Around::real()
{
    Around out;
    const auto place = [](QStandardPaths::StandardLocation what) { return QStandardPaths::writableLocation(what) + u"/vitro-backup"_s; };
    out.config = place(QStandardPaths::GenericConfigLocation);
    out.state = Engine::notes().section(u'/', 0, -2);
    out.work.home = Mounts::real(QFile::encodeName(QDir::homePath()));
    out.work.lists = place(QStandardPaths::GenericDataLocation) + u"/system"_s;
    return out;
}

Service::Now Service::measure()
{
    Now out;
    out.battery = ask(u"org.freedesktop.UPower"_s, u"/org/freedesktop/UPower"_s, u"org.freedesktop.UPower"_s, u"OnBattery"_s).toBool();
    const uint metered = ask(u"org.freedesktop.NetworkManager"_s, u"/org/freedesktop/NetworkManager"_s, u"org.freedesktop.NetworkManager"_s, u"Metered"_s).toUInt();
    out.metered = metered == 1 || metered == 3; // yes, or it seems so
    return out;
}

Service::Service(Around around, QObject *parent)
    : QObject(parent)
    , m_around(std::move(around))
{
    QDir().mkpath(m_around.config);
    QDir().mkpath(m_around.state);
    m_plan = ::Plan::from(load(m_around.config + u"/plan.json"_s));
    m_state = load(m_around.state + u"/state.json"_s);
    m_one.setMaxThreadCount(1);
    m_readers.setMaxThreadCount(3);
    m_soon.setSingleShot(true);
    m_soon.setTimerType(Qt::VeryCoarseTimer);
    connect(&m_soon, &QTimer::timeout, this, &Service::Tick);
    m_quiet.setSingleShot(true);
    m_quiet.setTimerType(Qt::VeryCoarseTimer);
    m_quiet.setInterval(60'000);
    connect(&m_quiet, &QTimer::timeout, this, &Service::calm);
    m_flush.setSingleShot(true);
    m_flush.setInterval(300);
    connect(&m_flush, &QTimer::timeout, this, &Service::Changed);
}

Service::~Service()
{
    if (m_lock >= 0)
        QDBusConnection::sessionBus().unregisterService(QStringLiteral(APP_ID));
    m_stop = m_leave = true;
    m_one.waitForDone();
    m_readers.waitForDone();
}

bool Service::claim()
{
    // one for each home folder, also when somebody is logged in twice
    m_lock = Held::Fd(::open(QFile::encodeName(m_around.state + u"/lock"_s).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600));
    if (m_lock < 0 || flock(m_lock, LOCK_EX | LOCK_NB) != 0)
        return false;
    auto bus = QDBusConnection::sessionBus();
    return bus.isConnected() && bus.registerObject(u"/Backup"_s, this, QDBusConnection::ExportScriptableContents) && bus.registerService(QStringLiteral(APP_ID));
}

void Service::start()
{
    auto bus = QDBusConnection::sessionBus();
    bus.connect(Bell, BellPath, Bell, u"ActionInvoked"_s, this, SLOT(acted(uint, QString)));
    bus.connect(Bell, BellPath, Bell, u"NotificationClosed"_s, this, SLOT(closed(uint, uint)));
    for (const QString &path : Placing::tidy()) // a restoring that was cut off
        tell(tr("A restoring was cut off"), tr("What was there before is kept: %1").arg(path), u"overview"_s);
    if (m_state["running"_L1].toBool()) { // it ended without saying how: a crash, or the power went away
        m_state["running"_L1] = false;
        m_state["failures"_L1] = m_state["failures"_L1].toInt() + 1;
        save();
    }
    QDir temporary(Engine::cache() + u"/tmp"_s); // only of this program, and nothing of it runs now
    if (temporary.exists() && temporary.removeRecursively())
        temporary.mkpath(u"."_s);
    if (m_plan.made())
        m_soon.start(120'000); // not while the desktop is still starting
    m_quiet.start();
}

Policy::Past Service::past() const
{
    return {m_state["good"_L1].toInteger(), m_state["tried"_L1].toInteger(), m_state["failures"_L1].toInt(), m_state["since"_L1].toInteger()};
}

void Service::save() { store(m_around.state + u"/state.json"_s, m_state); }

void Service::changed()
{
    if (!m_flush.isActive())
        m_flush.start();
}

Vault::Answer Service::password(const ::Plan &plan, const ::Password &given, bool ask) const
{
    return given ? Vault::Answer{given, {}, {}} : m_around.vault->read(plan.id, ask);
}

// ---- What is done one after the other

void Service::job(const QString &kind, bool manual, const ::Plan &plan, const ::Password &given, bool ask, const Do &what, const std::function<void(const QJsonObject &)> &then)
{
    m_stop = false;
    m_job = {{"kind"_L1, kind}, {"manual"_L1, manual}, {"phase"_L1, QString()}, {"percent"_L1, -1}};
    Q_EMIT Changed();
    Work::Around around = m_around.work;
    around.check = m_state["checkPart"_L1].toInteger();
    const ::Password usual = given ? given : plan.id == m_plan.id ? m_kept : nullptr;
    m_one.start([=, this] {
        const Vault::Answer found = password(plan, usual, ask);
        QJsonObject out;
        if (!found.password)
            out = Work::failed(found.problem, found.detail);
        else {
            Work work(around, plan, found.password, &m_stop, [this](const QJsonObject &how) {
                QMetaObject::invokeMethod(this, [this, how] {
                    for (auto it = how.begin(); !m_job.isEmpty() && it != how.end(); ++it)
                        m_job[it.key()] = it.value();
                    changed();
                }, Qt::QueuedConnection);
            });
            out = what(work);
        }
        QMetaObject::invokeMethod(this, [=, this] {
            m_job = {};
            then(out);
            Q_EMIT Changed();
            m_quiet.start();
        }, Qt::QueuedConnection);
    });
}

void Service::Tick()
{
    if (!m_plan.made())
        return calm();
    lateness();
    if (!m_job.isEmpty())
        return;
    const qint64 now = m_around.clock(), next = Policy::next(m_plan.hours, past(), now);
    if (next == 0 || now < next)
        return wait({});
    const Targets::Reach reach = Targets::reach(m_plan.target, m_around.work.mounts);
    if (!reach.waits.isEmpty())
        return wait(reach.waits);
    const Now around = m_around.now();
    if (around.battery)
        return wait(u"battery"_s);
    if (around.metered && reach.remote)
        return wait(u"metered"_s);
    begin(false);
}

void Service::wait(const QString &reason)
{
    listen(waiting(reason));
    if (m_waits == reason)
        return;
    m_waits = reason;
    changed();
}

void Service::listen(bool on)
{
    if (on == bool(m_mounts))
        return;
    m_mounts.reset();
    m_table = Held::Fd(on ? ::open(m_around.work.mounts.table.constData(), O_RDONLY | O_CLOEXEC) : -1);
    if (m_table < 0)
        return;
    m_mounts = std::make_unique<QSocketNotifier>(m_table, QSocketNotifier::Exception); // the kernel says when something is mounted
    connect(m_mounts.get(), &QSocketNotifier::activated, this, [this] {
        char all[4096];
        lseek(m_table, 0, SEEK_SET);
        while (::read(m_table, all, sizeof all) > 0) { }
        m_soon.start(3000);
    });
}

void Service::Backup()
{
    if (m_plan.made() && m_job.isEmpty())
        begin(true);
}

void Service::begin(bool manual)
{
    wait({});
    m_state["running"_L1] = true;
    m_state["tried"_L1] = m_around.clock();
    save();
    const qint64 oldFiles = m_state["goodFiles"_L1].toInteger(), oldBytes = m_state["goodBytes"_L1].toInteger(), now = m_around.clock();
    const auto old = [&](const char *key, qint64 days) { const qint64 at = m_state[QLatin1StringView(key)].toInteger(); return at > now || now - at > days * Policy::Day - Policy::Hour; };
    const bool damaged = m_state["damaged"_L1].toBool(), held = m_state["shrunk"_L1].toBool();
    const bool clean = m_plan.clean && !damaged && !held, prune = old("prunedAt", 6), check = old("checkedAt", 7) && !damaged;
    const int parts = m_plan.target.kind == Target::Sftp ? RemoteParts : LocalParts;
    job(u"backup"_s, manual, m_plan, nullptr, manual, [=, this](Work &work) {
        const QJsonObject backup = work.backup(oldFiles, oldBytes);
        QJsonObject out{{"backup"_L1, backup}};
        const QString result = backup["result"_L1].toString();
        if (result.isEmpty() && !backup["shrunk"_L1].toBool() && backup["marked"_L1].toBool()) { // never after one that isn't good
            if (clean && !m_stop)
                out["clean"_L1] = work.clean(backup["snapshot"_L1].toString(), false, prune);
            if (check && !m_stop)
                out["check"_L1] = work.check(parts);
        }
        if (result.isEmpty() || result == "partial"_L1)
            out["list"_L1] = work.snapshots(false);
        return out;
    }, [this](const QJsonObject &news) { ended(news); });
}

void Service::ended(const QJsonObject &news)
{
    const QJsonObject backup = news.contains("backup"_L1) ? news["backup"_L1].toObject() : news; // the password wasn't there
    const QString result = backup["result"_L1].toString();
    const qint64 now = m_around.clock();
    m_state["running"_L1] = false;
    const bool good = result.isEmpty();
    if (good || result == "partial"_L1) {
        QJsonObject last = backup;
        last["at"_L1] = now;
        m_state["last"_L1] = last;
    }
    if (news["list"_L1]["result"_L1].toString().isEmpty() && news["list"_L1].isObject())
        m_state["snapshots"_L1] = news["list"_L1]["snapshots"_L1];
    if (good) {
        m_state["good"_L1] = m_state["tried"_L1].toInteger(); // a reference would be to something else after the insertion
        m_state["failures"_L1] = 0;
        m_state["goodId"_L1] = backup["snapshot"_L1];
        m_state["lateAt"_L1] = 0;
        if (!m_state["damaged"_L1].toBool()) {
            m_state.remove("problem"_L1);
            m_state["told"_L1] = QString();
        }
        if (backup["shrunk"_L1].toBool()) {
            if (!m_state["shrunk"_L1].toBool())
                tell(tr("The last backup is much smaller"), tr("Before: %1. Now: %2. Until you say that this is right, no old backup is deleted.").arg(Text::size(m_state["goodBytes"_L1].toInteger()), Text::size(backup["bytes"_L1].toInteger())), u"overview"_s, true);
            m_state["shrunk"_L1] = true;
        } else if (!m_state["shrunk"_L1].toBool()) {
            m_state["goodFiles"_L1] = backup["files"_L1];
            m_state["goodBytes"_L1] = backup["bytes"_L1];
        }
        const QJsonObject clean = news["clean"_L1].toObject();
        if (clean["pruned"_L1].toBool())
            m_state["prunedAt"_L1] = now;
        if (!clean.isEmpty())
            m_state["clean"_L1] = clean;
        if (news.contains("check"_L1))
            checked(news["check"_L1].toObject());
        else if (const QString why = clean["result"_L1].toString(); !why.isEmpty() && why != "stopped"_L1)
            trouble(why, clean["detail"_L1].toString());
    } else if (waiting(result)) {
        wait(result);
    } else if (result == "stopped"_L1) {
        m_state["failures"_L1] = 1; // in an hour, if it is due then
    } else {
        // one that is incomplete, or where a person has to do something, isn't better after an hour
        const bool person = result == "partial"_L1 || result == "password"_L1 || result == "noPassword"_L1 || result == "damaged"_L1 || result == "noRepository"_L1 || result == "inside"_L1 || result == "engine"_L1;
        m_state["failures"_L1] = person ? 10 : m_state["failures"_L1].toInt() + 1;
        if (result == "damaged"_L1)
            m_state["damaged"_L1] = true;
        trouble(result, result == "partial"_L1 ? QString() : backup["detail"_L1].toString());
    }
    save();
}

void Service::checked(const QJsonObject &check)
{
    const QString result = check["result"_L1].toString();
    if (result == "stopped"_L1 || waiting(result))
        return;
    if (result.isEmpty() || result == "damaged"_L1) {
        m_state["checkedAt"_L1] = m_around.clock();
        m_state["checkPart"_L1] = m_state["checkPart"_L1].toInteger() + 1;
    }
    if (result.isEmpty())
        return;
    if (result == "damaged"_L1)
        m_state["damaged"_L1] = true;
    trouble(result, check["detail"_L1].toString());
}

void Service::Check(bool all)
{
    if (!m_plan.made() || !m_job.isEmpty())
        return;
    const int parts = all ? 1 : m_plan.target.kind == Target::Sftp ? RemoteParts : LocalParts;
    job(u"check"_s, true, m_plan, nullptr, true, [parts](Work &work) { return work.check(parts); }, [this, all](const QJsonObject &news) {
        if (all && news["result"_L1].toString().isEmpty()) { // every byte was read
            m_state["damaged"_L1] = false;
            m_state.remove("problem"_L1);
            m_state["told"_L1] = QString();
        }
        checked(news);
        save();
        if (news["result"_L1].toString().isEmpty() && !windowOpen())
            tell(tr("The backups are in order"), QString(), u"overview"_s);
    });
}

void Service::Repair()
{
    if (!m_plan.made() || !m_job.isEmpty())
        return;
    job(u"repair"_s, true, m_plan, nullptr, true, [](Work &work) {
        QJsonObject out = work.repair();
        out["list"_L1] = work.snapshots(false);
        return out;
    }, [this](const QJsonObject &news) {
        const QString result = news["result"_L1].toString();
        if (result.isEmpty()) {
            const QJsonObject backup = news["backup"_L1].toObject();
            m_state["damaged"_L1] = false;
            m_state.remove("problem"_L1);
            m_state["told"_L1] = QString();
            m_state["checkedAt"_L1] = m_around.clock();
            m_state["lost"_L1] = news["lost"_L1];
            m_state["snapshots"_L1] = news["list"_L1]["snapshots"_L1];
            QJsonObject last = backup;
            last["at"_L1] = m_around.clock();
            m_state["last"_L1] = last;
            if (backup["result"_L1].toString().isEmpty()) {
                m_state["goodId"_L1] = backup["snapshot"_L1];
                m_state["good"_L1] = m_around.clock();
                m_state["failures"_L1] = 0;
            }
        } else if (result != "stopped"_L1)
            trouble(result, news["detail"_L1].toString());
        save();
    });
}

void Service::Clean()
{
    if (!m_plan.made() || !m_job.isEmpty() || m_state["damaged"_L1].toBool() || m_state["shrunk"_L1].toBool())
        return;
    const QString good = m_state["goodId"_L1].toString();
    job(u"clean"_s, true, m_plan, nullptr, true, [good](Work &work) {
        QJsonObject out = work.clean(good, false, true);
        out["list"_L1] = work.snapshots(false);
        return out;
    }, [this](const QJsonObject &news) {
        if (const QString result = news["result"_L1].toString(); result.isEmpty()) {
            if (news["pruned"_L1].toBool())
                m_state["prunedAt"_L1] = m_around.clock();
            m_state["snapshots"_L1] = news["list"_L1]["snapshots"_L1];
            QJsonObject clean = news;
            clean.remove("list"_L1);
            m_state["clean"_L1] = clean;
        } else if (result != "stopped"_L1)
            trouble(result, news["detail"_L1].toString());
        save();
    });
}

void Service::Stop() { m_stop = true; }

void Service::Accept()
{
    const QJsonObject last = m_state["last"_L1].toObject();
    m_state["shrunk"_L1] = false;
    m_state["goodFiles"_L1] = last["files"_L1];
    m_state["goodBytes"_L1] = last["bytes"_L1];
    save();
    Q_EMIT Changed();
}

void Service::Unlock()
{
    if (!m_plan.made() || !m_job.isEmpty())
        return;
    job(u"unlock"_s, true, m_plan, nullptr, true, [](Work &work) { return work.unlock(); }, [this](const QJsonObject &news) {
        if (news["result"_L1].toString().isEmpty() && m_state["problem"_L1]["word"_L1].toString() == "locked"_L1) {
            m_state.remove("problem"_L1);
            m_state["told"_L1] = QString();
            m_state["failures"_L1] = 0;
            save();
        }
    });
}

// ---- What only reads, and answers later

QString Service::read(const ::Plan &plan, const ::Password &given, bool secret, const Do &what, const std::function<void(const QJsonObject &)> &then)
{
    setDelayedReply(true);
    const QDBusMessage call = message();
    const ::Password usual = given ? given : !m_plan.id.isEmpty() && plan.id == m_plan.id ? m_kept : nullptr;
    ++m_reading;
    m_readers.start([=, this] {
        QJsonObject out;
        const Vault::Answer found = secret ? password(plan, usual, true) : Vault::Answer{given, {}, {}};
        if (secret && !found.password)
            out = Work::failed(found.problem, found.detail);
        else {
            Work work(m_around.work, plan, found.password, &m_leave);
            out = what(work);
        }
        QMetaObject::invokeMethod(this, [=, this] {
            --m_reading;
            if (then)
                then(out);
            QDBusConnection::sessionBus().send(call.createReply(compact(out)));
        }, Qt::QueuedConnection);
    });
    return {};
}

QString Service::Survey(const QString &plan)
{
    ::Plan wanted = ::Plan::from(parsed(plan));
    return read(wanted, nullptr, false, [](Work &work) { return work.survey(); });
}

QString Service::Probe(const QString &plan, const QDBusUnixFileDescriptor &password)
{
    return read(::Plan::from(parsed(plan)), taken(password), false, [](Work &work) { return work.probe(); });
}

QString Service::Scan(const QString &target)
{
    const Target wanted = Target::from(parsed(target));
    return read({}, nullptr, false, [wanted](Work &) { return Targets::scan(wanted); }, [this](const QJsonObject &out) {
        m_scanned = out["lines"_L1].toString();
        m_prints = out["fingerprint"_L1].toString();
    });
}

bool Service::Trust(const QString &fingerprint)
{
    const bool same = !m_scanned.isEmpty() && fingerprint == m_prints;
    const bool done = same && Targets::trust(m_scanned);
    m_scanned.clear();
    return done;
}

QString Service::Setup(const QString &plan, const QDBusUnixFileDescriptor &password)
{
    ::Plan wanted = ::Plan::from(parsed(plan));
    wanted.id = ::Plan::fresh();
    const ::Password given = taken(password);
    if (!given || !m_job.isEmpty() || wanted.target.kind == Target::None || wanted.sources.isEmpty())
        return compact(Work::failed(given ? u"other"_s : u"password"_s));
    const std::shared_ptr<Vault> vault = m_around.vault;
    return read(wanted, given, true, [=](Work &work) {
        QJsonObject out = work.probe();
        if (!out["result"_L1].toString().isEmpty())
            return out;
        // the wallet first: a repository whose password nobody keeps would be of no use
        const Vault::Answer kept = vault->write(wanted.id, tr("Vitro Backup: password of %1").arg(wanted.target.name()), given);
        if (!kept.password)
            return Work::failed(kept.problem.isEmpty() ? u"walletMissing"_s : kept.problem, kept.detail);
        if (!out["exists"_L1].toBool())
            if (const QJsonObject made = work.create(); !made["result"_L1].toString().isEmpty()) {
                vault->remove(wanted.id);
                return made;
            }
        return out;
    }, [this, wanted](const QJsonObject &out) mutable {
        if (!out["result"_L1].toString().isEmpty())
            return;
        wanted.target = Target::from(out["target"_L1].toObject()); // as it was found
        adopt(wanted);
    });
}

void Service::adopt(const ::Plan &plan)
{
    m_plan = plan;
    m_kept = nullptr;
    m_state = {{"since"_L1, m_around.clock()}};
    store(m_around.config + u"/plan.json"_s, m_plan.json());
    save();
    units(true);
    wait({});
    Q_EMIT Changed();
}

void Service::units(bool on)
{
    if (!m_around.units)
        return;
    QProcess::startDetached(u"systemctl"_s, on ? QStringList{u"--user"_s, u"enable"_s, u"--now"_s, u"vitro-backup.timer"_s} : QStringList{u"--user"_s, u"disable"_s, u"--now"_s, u"vitro-backup.timer"_s});
    QProcess::startDetached(u"systemctl"_s, {u"--user"_s, on ? u"enable"_s : u"disable"_s, u"vitro-backup.service"_s});
}

QString Service::Password(const QDBusUnixFileDescriptor &password)
{
    const ::Password given = taken(password);
    if (!given || !m_plan.made())
        return compact(Work::failed(u"password"_s));
    const std::shared_ptr<Vault> vault = m_around.vault;
    const QString id = m_plan.id, name = m_plan.target.name();
    return read(m_plan, given, true, [=](Work &work) {
        QJsonObject out = work.snapshots(false); // does it open?
        if (out["result"_L1].toString().isEmpty())
            out["wallet"_L1] = vault->write(id, tr("Vitro Backup: password of %1").arg(name), given).problem;
        return out;
    }, [this, given](const QJsonObject &out) {
        if (!out["result"_L1].toString().isEmpty())
            return;
        m_kept = out["wallet"_L1].toString().isEmpty() ? nullptr : given; // without a wallet, until this ends
        m_state.remove("problem"_L1);
        m_state["failures"_L1] = 0;
        m_state["told"_L1] = QString();
        save();
        changed();
    });
}

QString Service::Save(const QString &plan)
{
    if (!m_plan.made())
        return compact(Work::failed(u"other"_s));
    ::Plan wanted = ::Plan::from(parsed(plan));
    wanted.id = m_plan.id;
    wanted.target = m_plan.target;
    if (wanted.sources.isEmpty())
        return compact(Work::failed(u"nothing"_s));
    const Targets::Reach reach = Targets::reach(m_plan.target, m_around.work.mounts);
    if (reach.waits.isEmpty() && !reach.remote)
        for (const QByteArray &source : wanted.sources)
            if (Targets::inside(reach.place.folder, source))
                return compact(Work::failed(u"inside"_s, Text::name(source)));
    if (!store(m_around.config + u"/plan.json"_s, wanted.json()))
        return compact(Work::failed(u"denied"_s));
    m_plan = wanted;
    Q_EMIT Changed();
    return compact({{"result"_L1, QString()}});
}

QString Service::LeaveOut(const QString &path)
{
    ::Plan plan = m_plan;
    plan.excluded << Text::unpack(path);
    return Save(compact(plan.json()));
}

void Service::Leave()
{
    if (!m_job.isEmpty())
        return;
    if (m_plan.made()) {
        m_readers.start([vault = m_around.vault, id = m_plan.id] { vault->remove(id); });
        units(false);
    }
    m_plan = {};
    m_state = {};
    m_kept = nullptr;
    QFile::remove(m_around.config + u"/plan.json"_s);
    save();
    wait({});
    Q_EMIT Changed();
}

QString Service::Open(const QString &target, const QDBusUnixFileDescriptor &password)
{
    ::Plan plan;
    plan.target = Target::from(parsed(target));
    const ::Password given = taken(password);
    if (!given)
        return compact(Work::failed(u"password"_s));
    return read(plan, given, true, [plan](Work &work) {
        QJsonObject out = work.probe();
        if (out["result"_L1].toString().isEmpty() && !out["exists"_L1].toBool())
            return Work::failed(u"noRepository"_s);
        return out;
    }, [this, plan, given](const QJsonObject &out) {
        if (!out["result"_L1].toString().isEmpty())
            return;
        m_other = plan;
        m_other.target = Target::from(out["target"_L1].toObject());
        m_otherPassword = given;
        Q_EMIT Changed();
    });
}

void Service::Close()
{
    m_other = {};
    m_otherPassword = nullptr;
    Q_EMIT Changed();
}

QString Service::Preview(const QString &plan)
{
    ::Plan wanted = m_plan;
    wanted.keep = ::Plan::from(parsed(plan)).keep;
    const QString good = m_state["goodId"_L1].toString();
    return read(wanted, nullptr, true, [good](Work &work) { return work.clean(good, true, false); });
}

QString Service::Snapshots(bool other)
{
    return read(other ? m_other : m_plan, other ? m_otherPassword : nullptr, true, [other](Work &work) { return work.snapshots(other); }, [this, other](const QJsonObject &out) {
        if (!other && out["result"_L1].toString().isEmpty() && out["snapshots"_L1] != m_state["snapshots"_L1]) {
            m_state["snapshots"_L1] = out["snapshots"_L1];
            save();
        }
    });
}

QString Service::Browse(bool other, const QString &snapshot, const QString &path)
{
    return read(other ? m_other : m_plan, other ? m_otherPassword : nullptr, true, [=](Work &work) { return work.browse(snapshot, Text::unpack(path)); });
}

QString Service::Search(bool other, const QString &words)
{
    return read(other ? m_other : m_plan, other ? m_otherPassword : nullptr, true, [=](Work &work) { return work.search(words); });
}

QString Service::Compare(bool other, const QString &snapshot, const QString &path)
{
    return read(other ? m_other : m_plan, other ? m_otherPassword : nullptr, true, [=](Work &work) { return work.compare(snapshot, Text::unpack(path)); });
}

QString Service::Restore(bool other, const QString &text)
{
    if (!m_job.isEmpty())
        return u"busy"_s;
    const QJsonObject json = parsed(text);
    Work::Wish wish;
    wish.snapshot = json["snapshot"_L1].toString();
    wish.time = json["time"_L1].toInteger();
    wish.way = json["way"_L1].toString();
    wish.folder = Text::unpack(json["folder"_L1].toString());
    for (const QJsonValue &one : json["paths"_L1].toArray())
        wish.paths << Text::unpack(one.toString());
    if (wish.paths.isEmpty() || (!wish.folder.isEmpty() && !wish.folder.startsWith('/')))
        return u"other"_s;
    job(u"restore"_s, true, other ? m_other : m_plan, other ? m_otherPassword : nullptr, true, [wish](Work &work) { return work.restore(wish); }, [this, other](const QJsonObject &news) {
        const QString result = news["result"_L1].toString();
        QJsonObject done = news;
        done["at"_L1] = m_around.clock();
        m_state["restored"_L1] = done;
        if (result.isEmpty() && !other)
            m_state["triedAt"_L1] = m_around.clock(); // these backups can be restored: it was seen
        if (result == "damaged"_L1 && !other)
            m_state["damaged"_L1] = true;
        save();
        if (!windowOpen() && result != "stopped"_L1)
            tell(result.isEmpty() ? tr("It is restored") : result == "partial"_L1 ? tr("Restored, but not everything") : tr("It couldn't be restored"), result.isEmpty() || result == "partial"_L1 ? Text::name(Text::unpack(news["places"_L1][0].toString())) : Words::problem(result), u"restored"_s);
    });
    return {};
}

void Service::Seen()
{
    m_state.remove("restored"_L1);
    save();
    Q_EMIT Changed();
}

// ---- What it says

QString Service::State() const
{
    const qint64 now = m_around.clock();
    QJsonObject out = m_state;
    out.remove("snapshots"_L1);
    out["made"_L1] = m_plan.made();
    out["other"_L1] = m_other.target.kind != Target::None;
    out["otherName"_L1] = m_other.target.name();
    out["engine"_L1] = !Engine::program().isEmpty();
    out["target"_L1] = m_plan.target.name();
    out["targetKind"_L1] = m_plan.target.json()["kind"_L1];
    out["job"_L1] = m_job;
    out["waits"_L1] = m_waits;
    out["next"_L1] = m_plan.made() ? Policy::next(m_plan.hours, past(), now) : 0;
    out["late"_L1] = m_plan.made() && Policy::late(m_plan.hours, past(), now);
    out["count"_L1] = m_state["snapshots"_L1].toArray().size();
    // the two that people and the island look at first
    out["percent"_L1] = m_job.isEmpty() ? -1 : m_job["percent"_L1].toInt(-1);
    out["waitsSay"_L1] = Words::problem(m_waits);
    out["say"_L1] = !m_state["problem"_L1].toObject().isEmpty() ? Words::problem(m_state["problem"_L1]["word"_L1].toString()) : out["late"_L1].toBool() ? tr("There is no recent backup") : QString();
    return compact(out);
}

QString Service::Plan() const
{
    QJsonObject out = (m_plan.made() ? m_plan : ::Plan::usual(m_around.work.home)).json();
    out["disks"_L1] = Targets::disks(m_around.work.mounts, m_around.work.home);
    out["home"_L1] = Text::pack(m_around.work.home);
    out["snapshots"_L1] = m_state["snapshots"_L1];
    return compact(out);
}

void Service::trouble(const QString &word, const QString &detail)
{
    m_state["problem"_L1] = QJsonObject{{"word"_L1, word}, {"detail"_L1, detail}, {"at"_L1, m_around.clock()}};
    if (m_state["told"_L1].toString() == word || windowOpen())
        return; // once, and not each hour
    m_state["told"_L1] = word;
    tell(word == "partial"_L1 ? tr("The backup is incomplete") : word == "damaged"_L1 ? tr("The backups are damaged") : tr("The backup failed"), Words::problem(word), u"overview"_s, true);
}

void Service::lateness()
{
    const qint64 now = m_around.clock(), told = m_state["lateAt"_L1].toInteger();
    if (!Policy::late(m_plan.hours, past(), now) || (told > 0 && told <= now && now - told < 7 * Policy::Day))
        return;
    m_state["lateAt"_L1] = now;
    save();
    const qint64 good = m_state["good"_L1].toInteger();
    const QString why = m_waits.isEmpty() ? Words::problem(m_state["problem"_L1]["word"_L1].toString()) : Words::problem(m_waits);
    tell(good ? tr("The last complete backup is %n day(s) old", "", int((now - good) / Policy::Day)) : tr("There is no complete backup yet"), why, u"overview"_s, true);
}

bool Service::windowOpen() const
{
    auto *bus = QDBusConnection::sessionBus().interface();
    return bus && bus->isServiceRegistered(QStringLiteral(APP_ID) + u".Window"_s);
}

void Service::calm()
{
    if (m_plan.made())
        return;
    if (m_job.isEmpty() && !m_reading && !windowOpen())
        Q_EMIT idle();
    else
        m_quiet.start();
}

void Service::tell(const QString &title, const QString &text, const QString &page, bool grave)
{
    auto call = QDBusMessage::createMethodCall(Bell, BellPath, Bell, u"Notify"_s);
    const QString open = tr("Open");
    const QVariantMap hints{{u"desktop-entry"_s, QStringLiteral(APP_ID)}, {u"urgency"_s, QVariant::fromValue(uchar(1))}, {u"category"_s, u"x-vitro.backup"_s}, {u"resident"_s, grave}};
    call << u"Vitro Backup"_s << 0u << QStringLiteral(APP_ID) << title << text.toHtmlEscaped() << QStringList{u"default"_s, open, u"open"_s, open} << hints << (grave ? 0 : -1);
    auto *watch = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 10000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, page] {
        const QDBusPendingReply<uint> reply = *watch;
        watch->deleteLater();
        if (!reply.isError())
            m_shown.insert(reply.value(), page);
    });
}

void Service::acted(uint number, const QString &)
{
    if (const auto it = m_shown.constFind(number); it != m_shown.cend()) {
        const QString window = QStringLiteral(APP_ID) + u".Window"_s;
        QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(window, u"/Window"_s, window, u"Show"_s) << *it);
    }
}

void Service::closed(uint number, uint) { m_shown.remove(number); }
