// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "held.h"

#include <QByteArrayList>
#include <QJsonObject>
#include <QString>
#include <atomic>
#include <functional>
#include <memory>

// A password. It is in one place of the memory, and wiped there afterwards.
class Secret
{
public:
    explicit Secret(QByteArray &&value);
    ~Secret();
    Secret(const Secret &) = delete;
    const char *data() const { return m_value.data(); }
    size_t size() const { return m_value.size(); }
    static std::shared_ptr<const Secret> read(int fd); // all that a pipe has, and closes it. Null when it is empty

private:
    std::vector<char> m_value;
};
using Password = std::shared_ptr<const Secret>;

// restic: starts it and understands what it says. All of this waits, so it is only used in threads of their own.
namespace Engine
{
enum Kind { Fine, Partial, NoRepository, Locked, WrongPassword, Full, Gone, Network, HostKey, Refused, ReadOnly, Denied, Damaged, Stopped, NotInstalled, Other };
QString word(Kind kind); // as the state has it

struct Place { // where the repository is
    QByteArray repository; // for sftp. A folder is given to restic by the number of the open file, never by its name:
    Held::Fd folder; // when its disk goes away, nothing is written to the empty folder that is left behind
    QByteArrayList options;
};
struct Answer {
    int code = -1;
    Kind kind = Other;
    QByteArray out; // what it printed, but not the lines that were handed over
    QString problem; // in its own words
    bool ok() const { return kind == Fine; }
};
struct Order {
    QByteArrayList words;
    std::function<void(const QJsonObject &)> line = nullptr; // each line of JSON, as it comes
    const std::atomic_bool *stop = nullptr;
    bool calm = false; // least important work of the computer
    int only = -1; // an open folder, the only one where it may write besides its own cache. For restic it is Only
    bool locks = false; // it takes a lock there, so it is noted who did
};

inline constexpr const char *Only = "/proc/self/fd/5/"; // with the name of a folder in it: restic takes the number itself for a link and wants to replace it
QString program(); // empty when restic isn't installed
QString version();
QString cache(); // the folder for its cache and its temporary files
Answer run(const Place &place, const Password &password, const Order &order);
// Was this lock made by a restic of this program that isn't running any more?
bool ours(const QJsonObject &lock);
QString notes(); // the file with who was started
Kind judge(int code, const QByteArray &text); // from its exit code and what it said
}
