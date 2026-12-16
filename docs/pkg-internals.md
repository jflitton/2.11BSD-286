# How pkg works

For anyone changing `pkg` or the tools that make its packages: the
formats, what `pkg` keeps, and the system's packages. Using `pkg` is in
[Installing software with pkg](pkg.md), and publishing packages in
[Releases](release.md#the-package-server). `pkg`'s manual page is
`pkg(8)`; its source is in `usr/src/local/pkg`.

`pkg` began as the package manager of the A/UX port aux-3-forge (pkg
0.6). The port to the 286 changed its cryptography for a 16-bit machine,
its commands and formats for FreeBSD's, and its server.

## Packages

A package is a tar archive compressed by gzip, named `NAME-VERSION.pkg`.
The package's first file is `+PKG`, which describes the package; the
rest are the package's files, by their paths from `/`, without the
leading `/`. Each file's tar header carries the file's CRC-32 in its
last 12 bytes, which ustar leaves unused: 11 octal digits and a NUL.
`pkg` 0.9 records that CRC instead of computing it. tar and earlier
`pkg` ignore it.

`+PKG` is lines of a key, a space and a value. Lines starting with `#`
are comments. `tools/pkg-build.py` writes the first six:

| key | |
|---|---|
| `format` | 1, or 2 for a package with a hard link, a `config` line or a `kernel` line, which `pkg` 0.8 first reads |
| `name` | lower-case letters, digits and `+ - . _`, starting with a letter or digit, at most 64; not ending in `.pkg` |
| `version` | letters, digits and `+ - . _ ~`, at most 64. Versions compare as Debian's do: `1.10` is after `1.9`, and `1.0~rc1` before `1.0` |
| `comment` | one line saying what the package is |
| `abi` | the system the package is for: `2.11BSD:1:i286`. `pkg` refuses any other |
| `flatsize` | the bytes the package's files take |
| `origin` | where the package comes from, shown by `pkg info`. `system/NAME` makes the package one of the system's ([below](#the-system-as-one)) |
| `www`, `maintainer`, `licenses`, `prefix` | shown by `pkg info` |
| `desc` | a line of the description, as many as it has |
| `shell` | a program in the package that is a login shell, as a path from `/`, as many as it has |
| `config` | a file of the package that the system may change, its settings, as a path from `/`, as many as it has ([below](#settings-and-the-kernel)) |
| `kernel` | a file of the package that is a kernel ([below](#settings-and-the-kernel)) |

`pkg` keeps keys it does not know, and shows them nowhere. `pkg` adds
each `shell` to `/etc/shells` when it installs the package, and takes
the shell out when it removes the package. `pkg` refuses to remove a
shell, or to upgrade to a version without the shell, while the shell is
someone's login shell.

A file must be a regular file, a directory, a symbolic link, or another
name for a file before it in the package (a hard link). A path
must not have `.` or `..` in it, or anything in `/var/db/pkg`, or start
with `+`. `pkg` will not install a file where there is one already,
unless an older version of the same package put it there. `pkg` writes
each file under a temporary name in the file's own directory, and
renames the files into place only once the whole package has been read
and checked: a package that fails leaves nothing behind. In a directory
the install itself made there is nothing to replace, so a file, a
symbolic link or a hard link goes straight to its place, and is removed
with the directory if the package fails. A rename in a directory of
hundreds of names costs the kernel three searches of the directory.

### Making one

```sh
tools/pkg-build.py DIR OUTDIR
```

`DIR` holds `+PKG`, with at least `name`, `version` and `comment`, and
the files laid out as they are installed: `DIR/usr/local/hello` becomes
`/usr/local/hello`. A `+DESC` file in `DIR` is the description. Files keep
their modes and times, and are owned by root. A file with several names
goes in once, with the other names as links to it. The output is the same
each time for the same `DIR`. A name in a path may be 63 bytes at most,
as on 2.11BSD, and a whole path 255.

## The package list

A repository is a directory of files: the packages, `index` listing the
packages, and `index.sig` signing `index`.
`tools/pkg-repo.py index DIR KEY` writes `index` and `index.sig`:

```
pkg-index 2
date 1796490349
hello	1.0	304	36	f96429ac...	All/hello-1.0.pkg	Prints a greeting
```

After the first two lines, each line is a package: its name, version,
size, `flatsize`, BLAKE2s-256 hash, path in the repository and comment,
separated by tabs. The list names only the newest version of each
package, because `pkg` uses only that one, so the list grows with the
number of packages, not with each new version. Older versions stay in
the repository, unlisted. The date is when the list was made, in seconds since
1970. The first line says the list's format: 2, which `pkg` 0.8 reads,
as it does 1. `pkg` 0.7 refuses a list of format 2 ("for a newer pkg;
upgrade pkg") rather than fetch a package it cannot install: 0.7
fails on any file of 64K or more. `pkg` refuses a list older than the
one it has from the same address (`update -f` takes the older list), so
no one can keep updates from a machine by sending it an old list.

`index.sig` has a line for each key that signs the list: `ed25519`, the
public key and the signature, in hex, separated by tabs. What is signed
is the BLAKE2s-256 hash of `index`. A list is taken if one line is a
good signature by a key `pkg` trusts for that repository. `pkg update`
saves `index` as it comes, as `lists/NAME.new`, and compares it with the
list it has: a list that has not changed is not checked again. A
changed list is hashed and its signature checked, then the changed list
replaces the old one.

On a 10 MHz 286, checking a signature takes 4.8 seconds, and BLAKE2s
hashes 21 KB a second. Ed25519 on the 286 works in 16-bit limbs, with the
field multiplication in assembly (`fe.s`), as is BLAKE2s's compression
function (`b2s.s`). SHA-512 runs only inside Ed25519, over 96 bytes.

## What pkg keeps

In `/var/db/pkg`:

- `installed/NAME`, a record of each installed package: its `+PKG`
  lines, when it was installed, from where, and a line for each file
  and directory it made. A file's line has its mode, owner, group, size
  and CRC-32, which `check -s` compares.
- `lists/NAME`, each repository's list, and `servers`, which says whose
  lists those are, their key and their date.
- `download`, where packages are fetched to, and removed once
  installed.
- `lock`, while a `pkg` changes things.

## pkg itself

`pkg` is a package too, made from the build by `tools/pkg-self.py`:
`/usr/local/pkg` and its manual page. The build records `pkg` as
installed from main in each root the build makes
(`tools/build/build.sh`), so a system from a release or a card upgrades
`pkg` with `pkg upgrade`. `pkg` upgrades itself before anything else,
then runs the new `pkg` to do the rest.

```sh
tools/pkg-self.py package obj/nbuild/dest DIR   # DIR/pkg-VERSION.pkg
```

## The system's packages

The system's own files are packages too, as FreeBSD's are with
pkgbase. A fix to the system goes out as a new version of the packages
it changes, and `pkg upgrade` installs those new versions.
[`tools/pkg-base.py`](../tools/pkg-base.py) cuts a root's proto
(`obj/nbuild/root.proto`) into packages by its rules, and puts each
manual page with its program. The system is the `base-` packages:

| package | what it has |
|---|---|
| `base-kernel` | The kernel, the programs that load it, and memtest |
| `base-runtime` | init, sh, login, mount, ls and the rest of the core commands, and /etc |
| `base-ufs` | File systems, disks and tapes: fsck, newfs, disklabel, dump, restor and quotas |
| `base-csh` | The C shells: csh and tcsh |
| `base-vi` | The editor vi, with ex |
| `base-zoneinfo` | The time zones, with zic and zdump |
| `base-net` | The network: ifconfig, route, ping, netstat, inetd, finger, talk, nslookup |
| `base-telnet` | telnet, and its server |
| `base-rcmds` | rlogin, rsh, rcp and rdist, and their servers |
| `base-ftp` | ftp and tftp, and their servers |
| `base-mail` | sendmail, Mail and the rest of the mail system |
| `base-lp` | The printer spooler: lpr, lpd, lpq, lprm and lpc |
| `base-cron` | cron, which runs commands at set times, and crontab |
| `base-at` | at, which runs a command once at a set time |
| `base-acct` | Accounting: accton, sa, ac, last and lastcomm |
| `base-syslog` | syslogd, the system's log |
| `base-cc` | The C compiler, as, ld, make, adb, lex, yacc, lint, the headers, and the manual's sections 2 and 3 |
| `base-clibs` | The libraries, for each memory model |
| `base-text` | nroff, troff, tbl, eqn and their macros |
| `base-man` | The manual, and man |
| `base-utilities` | sort, find, more, tip, top, window and the rest of the commands |
| `base-gzip` | gzip and gunzip, with which pkg unpacks packages |
| `base-sudo` | sudo, which runs a command as root or as another user |

The parts a system can do without are packages of their own:

| package | what it has |
|---|---|
| `games` | The games |
| `fortune` | fortune, and its sayings |
| `learn` | learn, and its lessons on the shell, the editors, eqn and C |
| `fortran` | Fortran 77: f77, ratfor, efl, struct and their libraries |
| `pascal` | Pascal: pi, px, pix and pxp |
| `plot` | plot and its filters for each device, graph and spline |
| `named` | named, the name server |
| `ntp` | ntpd, which sets the clock from other machines |
| `uucp` | UUCP: uucp, uux, uucico and the rest |
| `writing` | spell, style, diction, and refer with its bibliographies |
| `jove` | jove, an editor like Emacs |
| `kermit` | kermit, file transfer over a serial line |
| `news` | rn, the news reader, and NNTP |
| `rcs` | RCS, the revision control system |
| `less` | less, the pager |
| `ve` | ve, a screen editor in the manner of vim |
| `mtools` | mtools, for DOS diskettes |
| `zmodem` | rb and sb, XMODEM and YMODEM file transfer, and crc |
| `afio` | afio, an archiver |
| `cxref` | cxref, a C cross-reference |
| `qterm` | qterm, which asks a terminal its type |
| `ddd` | ddd, a double-speed dd |
| `bench` | bench, the system's benchmarks |
| `welcome` | welcome, a banner for logging in |
| `wget` | wget, which fetches files over HTTP and FTP |

The sources are a package for each of these, named `src-` and the name
without `base-`: `src-runtime`, `src-games`. `src-pkg` has `pkg`'s
sources.

`pkg install base` installs the system without the rest or its
sources, and `pkg install src` the sources. `pkg` stays a package of
its own, which installing the system brings too. Left out are the
devices, which `MAKEDEV` makes, and `/var/db/pkg`.

A package's version changes only when its files do. The kernel's date
is the day its sources last changed in git, the programs that stamp a
time take `SOURCE_DATE_EPOCH`, and `strfile` shuffles the fortunes with
a fixed seed. So a fix to `ls` makes a new `base-runtime` and nothing
else.

### The system as one

The `base-` packages are built together, and a program in one can need a
change in another. So when `install` or `upgrade` installs or upgrades a
`base-` package, `pkg` also ([`unit`](../usr/src/local/pkg/main.c)):

- upgrades every other `base-` package that is behind;
- installs the `base-` packages new on that server;
- removes those the server no longer has, last;
- upgrades the `src-` packages installed, and removes those dropped, but
  installs no new ones.

`delete` refuses a `base-` package without `-f`. A `base-` package
deleted with `-f` comes back with the next upgrade of the system: `pkg`
cannot tell the deleted package from a package new on the server.

A file can move from one of the system's packages to another. The
package that now has the file takes it over
([`maytake`](../usr/src/local/pkg/install.c)) if both packages have an
`origin` of `system/NAME` and come from the same server. The old owner's
record drops the file, and a config file that the system had changed
stays as it is. A directory moves only when it is empty.

A release's image has the packages of its version installed: its
`/var/db/pkg/installed` has their records (`pkg-base.py records`). So
does a card that `tools/card.py` makes, with the version of the release
the build is or follows, as `git describe` names it: `0.5-12-gabc1234`,
twelve commits after v0.5, comes after v0.5's fixes and before v0.6. The
same diskette that restores a dump installs the system's packages over
the network ([installing](install.md#over-the-network)).

### Settings and the kernel

A system's settings are its own, and an upgrade must not undo them.
`+PKG` names those files in `config` lines: in `/etc` every file but a
program, and `.profile`, `/root`, `/var`, `/usr/adm`, `/usr/spool`,
`/usr/msgs`, `/usr/preserve`, the `whatis` files and the games'
scores. For each such file, an upgrade:

- replaces the file if it is as the last version installed it;
- leaves the file if it is already the new version's, or if the new
  version has not changed it;
- otherwise leaves the file, and writes the new version's beside it as
  `FILE.pkgnew`, saying so: `/etc/rc.conf was changed here, so it is
  kept: the package's new one is /etc/rc.conf.pkgnew`.

`delete` keeps a config file that was changed, and `check` passes over
every config file.

`base-kernel`'s `kernel /unix` line makes `pkg` keep the kernel it
replaces as `/unix.old`, as the kernel's Makefile does, and say that
the new kernel runs once the system is started again.

## On the 286

`pkg` is a large-model program ([memory model](memory-model.md)): what
`pkg` holds of a package grows with the package, and the system's
packages have hundreds of files. Until a package's files are put in
place, `pkg` keeps, for each file, the entry for the file's record and
the number of its temporary file, about 80 bytes; the names are made
again from the entry. `base-cc`, the largest with 846 files, takes
`pkg`'s memory from 64K to 133K. A record is read and written a line at
a time, so a record may be any size, and so may a package list, read a
line at a time. `pkg` keeps each package's line from the lists, about
130 bytes, and an entry of 42 bytes for that package; the entries are
one array, which holds some 1,500 packages. `+PKG` may be 4K. `fe.s`
and `b2s.s` take far pointers and return far. Packages are unpacked by
`/usr/local/gunzip`, in a process of its own. `gunzip` is in
`base-gzip`, so every system has it.

Most commands want only a record's first lines, which say what the
package is and where it came from: `info`, `version`, and what
`install`, `upgrade` and `delete` look up about what is installed. These
commands stop reading a record at its first file's line (`readhead`).
The files' lines are read for `check`, `info -l`, and the package an
install replaces or takes a file from. `which`, and an install that
finds a file in its way, look through the records for that file's line,
comparing lines without making entries of them. A line is found by
`memchr` and copied by `memcpy`, its numbers are read without `strtol`,
and the `+PKG` lines `pkg` does not know are added to the end of what
`pkg` keeps of them, not formatted again with all the lines before them.
With the 48 packages of `tests/netinstall` installed, `pkg info` takes
2.5 seconds on the emulated 286, `pkg version` 2.3 and `pkg which` 2.6;
`pkg` 0.15 took 15.8, 16.3 and 17.5, most of it making an entry of every
file's line.

On a 10 MHz 286, `pkg update` takes 5 seconds when the list has changed
and 0.2 when it has not, and installing a small package a second. The
system's 23 packages install over the network in 12 minutes on the
emulated 286. Seven tenths of fetching a package is its hash, and most
of unpacking one is gunzip. Once fetched, `base-cc` installs in 89
seconds. With `pkg` 0.12 `base-cc` took 140: each of its 287 hard links
was made under a temporary name and renamed, every string `pkg`
formatted was formatted twice, and gunzip took its CRC a byte at a time.

## Tests

`tests/pkg` builds `pkg` for the host, and runs it against repositories
made by the tools and served on the host: over 180 checks of every
command, the formats, the signatures and old lists, servers that
misbehave, files in the way, login shells, hard links, config files and
kernels. Then the test makes the system's packages from the build's
root and the sources, installs them all, checks that they give back the
root and the sources, file for file, and upgrades them with a fix.
`tests/programs` has `pkg` install, upgrade, check and remove packages
on the 286, a file of 64K among them, and checks the record of `pkg`
itself.

`tests/netinstall` has the system make the install diskette. A machine
with that diskette, a blank disk and an NE2000 on 86Box's network is
booted, and installs [over the network](install.md#over-the-network),
from the system's packages made from the build's root and served from
the host with a key of the test's own. The install also fetches a second
repository's list, longer than 64K, and `pkg` must find that list's last
package. The disk must have nothing wrong with it, and must hold what
the build's root has, except for `pkg`'s records. Started from that disk
alone, `pkg check -a` must find every file as it was installed.
