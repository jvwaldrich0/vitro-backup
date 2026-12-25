<div align="center">

<img src="data/icon.svg" alt="" width="96">

# Vitro Backup

**Encrypted backups that make themselves, and an easy way to get every file back. For KDE Plasma 6, in dark and light glass.**

![KDE Plasma 6](https://img.shields.io/badge/KDE_Plasma-6-1D99F3?logo=kde&logoColor=white)
![Qt 6](https://img.shields.io/badge/Qt-6-41CD52?logo=qt&logoColor=white)
![restic](https://img.shields.io/badge/restic-0.20-4B8BBE)
[![GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-green)](LICENSE)

<img src="docs/dark.webp" alt="The overview: your files are safe, a chart of the last thirty days, and what comes next, in dark glass" width="860">
<img src="docs/light.webp" alt="A folder as it was in the backup of today, with two things chosen to be restored, in light glass" width="860">

</div>

Made to sit next to [Vitro](https://github.com/jvwaldrich0/vitro). It works with any Plasma theme, and follows your colors and accent. The person and the files in the pictures are invented.

- **[Restoring](#restoring) comes first**: look into any day, find a file in all of them, and get back one file, a folder or everything. Nothing that is there now is lost by it.
- **By itself**, also with the window closed: each hour, day or week. It waits for the disk and for the power cable, and makes up for the time that the computer was off.
- **Always encrypted**, before anything leaves your home folder.
- **[Honest](#what-it-doesnt-hide)**: a backup that couldn't read all of your files isn't called complete.
- **Checked each week**, by reading a part of the data again.
- **Yours without this app too**: the backups are an ordinary repository of [restic](https://restic.net), and [three commands](#without-this-app) open it.

## The first time

1. **What**: your home folder, with the size of each folder. Caches, the trash, Flatpak programs and disks of virtual machines are left out, and the window says so and how big they are. You can change each of them, and leave out more.
2. **Where**: a disk, a folder, or another computer by SFTP. A disk is known by its number, not by its name or place, so nothing is ever written into the empty folder where it should be. It warns when the backups would be on the same disk as your files, and refuses a place inside of them.
3. **When**, and how long old backups stay.
4. **The password**. The app makes one, and the wallet of your computer keeps it (KWallet, GNOME Keyring, or another one that speaks Secret Service).

> **Without the password the backups are lost.** Nobody can open them, not even who made this app. On the day when you need them, the wallet may be gone together with the computer. So the first backup only starts after you have printed the recovery sheet, saved it or written the password down, and typed a part of it from there.

## Restoring

Choose a day, go through the folders as they were then, or search for a name in all backups. What was deleted or changed since then is marked.

| | |
|---|---|
| **Beside what is there** | The usual way. When the name is taken, the one from the backup gets the date in its name. |
| **In another folder** | Nothing is replaced there either. |
| **Only what is missing** | What was deleted comes back to its place, and what is there stays. |
| **In the place of what is there** | You see first what would be replaced, and what was there is kept beside it. |

The full path that it goes into is shown before anything is written, and so is the one of the backups when you choose their place.

Files come back with their content, permissions, times, links, holes, extended attributes and access lists. If a part of a backup is damaged, you get all that can still be read. Files that aren't whole say so in their name, and never replace a good one.

**On a new computer** install restic and Vitro Backup, choose *Restore from backups that exist*, then the place and the password from the recovery sheet.

**Try it once with one file.** Only that shows that a backup is good, and the app reminds you until you did.

## What it doesn't hide

- Files that can't be read are listed, and the backup is called incomplete until they can be, or you leave them out.
- Files that changed while they were copied are listed too, and databases that a program was using, as their copy may not open. File systems like ext4 can't be frozen for a backup.
- When the last good backup gets too old, there is one notice. When one fails, there is one notice, not one each hour.
- When a backup is suddenly less than half as big as the one before, no old one is deleted until you say that this is right.
- Old backups only go after a complete new one, by the rules you see, and you can look at which ones would go. The last good one never does.
- `/etc` is copied as far as you may read it, together with the lists of your packages, Flatpak programs and services. Files of it that only root can read are missing, and nothing of the system is restored by itself.

## When something goes wrong

A backup can be cut off at any moment: the disk is pulled out, it is full, the session ends, the power goes. What was finished before stays good, and the next run goes on from there. A lock that a crash of this computer left is taken away, but never one that somebody else may hold.

If the weekly check finds damage, *Repair* stores again what is still on your computer, and says what can't be made anew.

## Without this app

```sh
restic -r "/run/media/ana/Backup disk/vitro-backup" snapshots
restic -r "/run/media/ana/Backup disk/vitro-backup" ls latest
restic -r "/run/media/ana/Backup disk/vitro-backup" restore latest --target ~/restored
```

restic asks for the password of the recovery sheet. For another computer it is `-r sftp://ana@nas:22//backups/vitro-backup`, with two slashes before the path. When the disk was empty, the backups are at its top, without the folder `vitro-backup`. The recovery sheet has these lines with your own place.

## Why restic

It encrypts always, finds and repairs damage, speaks SFTP to any server without a program there, and is one program that has been in use for ten years. Borg is as good, but needs itself on the other computer. What the app adds is the rest: the way to set it up, the wallet and the sheet, when it runs and when it waits, what couldn't be copied, what would go, comparing with today, and restoring without replacing.

The password goes to restic through a pipe, never as an argument, in its environment, in a file or in a log. The programs leave no memory dumps when they crash. restic gets the opened folder of the backups, not its name, and while it restores, the kernel lets it write only into one new folder, so foreign backups can't reach anything else. Nothing here runs as root.

## How fast, how light

584 MB in 6,004 files, in memory, on the same computer:

| | Vitro Backup | restic alone |
|---|---|---|
| The first backup | 7.5 s | 1.4 s |
| Nothing new | 4.1 s | 0.7 s |
| Restoring all of it | 1.7 s | 1.2 s |
| Room on the disk | 574 MB | 574 MB |

It is slower on purpose: it works at the lowest priority, looks at what changed meanwhile, and checks. The window opens in 0.13 s and takes 51 MB, the service 5 MB, and neither uses the processor at rest.

## Not here

Cloud services (restic knows some of them, so its commands can be used), several plans at once, whole disks or a system that starts, files of root and of other people, owners other than you (only root can give files away), mounting a backup as a folder, limits for the network speed, and systems without systemd.

## Install

You need Qt 6.9 or later, KWindowSystem 6, libsecret, restic, CMake and a C++20 compiler. On Arch Linux:

```sh
sudo pacman -S --needed base-devel git cmake qt6-declarative qt6-svg qt6-tools kwindowsystem libsecret restic
git clone https://github.com/jvwaldrich0/vitro-backup
cd vitro-backup
./install.sh
```

It installs for your user only, in `~/.local`. Nothing is copied before you say what and where. `./install.sh --remove` takes it out and leaves the backups, the settings and the password in the wallet.

```sh
vitro-backup                                 # the window
vitro-backup --restore                       # to get something back
systemctl --user list-timers vitro-backup    # when it looks next
journalctl --user -u vitro-backup            # what the service said
```

While it works, [Dynamic Island](https://github.com/jvwaldrich0/dynamic-island) shows it on the pill, and an addon has the date of the last backup. It isn't needed.

## Keyboard

| Keys | |
|---|---|
| `Ctrl+1`, `Ctrl+2`, `Ctrl+,` | Overview, restore, settings |
| `Ctrl+B` | Back up now |
| `Ctrl+F` | Find a file in all backups |
| Arrows, `Enter`, `Backspace` | Go through a folder, into one, up again |
| `Space` | Choose a file |
| `Tab` | Go through a page |
| `Escape` | Close, back |

## Status

Early, and developed on one machine: Arch Linux, Plasma 6.7, Qt 6.12, restic 0.20. It hasn't kept anybody's real files yet, so keep the backups you have until you restored from this one.

- **Restoring is what the tests are about.** Each compares every byte, permission, time, link, hole, attribute and name with what was there, also with names that have line breaks, broken letters or 255 bytes, and with only the backups and the password on an empty computer.
- The service or restic was killed at 100 random moments, 97 of them in the middle of a backup. Each time the next run went on, every byte of the backups was good, and each backup was restored and compared.
- In a virtual machine with the real systemd: the disk pulled out while it was written to, a full disk, suspend, the session ended, the power cut, the clock set back a year, and four days turned off.
- Damaged and missing files in the backups, and hostile backups made by hand, with links, `..`, absolute paths and device files. Nothing was written outside of the chosen folder.
- SFTP with a real server on the same computer, that was killed in the middle and later had another key. KWallet and GNOME Keyring, open, closed and missing.
- The important protections were also taken out one at a time, to see that the tests notice: 27 of 33 do. The other six have a second check beside them, or can't be seen from a test.
- Not tried: a real external disk or NAS, a slow or huge backup, real mobile internet, a real printer, a screen reader.

The interface is in English, Portuguese and Spanish; the languages are in `i18n/`. To run the tests: `cmake --build build --target tst_rules tst_restore tst_hostile tst_service tst_window && ctest --test-dir build`. They work in temporary folders, on a bus of their own, and skip what needs restic when it isn't there.

## License

[GPL-3.0-or-later](LICENSE). See [AUTHORS](AUTHORS).
