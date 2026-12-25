// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "service.h"
#include "world.h"

#include <QCoreApplication>
#include <csignal>
#include <sys/prctl.h>

// The service of a world, with a wallet that is a folder of the test. As a program of its own it can be killed.
struct Purse : Vault { // in a file of the test, so that it is still there after a kill
    QString path;
    std::atomic_bool missing = false, locked = false;
    Answer read(const QString &id, bool ask) override
    {
        if (missing)
            return {nullptr, u"walletMissing"_s, {}};
        if (locked && !ask)
            return {nullptr, u"walletLocked"_s, {}};
        QFile file(path + u'/' + id);
        if (!file.open(QIODevice::ReadOnly))
            return {nullptr, u"noPassword"_s, {}};
        return {std::make_shared<const Secret>(file.readAll()), {}, {}};
    }
    Answer write(const QString &id, const QString &, const Password &password) override
    {
        QFile file(path + u'/' + id);
        if (missing || !file.open(QIODevice::WriteOnly))
            return {nullptr, u"walletMissing"_s, {}};
        file.write(password->data(), qint64(password->size()));
        return {password, {}, {}};
    }
    void remove(const QString &id) override { QFile::remove(path + u'/' + id); }
};

static Service::Around around(const QByteArray &top, const std::shared_ptr<Purse> &purse)
{
    Service::Around out;
    const QString folder = QFile::decodeName(top);
    out.work.home = top + "home";
    out.work.etc = {};
    out.work.lists = folder + u"lists"_s;
    out.config = folder + u"config"_s;
    out.state = folder + u"state"_s;
    purse->path = folder + u"purse"_s;
    QDir().mkpath(purse->path);
    out.vault = purse;
    out.now = [] { return Service::Now(); };
    out.units = false;
    return out;
}

static int serve(QCoreApplication &app, const char *top)
{
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    Service service(around(top, std::make_shared<Purse>()));
    if (!service.claim())
        return 1;
    service.start();
    return app.exec();
}
