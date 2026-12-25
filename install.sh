#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build the app and install it for the current user, or remove it.
# Nothing is written outside of the home directory, and no backup starts before you set it up in the window.
# usage: install.sh [--remove]
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); build=$here/build
prefix=$HOME/.local; data=${XDG_DATA_HOME:-$prefix/share}; id=io.github.jvwaldrich0.VitroBackup
desktop=$data/applications/$id.desktop; icon=$data/icons/hicolor/scalable/apps/$id.svg
bus=$data/dbus-1/services; units=$data/systemd/user

refresh() { # the menu and the icons, where these tools exist
    { update-desktop-database -q "$data/applications" || true; kbuildsycoca6 || true; } > /dev/null 2>&1
    if [[ -f $data/icons/hicolor/icon-theme.cache ]]; then gtk-update-icon-cache -qtf "$data/icons/hicolor" 2> /dev/null || true; fi
}

case ${1:-} in
--remove)
    systemctl --user disable --now vitro-backup.timer vitro-backup.service 2> /dev/null || true
    rm -f "$prefix/bin/vitro-backup" "$prefix/bin/vitro-backupd" "$desktop" "$icon" "$bus/$id.service" "$bus/$id.Window.service" "$units"/vitro-backup{.service,.timer,-tick.service}
    systemctl --user daemon-reload 2> /dev/null || true
    refresh
    echo "Removed. No more backups are made. The ones that exist, the settings in ${XDG_CONFIG_HOME:-$HOME/.config}/vitro-backup and the password in the wallet stay."
    exit ;;
"") ;;
*)
    echo "usage: install.sh [--remove]" >&2
    exit 2 ;;
esac

cmake -S "$here" -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" > /dev/null
cmake --build "$build" -j"${JOBS:-$(nproc)}" --target vitro-backup vitro-backupd > /dev/null
# install replaces the file instead of writing into it, so an open window goes on
install -Dm755 -t "$prefix/bin" "$build/vitro-backup" "$build/vitro-backupd"
install -Dm644 "$build/$id.desktop" "$desktop"
install -Dm644 -t "$bus" "$build/$id.service" "$build/$id.Window.service"
install -Dm644 -t "$units" "$build/vitro-backup.service" "$build/vitro-backup-tick.service" "$here/data/vitro-backup.timer"
install -Dm644 "$here/data/icon.svg" "$icon"
refresh
if systemctl --user daemon-reload 2> /dev/null; then
    systemctl --user try-restart vitro-backup.service || true # a backup that was running goes on with the next one
fi
echo "Installed. It is in the applications menu as Vitro Backup. Nothing is copied before you say there what and where."
if ! command -v restic > /dev/null; then echo "It needs restic, which encrypts and stores the backups: sudo pacman -S restic"; fi
