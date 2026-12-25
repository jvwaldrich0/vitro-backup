// SPDX-License-Identifier: GPL-3.0-or-later
#include "words.h"

#include <QCoreApplication>
#include <QHash>

static QString tr(const char *text) { return QCoreApplication::translate("Words", text); }

QString Words::problem(const QString &word)
{
    static const QHash<QString, const char *> all{
        {QStringLiteral("partial"), QT_TRANSLATE_NOOP("Words", "Some files couldn't be read. The rest is kept.")},
        {QStringLiteral("noRepository"), QT_TRANSLATE_NOOP("Words", "There are no backups at that place any more.")},
        {QStringLiteral("locked"), QT_TRANSLATE_NOOP("Words", "Another computer is working with the backups, or stopped in the middle of it.")},
        {QStringLiteral("password"), QT_TRANSLATE_NOOP("Words", "The password doesn't open the backups.")},
        {QStringLiteral("full"), QT_TRANSLATE_NOOP("Words", "There is no room left where the backups are.")},
        {QStringLiteral("gone"), QT_TRANSLATE_NOOP("Words", "The disk with the backups went away, or doesn't answer.")},
        {QStringLiteral("network"), QT_TRANSLATE_NOOP("Words", "The computer with the backups doesn't answer.")},
        {QStringLiteral("hostKey"), QT_TRANSLATE_NOOP("Words", "The computer with the backups isn't known, or isn't the same as before.")},
        {QStringLiteral("refused"), QT_TRANSLATE_NOOP("Words", "The computer with the backups doesn't let you in. It needs an SSH key that works without a question.")},
        {QStringLiteral("readOnly"), QT_TRANSLATE_NOOP("Words", "Nothing can be written there: it is read only.")},
        {QStringLiteral("denied"), QT_TRANSLATE_NOOP("Words", "You may not write there.")},
        {QStringLiteral("damaged"), QT_TRANSLATE_NOOP("Words", "A part of the backups can't be read any more. Nothing old is deleted until this is repaired.")},
        {QStringLiteral("engine"), QT_TRANSLATE_NOOP("Words", "restic isn't installed. It does the work: sudo pacman -S restic")},
        {QStringLiteral("disk"), QT_TRANSLATE_NOOP("Words", "The disk with the backups isn't connected.")},
        {QStringLiteral("folder"), QT_TRANSLATE_NOOP("Words", "The folder with the backups isn't there.")},
        {QStringLiteral("inside"), QT_TRANSLATE_NOOP("Words", "The place for the backups is inside of what is backed up. Choose another one.")},
        {QStringLiteral("taken"), QT_TRANSLATE_NOOP("Words", "There are other things in that folder.")},
        {QStringLiteral("nothing"), QT_TRANSLATE_NOOP("Words", "There is nothing to back up.")},
        {QStringLiteral("missing"), QT_TRANSLATE_NOOP("Words", "It isn't in this backup.")},
        {QStringLiteral("walletMissing"), QT_TRANSLATE_NOOP("Words", "There is no wallet that keeps the password. In System Settings, KDE Wallet turns it on.")},
        {QStringLiteral("walletLocked"), QT_TRANSLATE_NOOP("Words", "The wallet with the password is closed.")},
        {QStringLiteral("noPassword"), QT_TRANSLATE_NOOP("Words", "The password isn't in the wallet any more. It is on your recovery sheet.")},
        {QStringLiteral("battery"), QT_TRANSLATE_NOOP("Words", "Waiting for the computer to be plugged in.")},
        {QStringLiteral("metered"), QT_TRANSLATE_NOOP("Words", "Waiting for a connection that isn't paid by use.")},
        {QStringLiteral("stopped"), QT_TRANSLATE_NOOP("Words", "It was stopped.")},
    };
    if (word.isEmpty())
        return {};
    const char *text = all.value(word);
    return tr(text ? text : QT_TRANSLATE_NOOP("Words", "Something went wrong."));
}
