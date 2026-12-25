// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "target.h"

class QPagedPaintDevice;

// One page of paper with all that is needed to get everything back on another computer: where the backups are, the
// password, and how it is done with this program and without it.
struct Sheet {
    Target target;
    QString password, computer;

    void paint(QPagedPaintDevice &device) const;
    QString write(const QString &path) const; // as a PDF that only this person may read. Empty, or what went wrong
    QStringList commands() const; // that need nothing but restic
};
