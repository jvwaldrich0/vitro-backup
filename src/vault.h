// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine.h"

// Where the password of the backup is: the wallet of the desktop (Secret Service), and never a file of this program.
// These wait, as the wallet can ask the person to open it. The tests have one of their own.
class Vault
{
public:
    struct Answer {
        Password password;
        QString problem; // "walletMissing", "walletLocked", "noPassword"
        QString detail;
    };
    virtual ~Vault() = default;
    virtual Answer read(const QString &id, bool ask); // ask: the wallet may ask the person to open it
    virtual Answer write(const QString &id, const QString &label, const Password &password);
    virtual void remove(const QString &id);
};
