// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sheet.h"

#include <QJSValue>
#include <QUrl>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// What the window works with. All of the work is done by the service; this asks it, and hands passwords over in a pipe.
class Desk : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(QVariantMap state READ state NOTIFY stateChanged)
    Q_PROPERTY(QVariantMap plan READ plan NOTIFY planChanged) // with "disks", "home" and "snapshots"
    Q_PROPERTY(bool ready READ ready NOTIFY stateChanged) // the service has answered
    Q_PROPERTY(QString trouble READ trouble NOTIFY stateChanged) // why it didn't
    Q_PROPERTY(qreal pace READ pace CONSTANT)

public:
    explicit Desk(QObject *parent = nullptr);
    QVariantMap state() const { return m_state; }
    QVariantMap plan() const { return m_plan; }
    bool ready() const { return !m_state.isEmpty(); }
    QString trouble() const { return m_trouble; }
    qreal pace() const;

    Q_INVOKABLE void refresh(); // disks come and go
    Q_INVOKABLE void tell(const QString &method, const QVariantList &arguments = {}); // to the service, without an answer
    // done gets the answer as an object with "result". Objects among the arguments go as JSON
    Q_INVOKABLE void ask(const QString &method, const QVariantList &arguments, const QJSValue &done);
    Q_INVOKABLE void askWith(const QString &method, const QVariantList &arguments, const QString &password, const QJSValue &done); // the password last

    // the recovery sheet
    Q_INVOKABLE QString generate() const; // a password that can be read aloud and typed
    Q_INVOKABLE QString write(const QUrl &file, const QVariantMap &target, const QString &password); // a PDF. Empty, or what went wrong
    Q_INVOKABLE void print(const QVariantMap &target, const QString &password, const QJSValue &done); // done(true) when it went to a printer
    Q_INVOKABLE void password(const QJSValue &done); // of the plan, from the wallet: done(password, problem)

    Q_INVOKABLE QString words(const QString &problem) const; // what a word of the service means
    Q_INVOKABLE QString size(double bytes) const;
    Q_INVOKABLE QString number(double n) const;
    Q_INVOKABLE QString date(double ms, bool withTime = true) const;
    Q_INVOKABLE QString ago(double ms) const; // "3 hours ago"
    Q_INVOKABLE QString pack(const QUrl &file) const; // as the service wants paths
    Q_INVOKABLE QString typed(const QString &path) const; // the same for one that was typed
    Q_INVOKABLE QString name(const QString &packed) const; // for the eyes
    Q_INVOKABLE QString last(const QString &packed) const; // only its own name
    Q_INVOKABLE QString above(const QString &packed) const;
    Q_INVOKABLE QString into(const QString &packed, const QString &way, const QString &folder) const; // where a restore puts it, for the eyes
    Q_INVOKABLE void show(const QString &packed); // in the file manager
    Q_INVOKABLE void copy(const QString &text, bool secret = false);

Q_SIGNALS:
    void stateChanged();
    void planChanged();

private Q_SLOTS:
    void fetch();

private:
    void send(const QString &method, QVariantList arguments, const QJSValue &done);
    Sheet sheet(const QVariantMap &target, const QString &password) const;
    QVariantMap m_state, m_plan;
    QString m_trouble;
};
