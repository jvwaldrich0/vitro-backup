// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "plan.h"

// What can be done with a repository. Each of these takes its time and waits for restic, so the service runs them in
// threads of their own, one at a time but for the ones that only read. All answers have "result": "" is good, or the word
// of an Engine::Kind, or one of the reasons to wait ("disk", "folder"), and "detail" with the words of restic.
class Work
{
public:
    struct Around { // the tests have their own
        Mounts mounts;
        QByteArray home;
        QByteArray etc = "/etc";
        QByteArray proc = "/proc";
        QString lists; // the folder for the lists of what is installed
        qint64 check = 0; // which part of the data is read by the next check
    };
    using Progress = std::function<void(const QJsonObject &)>; // {phase, percent, bytes, files, total, item}
    Work(const Around &around, const Plan &plan, Password password, const std::atomic_bool *stop = nullptr, Progress progress = nullptr);

    // Is there a repository, and does the password open it? {result, where, free, same, inside, exists, empty}
    QJsonObject probe();
    QJsonObject create(); // a new repository. An empty folder, or one that isn't there yet inside of one that is
    QJsonObject survey();
    QJsonObject backup(qint64 oldFiles, qint64 oldBytes); // {snapshot, files, bytes, added, seconds, unreadable, changed, busy, healed, shrunk, …}
    QJsonObject mark(const QString &snapshot); // as complete. {snapshot}: its new id
    QJsonObject snapshots(bool all); // {snapshots: […]} all: of other computers too
    QJsonObject clean(const QString &lastGood, bool pretend, bool prune); // {leaving: […], removed, refused}
    QJsonObject check(int parts); // reads one part of the data
    QJsonObject repair(); // {lost}: whether something is gone for good. The backup in it is in "backup"
    QJsonObject unlock(); // takes away all locks. Only when the person said that nobody else is at work

    QJsonObject browse(const QString &snapshot, const QByteArray &path); // {entries: [{name, path, type, size, time, now}], fresh}
    QJsonObject search(const QString &words);
    QJsonObject compare(const QString &snapshot, const QByteArray &path); // the whole of it with what is there now
    struct Wish {
        QString snapshot;
        qint64 time = 0; // of the snapshot
        QByteArrayList paths;
        QString way; // "beside", "folder", "replace", "fill"
        QByteArray folder; // for "folder", and for "fill" the home folder
    };
    QJsonObject restore(const Wish &wish); // {places: […], kept: […], rest, files, bytes, errors, damaged}

    // the folder that this one of a restore goes into: its own, the chosen one, or the home folder when its own isn't there or belongs to somebody else
    static QByteArray into(const QByteArray &path, const QString &way, const QByteArray &folder, const QByteArray &home);
    static QJsonObject failed(const QString &result, const QString &detail = {});

private:
    Engine::Answer run(QByteArrayList words, const std::function<void(const QJsonObject &)> &line = nullptr, bool locks = false, int only = -1);
    QJsonObject from(const Engine::Answer &answer) const;
    QJsonObject open(); // reaches the target. Empty when that went well
    QJsonObject loosen(); // takes away the locks that a crash of this program left. Empty unless somebody else holds one
    Survey::Wanted wanted() const;
    void lists();
    QJsonArray tree(const QString &snapshot, const QByteArray &path, Engine::Answer *answer); // the nodes of a folder
    void tell(const QString &phase, double percent = -1, const QJsonObject &more = {});

    const Around m_around;
    Plan m_plan;
    const Password m_password;
    const std::atomic_bool *m_stop;
    const Progress m_progress;
    Targets::Reach m_reach;
    bool m_calm = true;
};
