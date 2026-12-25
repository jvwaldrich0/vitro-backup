// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArrayList>
#include <QHash>
#include <QJsonObject>
#include <atomic>
#include <functional>

// Walks through what is to be kept, before restic does: what there is, what is left out and why, what can't be read.
struct Survey {
    struct Wanted {
        QByteArrayList sources; // whole paths
        QByteArrayList excluded; // chosen by the person
        QByteArray home;
        QByteArray repository; // the folder of the target, when it is on this computer
        bool caches = true, trash = true, flatpaks = true, machines = false; // left out
    };
    struct Top { // what is right below a source
        QByteArray path;
        qint64 bytes = 0, files = 0;
        bool folder = false, left = false;
    };
    struct Left {
        QByteArray path;
        QString why; // "cache", "trash", "flatpak", "machine", "backup", "mount", "chosen", "root", "link", "socket"
        qint64 bytes = -1, files = 0; // -1: nobody looked
    };
    QList<Top> tops;
    QList<Left> left;
    QByteArrayList unreadable; // it is wanted, but can't be read
    QByteArrayList changed; // written to since the time that was asked for
    qint64 bytes = 0, files = 0, folders = 0; // that are kept
    qint64 machines = 0; // images of virtual machines among them
    bool stopped = false;

    // since: nanoseconds; files with a later ctime are in changed
    static Survey look(const Wanted &wanted, const std::atomic_bool *stop = nullptr, const std::function<void(qint64 files, qint64 bytes)> &progress = nullptr, qint64 since = 0);
    QByteArrayList patterns() const; // for restic: exactly what is in left
    bool keeps(const QByteArray &path) const; // wanted, and not left out
    QByteArrayList sources; // the ones that are there
    QByteArrayList missing; // the ones that aren't
    QJsonObject json(qsizetype most = 500) const;
};

// Databases that running programs of this person have open: {path, program}
struct Busy {
    QByteArray path;
    QString program;
};
QList<Busy> databases(const Survey &survey, const QByteArray &proc = "/proc");
