// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "vault.h"
#include "work.h"

#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QPointer>
#include <QSocketNotifier>
#include <QThreadPool>
#include <QTimer>

// Makes the backups when it is time for them, also without the window, and does what the window asks for.
// Without a plan it does nothing, and ends when nobody needs it.
class Service : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroBackup")

public:
    struct Now {
        bool battery = false, metered = false;
    };
    struct Around { // the tests have their own
        Work::Around work;
        QString config, state; // folders
        std::shared_ptr<Vault> vault = std::make_shared<Vault>();
        std::function<Now()> now = [] { return measure(); };
        std::function<qint64()> clock = [] { return QDateTime::currentMSecsSinceEpoch(); };
        bool units = true; // turns the ones of systemd on and off
        static Around real();
    };
    explicit Service(Around around, QObject *parent = nullptr);
    ~Service() override;
    bool claim();
    void start();
    static Now measure(); // asks UPower and NetworkManager

public Q_SLOTS:
    // Everything here is JSON. State is asked for again after each Changed
    Q_SCRIPTABLE QString State() const;
    Q_SCRIPTABLE QString Plan() const; // the settings, or the usual ones when there is no plan yet
    Q_SCRIPTABLE void Tick(); // the timer of systemd says that an hour is over
    Q_SCRIPTABLE void Backup(); // now
    Q_SCRIPTABLE void Check(bool all);
    Q_SCRIPTABLE void Repair();
    Q_SCRIPTABLE void Clean(); // by the rules, now
    Q_SCRIPTABLE void Stop();
    Q_SCRIPTABLE void Accept(); // that the last backup is much smaller is as it should be
    Q_SCRIPTABLE void Unlock(); // nobody else is at work there: the person said so
    // These answer when they are done. The password comes through a pipe, so that nobody who listens to the bus sees it
    Q_SCRIPTABLE QString Survey(const QString &plan);
    Q_SCRIPTABLE QString Probe(const QString &plan, const QDBusUnixFileDescriptor &password);
    Q_SCRIPTABLE QString Scan(const QString &target); // the key of that computer
    Q_SCRIPTABLE bool Trust(const QString &fingerprint); // the one that Scan gave
    Q_SCRIPTABLE QString Setup(const QString &plan, const QDBusUnixFileDescriptor &password);
    Q_SCRIPTABLE QString Password(const QDBusUnixFileDescriptor &password); // for the plan, when the wallet lost it
    Q_SCRIPTABLE QString Save(const QString &plan); // not the target
    Q_SCRIPTABLE QString LeaveOut(const QString &path);
    Q_SCRIPTABLE void Leave(); // no more backups. The ones that are there stay
    Q_SCRIPTABLE QString Open(const QString &target, const QDBusUnixFileDescriptor &password); // another repository, only to restore from it
    Q_SCRIPTABLE void Close();
    Q_SCRIPTABLE QString Preview(const QString &plan); // which backups would go
    Q_SCRIPTABLE QString Snapshots(bool other); // other: of the one that was opened
    Q_SCRIPTABLE QString Browse(bool other, const QString &snapshot, const QString &path);
    Q_SCRIPTABLE QString Search(bool other, const QString &words);
    Q_SCRIPTABLE QString Compare(bool other, const QString &snapshot, const QString &path);
    Q_SCRIPTABLE QString Restore(bool other, const QString &wish); // {snapshot, time, paths, way, folder}. "" when it began
    Q_SCRIPTABLE void Seen(); // how the last restoring ended

Q_SIGNALS:
    Q_SCRIPTABLE void Changed();
    void idle(); // nobody needs it

private Q_SLOTS:
    void acted(uint number, const QString &action);
    void closed(uint number, uint reason);

private:
    using Do = std::function<QJsonObject(Work &)>;
    void job(const QString &kind, bool manual, const ::Plan &plan, const ::Password &given, bool ask, const Do &what, const std::function<void(const QJsonObject &)> &then);
    QString read(const ::Plan &plan, const ::Password &given, bool secret, const Do &what, const std::function<void(const QJsonObject &)> &then = nullptr);
    void begin(bool manual);
    void ended(const QJsonObject &news);
    void checked(const QJsonObject &check);
    void trouble(const QString &word, const QString &detail);
    void wait(const QString &reason);
    void adopt(const ::Plan &plan);
    void listen(bool on); // to disks that come
    void changed();
    void save();
    void tell(const QString &title, const QString &text, const QString &page, bool grave = false);
    void lateness();
    bool windowOpen() const;
    void units(bool on);
    void calm(); // looks whether it is still needed
    Policy::Past past() const;
    Vault::Answer password(const ::Plan &plan, const ::Password &given, bool ask) const;

    const Around m_around;
    ::Plan m_plan, m_other;
    ::Password m_kept, m_otherPassword; // m_kept: without a wallet, as long as this runs
    QJsonObject m_state; // on the disk
    QJsonObject m_job; // what is being done
    QString m_waits, m_scanned, m_prints;
    QThreadPool m_one, m_readers;
    std::atomic_bool m_stop = false, m_leave = false;
    QTimer m_soon, m_quiet, m_flush;
    std::unique_ptr<QSocketNotifier> m_mounts;
    Held::Fd m_table, m_lock;
    QHash<uint, QString> m_shown;
    int m_reading = 0;
};
