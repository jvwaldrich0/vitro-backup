// SPDX-License-Identifier: GPL-3.0-or-later
#include "desk.h"
#include "text.h"
#include "vault.h"
#include "words.h"
#include "work.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusUnixFileDescriptor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QJSEngine>
#include <QJsonDocument>
#include <QLocale>
#include <QMimeData>
#include <QPageLayout>
#include <QPrintDialog>
#include <QPrinter>
#include <QRandomGenerator>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QtConcurrentRun>
#include <fcntl.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
const QString Name = QStringLiteral(APP_ID), Path = u"/Backup"_s;
constexpr int Long = 24 * 3600 * 1000; // reading a whole home folder or a slow server takes its time
QVariantMap parsed(const QDBusMessage &reply) { return QJsonDocument::fromJson(reply.arguments().value(0).toString().toUtf8()).object().toVariantMap(); }
}

Desk::Desk(QObject *parent)
    : QObject(parent)
{
    auto bus = QDBusConnection::sessionBus();
    bus.connect(Name, Path, Name, u"Changed"_s, this, SLOT(fetch()));
    auto *watcher = new QDBusServiceWatcher(Name, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, &Desk::fetch);
    fetch();
}

qreal Desk::pace() const
{
    return qBound(0.0, QSettings(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + u"/kdeglobals"_s, QSettings::IniFormat).value(u"KDE/AnimationDurationFactor"_s, 1.0).toDouble(), 4.0);
}

void Desk::fetch()
{
    auto *watch = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(Name, Path, Name, u"State"_s)), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch] {
        watch->deleteLater();
        const QVariantMap state = parsed(watch->reply());
        m_trouble = watch->isError() ? watch->error().message() : QString();
        const bool plan = state[u"made"_s] != m_state[u"made"_s] || state[u"count"_s] != m_state[u"count"_s] || state[u"target"_s] != m_state[u"target"_s] || m_plan.isEmpty();
        if (state != m_state || watch->isError()) {
            m_state = state;
            Q_EMIT stateChanged();
        }
        if (plan && !state.isEmpty())
            refresh();
    });
}

void Desk::refresh()
{
    auto *watch = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(Name, Path, Name, u"Plan"_s)), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch] {
        watch->deleteLater();
        const QVariantMap plan = parsed(watch->reply());
        if (plan.isEmpty() || plan == m_plan)
            return;
        m_plan = plan;
        Q_EMIT planChanged();
    });
}

void Desk::send(const QString &method, QVariantList arguments, const QJSValue &done)
{
    for (QVariant &one : arguments) {
        if (one.metaType() == QMetaType::fromType<QJSValue>())
            one = one.value<QJSValue>().toVariant();
        if (one.metaType() == QMetaType::fromType<QVariantMap>())
            one = QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(one.toMap())).toJson(QJsonDocument::Compact));
    }
    auto call = QDBusMessage::createMethodCall(Name, Path, Name, method);
    call.setArguments(arguments);
    auto *watch = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, Long), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, done] {
        watch->deleteLater();
        QVariantMap answer = parsed(watch->reply());
        if (answer.isEmpty()) // Restore and Trust answer with a word
            answer = {{u"result"_s, watch->isError() ? QVariant(u"other"_s) : watch->reply().arguments().value(0)}, {u"detail"_s, watch->isError() ? watch->error().message() : QString()}};
        if (QJSEngine *engine = qjsEngine(this); engine && done.isCallable())
            done.call({engine->toScriptValue(answer)});
    });
}

void Desk::tell(const QString &method, const QVariantList &arguments) { send(method, arguments, {}); }
void Desk::ask(const QString &method, const QVariantList &arguments, const QJSValue &done) { send(method, arguments, done); }

void Desk::askWith(const QString &method, const QVariantList &arguments, const QString &password, const QJSValue &done)
{
    int ends[2];
    if (pipe2(ends, O_CLOEXEC) != 0)
        return;
    QByteArray word = password.toUtf8();
    fcntl(ends[1], F_SETFL, O_NONBLOCK);
    if (::write(ends[1], word.constData(), size_t(word.size())) != word.size())
        qWarning("The password doesn't fit into a pipe");
    explicit_bzero(word.data(), size_t(word.size()));
    close(ends[1]);
    QDBusUnixFileDescriptor pipe;
    pipe.giveFileDescriptor(ends[0]);
    send(method, QVariantList(arguments) << QVariant::fromValue(pipe), done);
}

QString Desk::generate() const
{
    // 30 letters of 31 are 148 bits. None looks like another one: no 0, 1, i, l, o
    static constexpr char16_t Letters[] = u"abcdefghjkmnpqrstuvwxyz23456789";
    QString out;
    for (int i = 0; i < 30; ++i) {
        if (i && i % 5 == 0)
            out += u'-';
        out += Letters[QRandomGenerator::system()->bounded(int(std::size(Letters)) - 1)];
    }
    return out;
}

