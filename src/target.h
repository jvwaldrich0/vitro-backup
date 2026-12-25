// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine.h"

#include <QJsonArray>

// Where backups are kept: a folder of this computer, a disk that comes and goes, or a computer reached by SFTP.
struct Target {
    enum Kind { None, Folder, Disk, Sftp };
    Kind kind = None;
    QByteArray path; // Folder and Sftp: the whole path. Disk: the path on the disk
    QString source; // Folder: what is mounted there, so that an empty mount folder isn't taken for it. Disk: its UUID
    QString label; // Disk: how people call it
    QString user, host;
    int port = 0;
    QJsonObject json() const;
    static Target from(const QJsonObject &json);
    bool operator==(const Target &other) const { return json() == other.json(); }
    QString name() const; // for the eyes
};

// What is mounted. The tests have a world of their own
struct Mounts {
    struct One {
        quint64 id = 0;
        QByteArray device, root, path, type, source;
    };
    QByteArray table = "/proc/self/mountinfo", uuids = "/dev/disk/by-uuid", labels = "/dev/disk/by-label", blocks = "/sys/dev/block";
    QList<One> all() const;
    One at(const QByteArray &path) const; // the one that has this path
    QString uuid(const QByteArray &source) const; // of the file system on this device, or empty
    QString label(const QByteArray &source) const;
    QStringList drives(const QByteArray &path) const; // the physical disks below it
    static QByteArray real(const QByteArray &path); // without links, or as it is
};

namespace Targets
{
struct Reach {
    Engine::Place place;
    QByteArray path; // where it is right now
    QString waits; // "disk", "folder" when it isn't there, "engine"
    bool remote = false;
};
Reach reach(const Target &target, const Mounts &mounts);
Target describe(const QByteArray &folder, const Mounts &mounts); // of a folder that somebody chose
bool holds(int folder); // a repository of restic is in it
bool empty(int folder);
bool inside(int folder, const QByteArray &source); // the folder is the source, or somewhere in it
bool same(const QByteArray &target, const QByteArray &source, const Mounts &mounts); // on the same physical disk
QJsonArray disks(const Mounts &mounts, const QByteArray &home); // that could be chosen, the ones that come and go first
bool plausible(const Target &target); // names of hosts and users that ssh can't take for an option
QByteArrayList ssh(const Target &target); // the command line, one word each
// Asks the computer for its key. {host, fingerprint, lines} or {problem}
QJsonObject scan(const Target &target);
QString known(); // the file with the keys of hosts that were agreed to
bool trust(const QString &lines);
}
