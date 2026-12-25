// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "survey.h"
#include "target.h"

#include <QDateTime>

// What is kept, where, when and for how long. There is one plan, and none until somebody made it.
struct Plan {
    struct Keep { // how many of each stay
        int daily = 7, weekly = 5, monthly = 12, yearly = 3;
    };
    QString id; // a tag of its backups, and the name of its password in the wallet
    Target target;
    QByteArrayList sources, excluded;
    bool system = true; // /etc and the lists of what is installed
    bool caches = true, trash = true, flatpaks = true, machines = false; // left out
    int hours = 24; // between two backups, 0: only when asked
    bool clean = true; // old backups go by themselves
    Keep keep;

    bool made() const { return target.kind != Target::None && !id.isEmpty(); }
    QJsonObject json() const;
    static Plan from(const QJsonObject &json); // values that make no sense become ones that do
    static Plan usual(const QByteArray &home);
    static QString fresh(); // an id
};

// One backup in the repository
struct Snapshot {
    QString id, host;
    QByteArrayList paths;
    QStringList tags;
    qint64 time = 0; // ms
    qint64 files = -1, bytes = -1, added = -1;
    bool complete() const { return tags.contains(QStringLiteral("complete")); }
    static QList<Snapshot> read(const QByteArray &json); // of restic, the newest first
    QJsonObject json() const;
};

// Decisions, without doing anything. Times are ms
namespace Policy
{
struct Past {
    qint64 good = 0; // the start of the last complete one
    qint64 tried = 0; // the last attempt, whatever came of it
    int failures = 0; // since then, one after the other
    qint64 since = 0; // when the plan was made
};
const qint64 Hour = 3600'000, Day = 24 * Hour;
qint64 next(int hours, const Past &past, qint64 now); // when the next one is wanted, 0: never by itself
bool late(int hours, const Past &past, qint64 now);
bool shrunk(qint64 files, qint64 bytes, qint64 oldFiles, qint64 oldBytes); // suspiciously small beside the one before
// Which go, from what restic would forget by the rules among the complete ones. Never the last good one, nor one that is newer.
// refused: "clock" when the times make no sense
QStringList leaving(const QList<Snapshot> &mine, const QStringList &byRules, const QString &lastGood, qint64 now, QString *refused);
QByteArrayList words(const Plan::Keep &keep); // for restic
}
