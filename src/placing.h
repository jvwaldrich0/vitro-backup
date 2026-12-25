// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "held.h"

#include <QByteArrayList>
#include <QDateTime>
#include <QString>

// What was restored is first written into a hidden folder beside its place, and only then renamed into it. So a file is
// there completely or not at all, and whatever ends the program in between, nothing that was there before is lost.
class Placing
{
public:
    enum Way {
        Beside, // under a new name, next to the one that is there
        Replace, // in its place; what was there gets a new name
        Fill, // only what isn't there; the rest stays in a folder of its own
    };
    // Opens the folder where it will be and makes the hidden one. ok() is false when that isn't possible
    Placing(const QByteArray &parent, Way way, const QDateTime &from);
    ~Placing(); // takes away what wasn't placed, but never something that was there before
    bool ok() const { return m_inner >= 0; }
    static constexpr const char *Inner = "restored";
    int folder() const { return m_inner; } // where to write
    int outer() const { return m_outer; } // the one around it, the only place where restic may write
    const QByteArray &path() const { return m_parent; }

    // From the hidden folder to its place. as: how it was called; wanted: how it shall be called, or empty for as
    // Gives the whole path, or nothing and the reason in problem
    QByteArray place(const QByteArray &as, const QByteArray &wanted, QByteArray *kept, QString *problem);
    // Fill: everything in the hidden folder goes into the folder itself. rest: where the ones are whose names were taken
    qint64 fill(const QByteArray &rest, QByteArray *restPath, QString *problem);
    // Files that couldn't be read completely get a name that says so. path: as restic prints it. Gives its new name
    QByteArray damaged(const QByteArray &path);

    static QByteArray beside(const QByteArray &name, const QDateTime &from, const QByteArray &word, int number); // "letter (2026-12-24 10.30).odt"
    static QStringList tidy(); // after a crash. Gives what it put back or kept, for the log
    static bool wipe(int parent, const std::string &name); // with everything in it, and never through a link

private:
    void note(const char *phase, const QByteArray &name = {}, const QByteArray &kept = {}, quint64 ino = 0, quint64 dev = 0);
    static QString pending();
    QByteArray m_parent, m_stage;
    Held::Fd m_folder, m_outer, m_inner;
    const Way m_way;
    const QDateTime m_from;
    bool m_keep = false; // something that was there before could still be inside
};