Sheet Desk::sheet(const QVariantMap &target, const QString &password) const
{
    return {Target::from(QJsonObject::fromVariantMap(target)), password, QSysInfo::machineHostName()};
}

QString Desk::write(const QUrl &file, const QVariantMap &target, const QString &password)
{
    if (!file.isLocalFile())
        return tr("It can only be saved on this computer or a disk of it.");
    QString path = file.toLocalFile();
    if (!path.endsWith(u".pdf"_s, Qt::CaseInsensitive))
        path += u".pdf"_s;
    return sheet(target, password).write(path);
}

void Desk::print(const QVariantMap &target, const QString &password, const QJSValue &done)
{
    auto *printer = new QPrinter;
    printer->setDocName(tr("Recovery sheet"));
    printer->setPageMargins(QMarginsF(20, 20, 20, 20), QPageLayout::Millimeter);
    auto *dialog = new QPrintDialog(printer);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setOption(QAbstractPrintDialog::PrintToFile, false);
    connect(dialog, &QDialog::finished, this, [=, this](int result) {
        if (result == QDialog::Accepted)
            sheet(target, password).paint(*printer);
        if (QJSEngine *engine = qjsEngine(this); engine && done.isCallable())
            done.call({result == QDialog::Accepted});
        delete printer;
    });
    dialog->open();
}

void Desk::password(const QJSValue &done)
{
    const QString id = m_plan[u"id"_s].toString();
    auto *watch = new QFutureWatcher<Vault::Answer>(this); // the answer of QML stays in this thread
    connect(watch, &QFutureWatcherBase::finished, this, [watch, done] {
        watch->deleteLater();
        const Vault::Answer found = watch->result();
        done.call({found.password ? QString::fromUtf8(found.password->data(), qsizetype(found.password->size())) : QString(), found.problem});
    });
    watch->setFuture(QtConcurrent::run([id] { return Vault().read(id, true); }));
}

QString Desk::words(const QString &problem) const { return Words::problem(problem); }
QString Desk::size(double bytes) const { return Text::size(qint64(bytes)); }
QString Desk::number(double n) const { return QLocale().toString(qint64(n)); }

QString Desk::date(double ms, bool withTime) const
{
    if (ms <= 0)
        return {};
    const QDateTime time = QDateTime::fromMSecsSinceEpoch(qint64(ms));
    const QDate today = QDate::currentDate();
    const QString day = time.date() == today ? tr("Today") : time.date() == today.addDays(-1) ? tr("Yesterday") : QLocale().toString(time.date(), time.date().year() == today.year() ? u"ddd, d MMM"_s : u"d MMM yyyy"_s).remove(u'.'); // "28 jan." would end sentences twice
    return withTime ? day + u", "_s + QLocale().toString(time.time(), QLocale::ShortFormat) : day;
}

QString Desk::ago(double ms) const
{
    const qint64 minutes = (QDateTime::currentMSecsSinceEpoch() - qint64(ms)) / 60'000;
    return ms <= 0 ? tr("never") : minutes < 2 ? tr("just now") : minutes < 120 ? tr("%n minute(s) ago", "", int(minutes)) : minutes < 48 * 60 ? tr("%n hour(s) ago", "", int(minutes / 60)) : tr("%n day(s) ago", "", int(minutes / 1440));
}

QString Desk::pack(const QUrl &file) const { return Text::pack(QFile::encodeName(QDir::cleanPath(file.toLocalFile()))); }
QString Desk::typed(const QString &path) const { return Text::pack(path.trimmed().toUtf8()); }
QString Desk::name(const QString &packed) const { return Text::name(Text::unpack(packed)); }

QString Desk::into(const QString &packed, const QString &way, const QString &folder) const
{
    return Text::name(Work::into(Text::unpack(packed), way, Text::unpack(folder), Text::unpack(m_plan["home"_L1].toString())));
}

QString Desk::last(const QString &packed) const
{
    const QByteArray path = Text::unpack(packed);
    return path == "/" ? u"/"_s : Text::name(path.sliced(path.lastIndexOf('/') + 1));
}

QString Desk::above(const QString &packed) const
{
    const qsizetype at = packed.lastIndexOf(u'/');
    return at <= 0 ? u"/"_s : packed.first(at);
}

void Desk::show(const QString &packed)
{
    const QString files = u"org.freedesktop.FileManager1"_s;
    auto call = QDBusMessage::createMethodCall(files, u"/org/freedesktop/FileManager1"_s, files, u"ShowItems"_s);
    call << QStringList{u"file://"_s + packed} << QString(); // packed paths are encoded as in a URL
    QDBusConnection::sessionBus().asyncCall(call);
}

void Desk::copy(const QString &text, bool secret)
{
    auto *data = new QMimeData;
    data->setText(text);
    if (secret) // the history of the clipboard doesn't keep it
        data->setData(u"x-kde-passwordManagerHint"_s, "secret");
    QGuiApplication::clipboard()->setMimeData(data);
}
