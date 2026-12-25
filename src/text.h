// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QString>

// Names of files are bytes. What people see of them is text, and what goes over D-Bus is packed so that nothing is lost.
namespace Text
{
QString name(const QByteArray &bytes); // for the eyes: nothing invisible, no new line
QString size(qint64 bytes);
QByteArray unquote(const QString &quoted); // names inside of a repository are written as Go quotes them
QByteArray lossy(const QByteArray &bytes); // as restic prints them: each byte that isn't UTF-8 becomes U+FFFD
QByteArray literal(const QByteArray &path); // a pattern of restic that means only this path
QString pack(const QByteArray &path);
QByteArray unpack(const QString &packed);
}
