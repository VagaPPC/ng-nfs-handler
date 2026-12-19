# NG-nfs-handler

NFSv3 client filesystem handler for AmigaOS, MorphOS and AROS 68k. It mounts NFS exports (e.g. from
a Linux server) as a normal AmigaDOS volume: put `nfs-handler` in `L:`, mount
it with a mountlist, unmount it with `NFSDismount` (AmigaOS 3.x, MorphOS) or
`C:Dismount` (AmigaOS 4.1).

**Status: 1.2.5.** Works on AmigaOS 3.x (68020+), AmigaOS 4.1, MorphOS and AROS
68k / ApolloOS (with the AmigaOS 3.x binary).
Verified on a Vampire V4 with Roadshow, in Amiberry, on an
AmigaOne X5000 (AmigaOS 4.1 FE, clib4), on a Mac mini G4 (MorphOS 3.21) and
on ApolloOS (AROS 68k) on a Vampire V4. A native port to AROS i386 is planned.

## Features

- NFSv3 over TCP, based on [libnfs](https://github.com/sahlberg/libnfs) 8.1.0
  (vendored, unmodified)
- read/write: files, directories, rename, delete, protection, dates, links
- Amiga protection bits (HSPA), comments and dates kept in `.uaem` and
  `_UAEFSDB.___` files, compatible with WinUAE, FS-UAE, Amiberry and E-UAE
- time zone with daylight saving time per date (POSIX `TZ`, or the system's)
- case-insensitive names (optional), Latin-1 ⇄ UTF-8 name conversion with
  reversible `%XX` escapes
- DOS notification (StartNotify) by polling
- lazy mount and automatic reconnection after a server restart
- clean unmount (`NFSDismount` on OS3, `C:Dismount` on OS4, also with files
  or locks still open), self-termination after `Assign ... DISMOUNT`
- AmigaOS 4.1 and MorphOS: 64-bit packets (files larger than 4 GB)
- AmigaOS 4.1: options also as tooltypes in the icon of the mountlist
- NFSPrefs: one 68k MUI program for all systems to create, mount and
  unmount volumes, with NFS server search (broadcast to the portmapper)
  and export list
- OS3 and MorphOS: no startup code and no libnix inside the handler (own mini
  libc on an exec memory pool); OS4: clib4

User documentation: [doc/nfs-handler.txt](doc/nfs-handler.txt) (English),
[doc/nfs-handler.it.txt](doc/nfs-handler.it.txt) (Italiano).

## Changelog

### 1.2.5

- AmigaOS 4.1: `ls -l` (and other programs that open locale.library or
  timezone.library) no longer freezes access to all disks
- `cd ..` no longer climbs a directory: `.` and `..` give "object not
  found" as on FFS; `%2F` and `%00` in names are refused
- timeouts no longer misfire when the system clock is changed
- Amiga metadata are left untouched if they cannot be read (low memory),
  instead of being rewritten without comment and H/S/P/A bits
- documented: on AmigaOS 3.x and MorphOS names longer than 106 characters
  are shown truncated
- NFSPrefs 0.6: the About window shows the package version
- archive `nfs-handler_<version>.lha` with drawer `nfs-handler/` and script
  `Install-nfs-handler` (was `NG-nfs-handler`), as Easy2Install expects

Earlier versions: see [dist/nfs-handler.readme](dist/nfs-handler.readme).

## Building

Cross-compiled on Linux. AmigaOS 3.x: [bebbo's amiga-gcc](https://github.com/bebbo/amiga-gcc)
(m68k-amigaos-gcc 6.5), set `M68K_PREFIX` if it is not in the default location.
AmigaOS 4.1: adtools ppc-amigaos-gcc with the clib4 SDK, set `OS4_SDK` if needed.
MorphOS: ppc-morphos-gcc built from [AmigaPorts](https://github.com/AmigaPorts/ppc-morphos-gcc)
with the official SDK, set `MOS_PREFIX` if needed.
The default toolchain paths come from `$(AMIGA_CROSS)/env.mk`.

    make                       # build/os3/: nfs-handler, NFSDismount, nfsls, NotifyTest, NFSPrefs
    make PLATFORM=os4 handler  # build/os4/nfs-handler
    make PLATFORM=mos handler  # build/mos/nfs-handler
    make dist                  # build/nfs-handler_<version>.lha: OS3, OS4, MorphOS binaries, docs, sources

### Building on the Amiga

`Makefile.amiga` builds natively with GNU make and the Unix environment of
each SDK (sh, mkdir, rm, cp, cat): bebbo's gcc on AmigaOS 3.x, the
AmigaOS 4.1 SDK with clib4, the official MorphOS SDK. The platform is
detected with `uname`, or given with `PLATFORM=`.

    make -f Makefile.amiga                  # os3: nfs-handler, NFSPrefs, nfsls, NFSDismount, NotifyTest, pktlog-handler
    make -f Makefile.amiga PLATFORM=os4     # build/os4/nfs-handler (OS4_SDK=SDK: by default)
    make -f Makefile.amiga PLATFORM=mos     # build/mos/nfs-handler

NFSPrefs and the tools are 68k programs (they also run on OS4 and MorphOS)
and are built only with the 68k gcc. On AmigaOS 4.1 gcc must know
`-mcrt=clib4` (adtools gcc 11 or later); older SDK compilers stop with
"Invalid C runtime library". Options: `CC=` (default `gcc`),
`LIBDIRS="-L..."` if gcc does not find libamiga/libnix, `BUILD_NUM=` and
`BUILD_DATE=` for the version string. The release archive (`make dist`) is
made on Linux only.

## Layout

| Path | Content |
|------|---------|
| `src/dos/` | the handler: DOS packet loop, locks, files, notify, reconnection |
| `src/platform/` | per-system layer: startup, libc, timer, DosList (`os3/`, `os4/`, `mos/`) |
| `src/net/` | `config.h` and `aros_compat.h`: libnfs on bsdsocket.library (poll, getaddrinfo, fcntl, readv/writev) |
| `src/libc/` | minimal libc used by the handler |
| `src/prefs/` | NFSPrefs: MUI interface (`nfsprefs.c`), mountlists and commands (`core.c`), exports and server search with libnfs (`exports.c`) |
| `libnfs/` | libnfs 8.1.0, unmodified (see `libnfs/VENDOR.txt`) |
| `tools/` | `NFSDismount`, `nfsls`, `NotifyTest`, `bin2h` (xxd -i for native builds), `pktlog-handler` (packet logger used to study DOS behaviour), `nfsprefs_icon.py` (icon of NFSPrefs) |
| `test/` | AmigaDOS test scripts and mountlists |
| `dist/` | release files: Aminet readme, Installer script with icon, `OS3/`, `OS4/` and `MOS/` example mountlists with icons |

## License

GNU Lesser General Public License 2.1 (see `COPYING`). libnfs is LGPL 2.1 /
BSD (see `libnfs/COPYING`); clib4 (OS4) is BSD 3-Clause.

Copyright (C) 2026 VagaPPC (Benedetto Lorello)
