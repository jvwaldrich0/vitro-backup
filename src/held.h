// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Files are always reached from a folder that is held open, and never through a symbolic link or into another mounted
// file system: the kernel refuses that (openat2), so what other programs move around meanwhile can't lead anywhere else.
// Names are bytes, as the disk has them. Nothing here uses Qt: the part that runs as root is made of it too.
namespace Held
{
class Fd
{
public:
    explicit Fd(int fd = -1) : m_fd(fd) {}
    Fd(Fd &&other) noexcept : m_fd(std::exchange(other.m_fd, -1)) {}
    Fd &operator=(Fd &&other) noexcept { std::swap(m_fd, other.m_fd); return *this; }
    ~Fd();
    operator int() const { return m_fd; }
    int take() { return std::exchange(m_fd, -1); }

private:
    int m_fd;
};

struct Entry {
    uint64_t ino = 0, dev = 0, mount = 0, links = 0;
    int64_t bytes = 0; // in use on the disk, by blocks
    int64_t length = 0;
    int64_t changed = 0, modified = 0; // ctime and mtime in nanoseconds
    uint32_t mode = 0, owner = 0;
    bool folder() const;
    bool link() const;
    bool regular() const;
};

// All of these leave errno when they fail
int folder(int at, const std::string &path); // path is relative to at, with no ".." in it; "" or "." is at itself
int absolute(const std::string &path); // a folder by its whole path, with no link anywhere in it. Mounts are crossed
bool look(int at, const std::string &name, Entry &out); // never follows a link; "" is at itself
bool names(int folder, std::vector<std::string> &out); // without . and ..
bool plain(const std::string &name); // one part of a path

uint64_t mix(uint64_t a, uint64_t b);
uint64_t mark(const std::string &name, const Entry &entry); // another one when the file is another, or was changed
}
