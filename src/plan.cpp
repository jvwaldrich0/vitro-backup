// SPDX-License-Identifier: GPL-3.0-or-later
#include "plan.h"
#include "text.h"

#include <QJsonDocument>
#include <QRandomGenerator>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace
{
QJsonArray packed(const QByteArrayList &list)
{
    QJsonArray out;
    for (const QByteArray &one : list)
        out << Text::pack(one);
    return out;
}
QByteArrayList paths(const QJsonValue &json)
{
    QByteArrayList out;
    for (const QJsonValue &one : json.toArray()) {
        QByteArray path = Text::unpack(one.toString());
        while (path.size() > 1 && path.endsWith('/'))
            path.chop(1);
        if (path.startsWith('/') && !path.contains('\0') && !path.contains("/../") && !path.endsWith("/..") && !path.contains("//") && !out.contains(path))
            out << path;
    }
    return out;
}
}

QJsonObject Plan::json() const
{
    return {{"id"_L1, id}, {"target"_L1, target.json()}, {"sources"_L1, packed(sources)}, {"excluded"_L1, packed(excluded)}, {"system"_L1, system}, {"caches"_L1, caches}, {"trash"_L1, trash}, {"flatpaks"_L1, flatpaks}, {"machines"_L1, machines}, {"hours"_L1, hours}, {"clean"_L1, clean},
        {"keep"_L1, QJsonObject{{"daily"_L1, keep.daily}, {"weekly"_L1, keep.weekly}, {"monthly"_L1, keep.monthly}, {"yearly"_L1, keep.yearly}}}};
}

Plan Plan::from(const QJsonObject &json)
{
    Plan out;
    const QString id = json["id"_L1].toString();
    if (id.size() == 16 && std::all_of(id.cbegin(), id.cend(), [](QChar c) { return c.isDigit() || (c >= u'a' && c <= u'f'); }))
        out.id = id;
    out.target = Target::from(json["target"_L1].toObject());
    out.sources = paths(json["sources"_L1]);
    out.excluded = paths(json["excluded"_L1]);
    out.system = json["system"_L1].toBool(true);
    out.caches = json["caches"_L1].toBool(true);
    out.trash = json["trash"_L1].toBool(true);
    out.flatpaks = json["flatpaks"_L1].toBool(true);
    out.machines = json["machines"_L1].toBool(false);
    const int hours = json["hours"_L1].toInt(24);
    out.hours = hours <= 0 ? 0 : qBound(1, hours, 24 * 31);
    out.clean = json["clean"_L1].toBool(true);
    const QJsonObject keep = json["keep"_L1].toObject();
    const auto number = [&](QLatin1StringView name, int usual, int least) { return qBound(least, keep[name].toInt(usual), 1000); };
    out.keep = {number("daily"_L1, 7, 1), number("weekly"_L1, 5, 0), number("monthly"_L1, 12, 0), number("yearly"_L1, 3, 0)};
    return out;
}

Plan Plan::usual(const QByteArray &home)
{
    Plan out;
    out.sources << home;
    return out;
}

QString Plan::fresh() { return u"%1"_s.arg(QRandomGenerator::system()->generate64(), 16, 16, QChar(u'0')); }

QList<Snapshot> Snapshot::read(const QByteArray &json)
{
    QList<Snapshot> out;
    for (const QJsonValue &one : QJsonDocument::fromJson(json).array()) {
        Snapshot s;
        s.id = one["id"_L1].toString();
        s.host = one["hostname"_L1].toString();
        for (const QJsonValue &path : one["paths"_L1].toArray())
            s.paths << path.toString().toUtf8();
        s.tags = one["tags"_L1].toVariant().toStringList();
        s.time = QDateTime::fromString(one["time"_L1].toString(), Qt::ISODateWithMs).toMSecsSinceEpoch();
        const QJsonObject summary = one["summary"_L1].toObject();
        if (!summary.isEmpty()) {
            s.files = summary["total_files_processed"_L1].toInteger();
            s.bytes = summary["total_bytes_processed"_L1].toInteger();
            s.added = summary["data_added_packed"_L1].toInteger();
        }
        if (s.id.size() == 64)
            out << s;
    }
    std::stable_sort(out.begin(), out.end(), [](const Snapshot &a, const Snapshot &b) { return a.time > b.time; });
    return out;
}

QJsonObject Snapshot::json() const
{
    return {{"id"_L1, id}, {"host"_L1, host}, {"paths"_L1, packed(paths)}, {"time"_L1, time}, {"files"_L1, files}, {"bytes"_L1, bytes}, {"added"_L1, added}, {"complete"_L1, complete() && !tags.contains(u"repaired"_s)}, {"ours"_L1, tags.contains(u"vitro-backup"_s)}};
}

qint64 Policy::next(int hours, const Past &past, qint64 now)
{
    if (hours <= 0)
        return 0;
    qint64 at = past.good ? past.good + hours * Hour - qMin(hours * Hour / 12, Hour) : past.since; // a little early, or a daily one wanders around the clock
    if (past.good > now)
        at = now; // the clock was set back
    if (past.failures > 0 && past.tried <= now) // again after 1, 2, 4… hours, but not less often than usual, and once a day at least
        at = qMax(at, past.tried + qMin<qint64>(Hour << qMin(past.failures - 1, 10), qMin<qint64>(hours * Hour, Day)) - Hour / 12);
    return at;
}

bool Policy::late(int hours, const Past &past, qint64 now)
{
    const qint64 last = past.good ? past.good : past.since;
    return hours > 0 && last > 0 && now - last > (hours <= 6 ? Day : hours < 48 ? 3 * Day : 2 * hours * Hour);
}

bool Policy::shrunk(qint64 files, qint64 bytes, qint64 oldFiles, qint64 oldBytes)
{
    return (oldFiles >= 10 && files * 2 < oldFiles) || (oldBytes >= 1'000'000 && bytes * 2 < oldBytes);
}

QStringList Policy::leaving(const QList<Snapshot> &mine, const QStringList &byRules, const QString &lastGood, qint64 now, QString *refused)
{
    // the newest complete one by its time, and the one that this program knows to be the last: they are the same unless the clock was changed
    QString newest;
    qint64 newestTime = 0, knownTime = 0;
    for (const Snapshot &one : mine) {
        if (one.complete() && one.time > newestTime) {
            newest = one.id;
            newestTime = one.time;
        }
        if (one.id == lastGood)
            knownTime = one.time;
        if (one.time > now + Hour) {
            *refused = u"clock"_s;
            return {};
        }
    }
    if (lastGood.isEmpty() || knownTime == 0) // the last good one isn't there
        return {};
    if (newest != lastGood) {
        *refused = u"clock"_s;
        return {};
    }
    QStringList out;
    for (const Snapshot &one : mine)
        if (one.id != lastGood && one.time < knownTime && ((one.complete() && byRules.contains(one.id)) || (!one.complete() && now - one.time > 30 * Day)))
            out << one.id;
    return out;
}

QByteArrayList Policy::words(const Plan::Keep &keep)
{
    return {"--keep-daily", QByteArray::number(keep.daily), "--keep-weekly", QByteArray::number(keep.weekly), "--keep-monthly", QByteArray::number(keep.monthly), "--keep-yearly", QByteArray::number(keep.yearly)};
}
