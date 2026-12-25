// SPDX-License-Identifier: GPL-3.0-or-later
#include "held.h"

#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <linux/openat2.h>
#include <memory>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <unistd.h>

namespace
{
int open2(int at, const char *path, uint64_t resolve)
{
    open_how how{};
    how.flags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK;
    how.resolve = resolve;
    long fd;
    do
        fd = syscall(SYS_openat2, at, path, &how, sizeof how);
    while (fd < 0 && (errno == EINTR || errno == EAGAIN));
    return int(fd);
}
}

Held::Fd::~Fd()
{
    if (m_fd >= 0) {
        const int kept = errno;
        close(m_fd);
        errno = kept;
    }
}

bool Held::Entry::folder() const { return S_ISDIR(mode); }
bool Held::Entry::link() const { return S_ISLNK(mode); }
bool Held::Entry::regular() const { return S_ISREG(mode); }

int Held::folder(int at, const std::string &path)
{
    constexpr uint64_t strict = RESOLVE_BENEATH | RESOLVE_NO_SYMLINKS | RESOLVE_NO_XDEV | RESOLVE_NO_MAGICLINKS;
    if (path.size() < 4000)
        return open2(at, path.empty() ? "." : path.c_str(), strict);
    // longer than the kernel takes in one go: in steps
    Fd held;
    for (size_t from = 0; from < path.size();) {
        size_t to = path.size();
        if (to - from >= 4000)
            to = path.rfind('/', from + 4000);
        if (to == std::string::npos || to <= from) {
            errno = ENAMETOOLONG;
            return -1;
        }
        Fd next(open2(held < 0 ? at : int(held), path.substr(from, to - from).c_str(), strict));
        if (next < 0)
            return -1;
        held = std::move(next);
        from = to + 1;
    }
    return held.take();
}

int Held::absolute(const std::string &path)
{
    if (path.empty() || path[0] != '/') {
        errno = EINVAL;
        return -1;
    }
    return open2(AT_FDCWD, path.c_str(), RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS);
}

bool Held::look(int at, const std::string &name, Entry &out)
{
    struct statx s;
    if (statx(at, name.c_str(), AT_SYMLINK_NOFOLLOW | AT_NO_AUTOMOUNT | AT_STATX_DONT_SYNC | (name.empty() ? AT_EMPTY_PATH : 0), STATX_BASIC_STATS | STATX_MNT_ID, &s) != 0)
        return false;
    out.ino = s.stx_ino;
    out.dev = makedev(s.stx_dev_major, s.stx_dev_minor);
    out.mount = s.stx_mnt_id;
    out.links = s.stx_nlink;
    out.bytes = int64_t(s.stx_blocks) * 512;
    out.length = int64_t(s.stx_size);
    out.changed = s.stx_ctime.tv_sec * 1000000000LL + s.stx_ctime.tv_nsec;
    out.modified = s.stx_mtime.tv_sec * 1000000000LL + s.stx_mtime.tv_nsec;
    out.mode = s.stx_mode;
    out.owner = s.stx_uid;
    return true;
}

bool Held::names(int folder, std::vector<std::string> &out)
{
    out.clear();
    const int again = openat(folder, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC); // with its own place in the list
    if (again < 0)
        return false;
    const std::unique_ptr<DIR, int (*)(DIR *)> dir(fdopendir(again), closedir);
    if (!dir) {
        close(again);
        return false;
    }
    for (;;) {
        errno = 0;
        const dirent *e = readdir(dir.get());
        if (!e)
            return errno == 0;
        const std::string name = e->d_name;
        if (name != "." && name != "..")
            out.push_back(name);
    }
}

bool Held::plain(const std::string &name)
{
    return !name.empty() && name != "." && name != ".." && name.size() < 256 && name.find('/') == std::string::npos && name.find('\0') == std::string::npos;
}

uint64_t Held::mix(uint64_t a, uint64_t b)
{
    uint64_t x = a ^ (b + 0x9e3779b97f4a7c15ULL + (a << 6) + (a >> 2)); // splitmix64
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

uint64_t Held::mark(const std::string &name, const Entry &entry)
{
    uint64_t h = 0xcbf29ce484222325ULL;
    for (const char c : name)
        h = (h ^ uint8_t(c)) * 0x100000001b3ULL;
    h = mix(h, entry.ino);
    h = mix(h, uint64_t(entry.length));
    h = mix(h, uint64_t(entry.bytes));
    h = mix(h, uint64_t(entry.changed));
    return mix(h, entry.mode);
}
