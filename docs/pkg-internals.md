# How pkg works

`pkg` is the system's package manager. This page describes its package
and list formats, the records it keeps, and how the system itself is cut
into packages. You need it if you are changing `pkg`, whose source is in
`usr/src/local/pkg`, or the tools that make its packages. To use `pkg`,
read [Installing software with pkg](pkg.md) or its manual page,
`pkg(8)`. [Releases](release.md#the-package-server) explains how to
publish packages.

`pkg` began as the package manager of the A/UX port aux-3-forge (pkg
0.6). The port to the 286 changed its cryptography for a 16-bit machine,
its commands and formats for FreeBSD's, and its server.

## Packages

A package is a tar archive compressed by gzip, named `NAME-VERSION.pkg`.
The package's first file is `+PKG`, which describes the package. The
rest are the package's files, named by their paths from `/`, without the
leading `/`. Each file's tar header carries the file's CRC-32, as 11
octal digits and a NUL, in its last 12 bytes, which the ustar format
leaves unused. `pkg` 0.9 and later record that CRC instead of computing
it, and tar and earlier versions of `pkg` ignore it.

Each line of `+PKG` is a key, a space and a value. Lines starting with
`#` are comments. `tools/pkg-build.py` writes the first six keys in this
table:

| key | |
|---|---|
| `format` | 1, or 2 for a package with a hard link, a `config` line or a `kernel` line, which `pkg` 0.8 first reads, 3 for a package with a `needs` line, which `pkg` 0.21 first reads, or 4 for a package that needs a version of another, which `pkg` 1.1p3 first reads |
| `name` | lower-case letters, digits and `+ - . _`, starting with a letter or digit, at most 64; not ending in `.pkg` |
| `version` | letters, digits and `+ - . _ ~`, at most 64. Versions compare as Debian's do: `1.10` is after `1.9`, and `1.0~rc1` before `1.0` |
| `comment` | one line saying what the package is |
| `abi` | the system the package is for: `2.11BSD:1:i286`. `pkg` refuses any other |
| `flatsize` | the bytes the package's files take |
| `origin` | where the package comes from, shown by `pkg info`. `system/NAME` makes the package one of the system's ([below](#the-system-as-one)) |
| `www`, `maintainer`, `licenses`, `prefix` | shown by `pkg info` |
| `desc` | a line of the description, as many as it has |
| `message` | a line of a message to whoever installs the package, as many as it has. `pkg` 0.18 and later show it |
| `shell` | a program in the package that is a login shell, as a path from `/`, as many as it has |
| `config` | a file of the package that the system may change, its settings, as a path from `/`, as many as it has ([below](#settings-and-the-kernel)) |
| `kernel` | a file of the package that is a kernel ([below](#settings-and-the-kernel)) |
| `needs` | the names of packages that this package needs, each alone or as `name>=version`, with spaces between them, on as many lines as it takes ([below](#packages-that-need-others)) |

`pkg` keeps the keys it does not know in its record of the package, and
shows them nowhere. `pkg` adds each `shell` to `/etc/shells` when it
installs the package, and takes the shell out when it removes the
package. `pkg` refuses to remove a shell, or to upgrade to a version
without the shell, while the shell is someone's login shell.

`pkg` shows a package's message when the package is first installed, after
everything else is installed, and not when it is upgraded. `pkg info`
shows the message again.

A file must be a regular file, a directory, a symbolic link, or another
name for a file before it in the package (a hard link). A path
must not have `.` or `..` in it, or anything in `/var/db/pkg`, or start
with `+`. `pkg` will not install a file where there is one already,
unless an older version of the same package put it there. `pkg` writes
each file under a temporary name in the file's own directory, and
renames the files into place only once the whole package has been read
and checked, so a package that fails leaves nothing behind. In a
directory the install itself made there is nothing to replace, so a
file, a symbolic link or a hard link goes straight to its place, and is
removed with the directory if the package fails. That saves the rename,
which in a directory of hundreds of names costs the kernel three
searches of the directory.

### Packages that need others

A package's `needs` lines name the packages that have to be installed
for it to work. A line can name several, and a package can have several
lines:

```
needs cc clibs
needs include
```

Any installed version of the named package satisfies a need like these.
A package can also need a version of another, or a later one:

```
needs base-runtime>=1.2
```

That is for a package that depends on something in another that is new.
For example, a system from before that version has an `/etc/rc` that does
not start a new daemon.

`install` and `upgrade` add the needed packages that are not installed,
or are too old, to what they will do, then the packages those need, and
say so ([`needed`](../usr/src/local/pkg/main.c)). A needed package that is
new enough is left as it is, even if the repository has a newer one. A
needed package comes from the repository of the package that needs it, or
from the first repository that has it. If no repository has it, or not a
version late enough, `pkg` refuses before it installs anything. Each
package is installed after the packages it needs (`order`). If one of
them is a `base-` package that is too old, the rest of [the
system](#the-system-as-one) is upgraded with it.

An install also checks for itself that every needed package is installed,
and new enough (`lacks` in
[`install.c`](../usr/src/local/pkg/install.c)). So a package
is not installed if one that it needs failed to install, and `pkg add`
refuses a package file whose needs are not installed, unless `-f` is
given. Two packages that need each other can therefore not be installed
without `pkg add -f`.

`delete` refuses a package that an installed package needs, and names
that package. `delete -f` removes it anyway, and `pkg check` then
reports that the other package needs one that is not installed, and says
which `pkg install` command installs it. To find
the packages that need another, `pkg` reads the first lines of each
installed package's record. It keeps no list of them.

`pkg` keeps no mark on a package that came with another, so there is no
`autoremove`. After a delete, `pkg` names the packages that the deleted
ones needed and that no installed package needs now, and says how to
remove them ([`unneeded`](../usr/src/local/pkg/main.c)).

`pkg` 0.20 and earlier refuse a package of format 3, and `pkg` 1.0p1 and
earlier one of format 4, and say to upgrade `pkg`.

### Making one

```sh
python3 tools/pkg-build.py DIR OUTDIR
```

`DIR` holds `+PKG`, with at least `name`, `version` and `comment`, and
the files laid out as they are installed, so `DIR/usr/local/hello`
becomes `/usr/local/hello`. A `+DESC` file in `DIR` is the description.
Files keep their modes and times, and are owned by root. A file with
several names goes in once, with the other names as links to it. A name
in a path may be 63 bytes at most, as on 2.11BSD, and a whole path 255.

The command writes `OUTDIR/NAME-VERSION.pkg`, and writes the same bytes
each time for the same `DIR`. Copy the package to a 286 and install it
with `pkg add`, or put it in a repository.

A package with a server can bring a script that starts it, in
`usr/local/etc/rc.d`, with a name that ends in `.sh`. `/etc/rc` runs the
scripts there as the system starts ([Starting your own
programs](configuring.md#starting-your-own-programs)). The script should
start the server only if a variable in `/etc/rc.conf` is `YES`, and work
if `/etc/rc.conf` doesn't have that variable, because the package can't
add it. `/etc/rc` has done this since `base-runtime` 1.1p3, so the package
also has to say `needs base-runtime>=1.1p3`.
[`uweb.sh`](../usr/src/local/uweb/uweb.sh) is an example.

## The package list

A repository is a directory that holds packages, a list of them called
`index`, and `index.sig`, which signs `index`.
`python3 tools/pkg-repo.py index DIR KEY` writes `index` and `index.sig`
for the packages under `DIR`, and `DIR` can then be copied to the server
as it is. `pkg` 0.19 and later can also use such a directory where it is,
through a `file:///` address, which is how FreeBSD's `pkg` names one. This
is an `index` with one package:

```
pkg-index 2
date 1796490349
hello	1.0	304	36	f96429ac...	All/hello-1.0.pkg	Prints a greeting
```

The first line gives the list's format, which is 2. `pkg` 0.8 and later
read formats 1 and 2. `pkg` 0.7 refuses a list of format 2 ("for a newer
pkg; upgrade pkg") rather than fetch a package it cannot install, because
0.7 fails on any file of 64K or more. The second line is the date the
list was made, in seconds since 1970. `pkg` refuses a list older than
the one it has from the same address, so no one can keep updates from a
machine by sending it an old list. `update -f` takes the older list
anyway.

After those two lines, each line describes one package. It has the
package's name, version, size, `flatsize`, BLAKE2s-256 hash, path in the
repository and comment, separated by tabs. A package that needs others
has an eighth field, the names of those packages with spaces between
them, so `pkg` knows what to add before it fetches anything. The list's
format is still 2, because `pkg` 0.20 and earlier take the eighth
field as part of the comment, and have to read the list to upgrade
themselves.

The eighth field never has a version. `pkg` 0.21 to 1.0p1 take only names
there, and refuse the whole list for anything else, so one such package
would keep every system from upgrading. If a package needs a version of
another, the line after the package's says so, with everything that the
package needs:

```
hello	1.0	304	36	f96429ac...	All/hello-1.0.pkg	Prints a greeting	base-runtime
#needs base-runtime>=1.2
```

Those versions of `pkg` skip a line that starts with `#`. Later versions
skip a `#needs` line that they can't read, so that the line can change
again.

The list names only the
newest version of each package, because `pkg` uses only that one, so the
list grows with the number of packages, not with each new version. Older
versions stay in the repository, unlisted.

`index.sig` has a line for each key that signs the list. The line has
the word `ed25519`, the public key and the signature, in hex, separated
by tabs. What is signed is the BLAKE2s-256 hash of `index`. `pkg` accepts
a list if one of these lines is a good signature by a key `pkg` trusts
for that repository.

`pkg update` saves `index` as it comes, as `lists/NAME.new`, and compares
it with the list it has. A list that has not changed is not checked
again. A changed list is hashed and its signature checked, and then the
changed list replaces the old one.

On a 10 MHz 286, checking a signature takes 4.8 seconds, and BLAKE2s
hashes 21 KB a second. Ed25519 on the 286 works in 16-bit limbs, with the
field multiplication in assembly (`fe.s`), as is BLAKE2s's compression
function (`b2s.s`). SHA-512 runs only inside Ed25519, over 96 bytes. The
CRC-32 of the installed files, which `pkg check` compares, is in assembly
too (`crcblock.s`).

## What pkg keeps

`pkg` keeps these files in `/var/db/pkg`:

- `installed/NAME` is the record of an installed package. It has the
  package's `+PKG` lines, when it was installed and from where, and a
  line for each file and directory it made. A file's line has its mode,
  owner, group, size and CRC-32, which `check -s` compares.
- `lists/NAME` is a repository's list, and `servers` says which server
  each list came from, its key and its date.
- `download` is where packages are fetched to. They are removed once
  installed. A package from a `file:///` repository is not copied here. It
  is checked and installed from where it is, and left there.
- `lock` exists while a `pkg` changes things.
- `dropped` lists the files that an upgrade of the system has kept for
  now ([below](#the-system-as-one)).
- `installing` names the package that `pkg` is installing, and `stopped`
  the installs that were stopped part of the way ([When pkg is
  stopped](#when-pkg-is-stopped)).

## pkg itself

`pkg` is a package too, which holds `/usr/local/pkg` and its manual page.
`tools/pkg-self.py` makes it from the build. In each root the build
makes, the build records `pkg` as installed from main, the project's own
repository (`tools/build/build.sh`), so a system from a release or a card
upgrades `pkg` with `pkg upgrade`. `pkg` upgrades itself before anything
else, then runs the new `pkg` to do the rest.

```sh
python3 tools/pkg-self.py package obj/nbuild/dest DIR   # DIR/pkg-VERSION.pkg
```

## The system's packages

The system's own files are packages too, as FreeBSD's are with
pkgbase. A fix to the system goes out as a new version of the packages
it changes, and `pkg upgrade` installs those new versions.
[`tools/pkg-base.py`](../tools/pkg-base.py) reads a root's proto, the
list of the root's files (`obj/nbuild/root.proto`), divides the files
into packages by its rules, and puts each manual page with its program.
The `base-` packages are the system:

| package | what it has |
|---|---|
| `base-kernel` | The kernel, the programs that load it, and memtest |
| `base-runtime` | init, sh, login, mount, ls and the rest of the core commands, and /etc |
| `base-ufs` | File systems, disks and tapes: fsck, newfs, disklabel, dump, restor and quotas |
| `base-csh` | The C shells: csh and tcsh |
| `base-vi` | The editor vi, with ex |
| `base-zoneinfo` | The time zones, with zic and zdump |
| `base-net` | The network: ifconfig, route, dhclient, ping, netstat, inetd, finger, talk, nslookup |
| `base-telnet` | telnet, and its server |
| `base-ftp` | ftp and tftp, and their servers |
| `base-mail` | sendmail, Mail and the rest of the mail system |
| `base-cron` | cron, which runs commands at set times, crontab and at |
| `base-syslog` | syslogd, the system's log |
| `base-man` | The manual, and man |
| `base-utilities` | sort, find, more, make, tip, top, window and the rest of the commands |
| `base-gzip` | gzip and gunzip, with which pkg unpacks packages |
| `base-sudo` | sudo, which runs a command as root or as another user |

The parts a system can do without are packages of their own. Among them
are the C compiler and `nroff`, most of the daemons that are off as
shipped, and programs for hardware or other systems that few people have.
`install` offers the compiler and `nroff`, and installs them unless it is
told not to. Installing a daemon does
not start it, as on FreeBSD. The release's disk image has every package,
so its system would otherwise run them all. The package's message says how
to turn the daemon on instead (`MESSAGES` in `tools/pkg-base.py`):

| package | what it has |
|---|---|
| `cc` | The C compiler, as, ld, adb, lex, yacc, lint, and the manual's sections 2 and 3 |
| `include` | The headers, in /usr/include |
| `clibs` | The libraries, for each memory model |
| `text` | nroff, troff, tbl, eqn and their macros |
| `dict` | The list of words /usr/dict/words, and look, which searches it |
| `rcmds` | rlogin, rsh, rcp, rdist, rwho and ruptime, and their servers |
| `lp` | The printer spooler: lpr, lpd, lpq, lprm and lpc |
| `acct` | Accounting: accton, sa, ac and lastcomm |
| `tn3270` | tn3270, which logs in to IBM mainframes, and mset |
| `vmstape` | ansitape, vmsprep and vmsbackup, for ANSI and VMS tapes |
| `games` | The games |
| `fortune` | fortune, and its sayings |
| `learn` | learn, and its lessons on the shell, the editors, eqn and C |
| `fortran` | Fortran 77: f77, ratfor, efl, struct and their libraries |
| `pascal` | Pascal: pi, px, pix and pxp |
| `plot` | plot and its filters and libraries for each device, graph and spline |
| `named` | named, the name server |
| `ntp` | ntpd, which sets the clock from other machines |
| `nfs` | mount_nfs, which mounts directories of NFS servers |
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
| `tinyirc` | tinyirc, an IRC client |
| `uweb` | uweb, a web server |
| `unfsd` | unfsd, an NFS server |

Each of these packages has another with its sources, named `src-` and
the name without `base-`, such as `src-runtime` and `src-games`.
`src-pkg` has `pkg`'s sources. `include` has no `src-` package, because
the headers are their own source. The list of words has no source either,
so `src-dict` has only `look`'s.

An optional package may use what is in the `base-` packages and in the
packages it [needs](#packages-that-need-others). Six packages need
others (`NEEDS` in `tools/pkg-base.py`):

| package | needs | because |
|---|---|---|
| `cc` | `include`, `clibs` | `cc` reads the headers, and `ld` reads the libraries |
| `fortran` | `cc` | `f77` runs `cc`, the compiler's passes, `as` and `ld` |
| `writing` | `text` | `refer` prepares a document for `nroff`, and reads `nroff`'s list of common words |
| `games` | `dict` | hangman, boggle and words read `/usr/dict/words` |
| `src-clibs` | `src-kernel` | the C library's system calls are made from the kernel's table of them, `sys/sys/init_sysent.c` |
| `src-nfs` | `src-runtime` | `mount_nfs` is built with a header of `mount`'s |

`learn` needs no package. Only its lessons on C, on `eqn` and on macros
use the compiler or `nroff`, and its message says which package each of
those wants.

Two source packages can be built from without the rest. `src-kernel`
builds the kernel and the boot programs alone. For that it has one
directory of the C library's sources, `lib/libc/i286/crt`, because the
kernel is linked with the long arithmetic routines there. `src-clibs`
builds the C library, with `src-kernel`, which it needs.

The other source packages follow the cut of the programs, not of the
Makefiles, and building from them takes all of the sources, `pkg install
src`. A program that is a single file, such as `bin/mail.c` in
`src-mail`, is built by its directory's Makefile, which is in
`src-runtime` or `src-utilities`. A few programs are built with files
of another package: `telnetd` with `getty`'s, and `make` with a header
of `ar`'s. One directory's programs are in two packages: `ntp`, which
`base-net` has for setting the clock at start-up, is built in
`usr.sbin/ntp` with `ntpd`, so its source is in `src-ntp`.

A `base-` package needs no optional one. For that reason `cpp`, `strip`,
`make` and `m4` are in `base-utilities` and not in `cc`: `calendar` runs
`cpp`, and `install -s` runs `strip`. `col`, `colcrt`, `deroff` and `ul`
are in `base-utilities` too, and not in `text`. NetBSD's sets divide these
programs the same way, except that `strip` is in its compiler set.

`tests/pkg` checks that no program or script names a file that only
another optional package has, unless its own package needs that one. A
script may name what it first tests for, as `/usr/adm/monthly` does with
`ac`.

`pkg install base` installs the system, without the optional packages or
the sources, and `pkg install src` installs the sources. `pkg` stays a
package of its own, which installing the system brings too. No package
has the devices, which `MAKEDEV` makes, or `/var/db/pkg`.

A package's version changes only when its files do. The kernel's date
is the day its sources last changed in git, the programs that stamp a
time take `SOURCE_DATE_EPOCH`, and `strfile` shuffles the fortunes with
a fixed seed. So a fix to `ls` makes a new `base-runtime` and nothing
else.

### The system as one

The `base-` packages are built together, and a program in one can need a
change in another. So when `install` or `upgrade` installs or upgrades a
`base-` package, `pkg` also does the following, in the function
[`unit`](../usr/src/local/pkg/main.c):

- upgrades every other `base-` package that is behind;
- installs the `base-` packages new on that server;
- removes those the server no longer has, last;
- upgrades the `src-` packages installed, and removes those dropped, but
  installs no new ones;
- upgrades the system's optional packages that are installed, such as
  `cc` and `games`, because the same build makes them. It installs no new
  ones and removes none. `pkg` knows them by their `origin`, which is
  `system/NAME`.

`delete` refuses a `base-` package without `-f`. A `base-` package
deleted with `-f` comes back with the next upgrade of the system, because
`pkg` cannot tell the deleted package from a package new on the server.

A file can move from one of the system's packages to another. The
package that now has the file takes it over
([`maytake`](../usr/src/local/pkg/install.c)) if both packages have an
`origin` of `system/NAME` and come from the same server. The old owner's
record drops the file, and a config file that the system had changed
stays as it is. A directory moves only when it is empty.

An upgrade of the system removes nothing until every package of it is
installed. When `pkg` upgrades one of the system's packages, it keeps
the files that the new version no longer has
([`keep_dropped`](../usr/src/local/pkg/install.c)). They stay on the
disk and in the package's record, and `/var/db/pkg/dropped` lists them.
If such a file has moved to another package, that package takes the file
over when it is installed. Once every install has succeeded, `pkg`
removes the listed files that no package took (`remove_dropped`), and
then the list. Before 0.20, `pkg` removed those files as it upgraded
each package. A file that moved was then missing until the second
package was installed, and stayed missing if that install failed.

If one of the system's packages fails to install, `pkg` removes nothing.
The files in the list stay, and so do the packages that the server
dropped. `pkg` says that the upgrade is not finished, and that
`pkg upgrade` finishes it. `pkg upgrade` without names installs what
failed and then does the removals.

The package that failed may be one that is new to the system, or every
installed `base-` package may be up to date by then, so that no job is
for a `base-` package. `pkg upgrade` without names therefore gives `unit`
the server that the installed `base-` packages follow. `unit` then
installs the `base-` packages that are missing and removes the ones the
server dropped, whatever the other jobs are. Before 0.25 it did so only
when a `base-` package had an upgrade, and an upgrade that stopped after
the last of those was never finished.

`pkg upgrade` without names does the same when no `base-` package has an
upgrade, such as when only `src-` packages have changed. `unit` adds
nothing then, but the jobs are still every package that is out of date,
so a source file that moves between two `src-` packages is never
missing.

An upgrade of packages given by name, with no `base-` package among
them, is not an upgrade of the system, and neither is `pkg add`, which
installs one package file. `pkg` cannot know there that another package
will take over a file, so it removes an old version's files at once.

When a part of the system leaves the `base-` packages for an optional
one, as `base-lp` became `lp`, an upgrade removes it from the systems
that have it. To keep the part, install the optional package before the
upgrade. The optional package takes over the files, and the upgrade then
removes only the empty old package. Installing it after the upgrade works
too, but a config file that was changed then gets a `.pkgnew` beside it.

A release's image has the packages of its version installed, so its
`/var/db/pkg/installed` has their records (`pkg-base.py records`). A card
that `tools/card.py` makes has the records too. Their version is that of
the release the build is or follows, as `git describe` names it. For
example, `0.5-12-gabc1234` is twelve commits after v0.5, and comes after
v0.5's fixes and before v0.6. The same diskette that restores a dump
installs the system's packages over the network
([installing](install.md#over-the-network)).

### Settings and the kernel

A system's settings are its own, and an upgrade must not undo them.
`+PKG` names those files in `config` lines. They are every file in
`/etc` but a program, `.profile`, the files in `/root`, `/var`,
`/usr/adm`, `/usr/spool`, `/usr/msgs` and `/usr/preserve`, the `whatis`
files and the games' scores. For each such file, an upgrade:

- replaces the file if it is as the last version installed it;
- leaves the file if it is already the new version's, or if the new
  version has not changed it;
- otherwise leaves the file, writes the new version's beside it as
  `FILE.pkgnew`, and says so, as in `Kept /etc/rc.conf, which has been
  changed; the new one is /etc/rc.conf.pkgnew`. A run that installs
  several packages says these lines again at its end.

`delete` keeps a config file that was changed, and `check` passes over
every config file. When `check` finds another file changed or missing, it
ends with the command that puts the files back, `pkg install -f NAME`. It
leaves out a package that was added from a file, which no repository has
([`checkadvice`](../usr/src/local/pkg/install.c)).

`base-kernel` has the line `kernel /unix`. It makes `pkg` keep the kernel
it replaces as `/unix.old`, as the kernel's Makefile does, and say that
the new kernel runs once the system is started again. `pkg`'s record of
the package has the kernel's size and checksum. If the kernel on the disk
is another, such as one built there, the plan of an upgrade says that it
is not the kernel the package installed, before `pkg` asks whether to go
ahead ([`otherkernels`](../usr/src/local/pkg/install.c)).

When `install` is told to use the install diskette's kernel, `pkg` first
installs `base-kernel` from the server as usual. `install` then keeps
the server's kernel as `/unix.old`, and copies the diskette's `/unix` and
`/boot` over the server's. The two go together, because some changes to
the kernel need a change to `/boot`. `pkg`'s record is still that of the
server's package, so `pkg check` reports `/unix`, and `/boot` if the two
differ. The next version of `base-kernel` replaces both, and its plan says
that `/unix` is not the package's.

## When pkg is stopped

`pkg` can be stopped part of the way through its work: by Ctrl-C, by a
telnet session that drops, by `kill`, or by a reset.

The commands that change things catch the interrupt, hang-up and
terminate signals (`catch_signals` in
[`util.c`](../usr/src/local/pkg/util.c)). While `pkg` installs or
removes a package, a signal only sets a flag (`hold` and `release`).
`pkg` then stops reading the package, undoes the install as it does for
any package that fails, and ends. If the whole package had been read
when the signal came, `pkg` finishes that package first. At any other
time, such as during a download or at the question, a signal ends `pkg`
at once. `pkg` removes the download it was fetching and its lock, and
ends by the same signal, so the shell sees that `pkg` was interrupted.

A reset or `kill -9` gives `pkg` no chance to undo anything. The
temporary files stay, and so do the files that `pkg` wrote straight to
their places. For that case `pkg` writes `/var/db/pkg/installing` before
it makes a package's first file, and removes it when the package is
installed or undone. The file has the package's name and version, the
time, and the number of `pkg`'s process. As the install makes
directories, `pkg` adds a line for each directory that it makes in a
directory that was there before. The next `pkg` that changes things does
this once it has the lock
([`recover`](../usr/src/local/pkg/install.c)):

- It removes what is in `download`, because no other `pkg` is running.
- If `installing` is there, it moves the lines to `/var/db/pkg/stopped`.
- It says which install was stopped, and that installing the package
  again removes what was left.

When that package is installed again, `pkg` finds its name in `stopped`.
In each directory it comes to, `pkg` removes the temporary files that
have the stopped `pkg`'s process number in their names. A file in the
way that belongs to no package is replaced, if the file's inode was
changed at or after the time the stopped install began. An older file is
still refused, because it was there before. The package's lines leave
`stopped` once the package is installed or removed.

The directories that the stopped install made are in no record, because
`pkg` writes a package's record when the install is complete. They are
the directories that `stopped` lists and the directories inside those.
When the package is installed again, the ones it has files in become the
package's ([`claim_left`](../usr/src/local/pkg/install.c)), as if that
install had made them, and removing the package removes them.

A reset also leaves `lock`. The lock holds the number of `pkg`'s
process, and after a restart another process may have that number, which
`pkg` would take for a `pkg` still running. So `/etc/rc` removes the
lock as the system starts.

## On the 286

`pkg` is a large-model program ([memory model](memory-model.md)), because
what `pkg` holds of a package grows with the package, and the system's
packages have hundreds of files. Until a package's files are put in
place, `pkg` keeps about 80 bytes for each file, which are the entry for
the file's record and the number of its temporary file. `pkg` makes the
names again from the entry. The compiler's package had 846 files when
the headers were still in it, and took `pkg`'s memory from 64K to 133K.
No package has that many files now. Records and package lists
are read a line at a time, and records are written a line at a time, so
they may be any size. For each package in the lists, `pkg` keeps the
package's line, about 130 bytes, and an entry of 42 bytes. The entries
are one array, which holds some 1,500 packages. `+PKG` may be 4K at most.
`fe.s`, `b2s.s` and `crcblock.s` take far pointers and return far.
Packages are unpacked by `/usr/local/gunzip`, in a process of its own.
`gunzip` is in `base-gzip`, so every system has it.

Most commands want only a record's first lines, which say what the
package is and where it came from. These are `info`, `version`, and what
`install`, `upgrade` and `delete` look up about the installed packages.
They stop reading a record at its first file's line (`readhead`). The
files' lines are read for `check`, `info -l`, and the package an install
replaces or takes a file from. `which`, and an install that finds a file
in its way, look through the records for that file's line, comparing
lines without making entries of them.

Reading a record is written to be fast. `memchr` finds a line and
`memcpy` copies it, and its numbers are read without `strtol`. A `+PKG`
line `pkg` does not know is added to the end of those `pkg` keeps, not
formatted again with all the lines before it. The table gives the
seconds each command takes on the emulated 286 with the 48 packages of
`tests/netinstall` installed. `pkg` 0.15 spent most of its time making an
entry of every file's line.

| command | `pkg` 0.16 | `pkg` 0.15 |
|---|---|---|
| `pkg info` | 2.5 | 15.8 |
| `pkg version` | 2.3 | 16.3 |
| `pkg which` | 2.6 | 17.5 |

On a 10 MHz 286, `pkg update` takes 5 seconds when the list has changed
and 0.2 when it has not, and installing a small package takes a second.
When the compiler, the headers, the libraries and `nroff` were still
`base-` packages, the system's 20 packages installed over the network in
12 minutes on the emulated 286. Computing the hash is seven tenths of the
time it takes to fetch a package, and gunzip is most of the time it takes
to unpack one. When the compiler's package still had the headers, it
installed in 89 seconds once fetched. With `pkg` 0.12 it took 140
seconds, because each of its 287
hard links was made under a temporary name and renamed, every string
`pkg` formatted was formatted twice, and gunzip took its CRC a byte at a
time.

`pkg check` of all 103 packages of 1.0 takes 190 seconds on the emulated
286. `pkg` 1.0 took 560, because it computed the CRC in C, a byte at a
time.

## The base diskettes

A machine with no network card installs the system from the base
diskettes ([installing](install.md#from-diskettes)). Together they are a
repository, divided so that each part fits on a diskette.
`tools/pkg-diskettes.py` makes them from the `base-` packages, `pkg`,
`mtools` and `text`. The last diskette holds the compiler alone, which is
`cc` with the `include` and `clibs` that `cc` needs. There are 1.44 MB and
1.2 MB images. A diskette holds the same packages in both sizes.

A base diskette is a 2.11BSD file system, which `tools/mkfs.py` writes
with each file's blocks in order, so the system reads them quickly. It
holds `index` and `index.sig`, which cover the packages of all the
diskettes, and its own packages in `All`. The first 1K of a file system
belongs to no file. There, the first sector has the boot block, so that a
machine started from the diskette by mistake says `boot: no /boot`. The
second sector says in a line of text which diskette it is, and how many
diskettes there are without the compiler's, such as
`2.11BSD-286 1.0 base diskette 2 of 4, 3 without the compiler`.

`install` reads that line before it mounts the diskette, because the
kernel mounts any diskette as if it held a file system. If the compiler
is not wanted, `install` does not ask for the last diskette. `install` copies
each diskette's files to `/distrib` on the new disk, sets `pkg`'s server
to `file:///mnt/distrib/`, and installs the packages with `pkg`, so their
signature and hashes are checked as a server's are. Then it removes
`/distrib` and the package list, and the new system's `pkg` uses the
project's server. The disk has to hold the packages and the system
installed from them at the same time. They fit in the 18 MB root that
`partition` insists on.

## Tests

`tests/pkg` builds `pkg` for the host, the machine that builds the
system, and runs it against repositories made by the tools and served on
the host. It makes over 200 checks of every command, the formats, the
signatures and old lists, servers that misbehave, a repository in a
directory (`file:///`), files in the way, login shells, hard links,
config files, kernels, dropping a package from a server's list, an
upgrade of the system in which one package does not arrive, `pkg`
interrupted and killed part of the way through an install, packages
that need others, what `pkg` says after a delete of the packages nothing
needs now, a kernel that is not the package's, and the changed config
files said again at the end. Then
the test makes the system's packages from the build's root and the sources, installs
them all, checks that they give back the root and the sources, file for
file, and upgrades them with a fix. `tests/programs` has `pkg` install,
upgrade, check and remove packages on the 286, a file of 64K among them,
and checks the record of `pkg` itself. It also sends `pkg` a terminate
signal part of the way through a package of 300 files, and checks that
none of them is left, and has `pkg add` refuse a package file that needs
a package that is not installed.

`tests/netinstall` has the system make the install diskette, then boots a
machine with that diskette, a blank disk and an NE2000 on 86Box's
network. The machine installs the system [over the
network](install.md#over-the-network). The packages are made from the
build's root, and the host serves them with a key of the test's own. The
install also fetches a second repository's list, longer than 64K, and
`pkg` must find that list's last package. The disk must have nothing
wrong with it, and must hold what the build's root has, except for
`pkg`'s records. The machine is then started from that disk alone, and
`pkg check -a` must find every file as it was installed. The test
answers no to the compiler and takes `nroff`, and the disk must then have
`nroff` and no compiler, until the test installs the other packages. With
`KERNEL_FROM=diskette` the server has a kernel and a `/boot` that differ
from the install diskette's, and the disk must have the diskette's.

`tests/flinstall` does the same with base diskettes in place of the
network, on a machine with no network card and a 20 MB disk. It puts wrong
and damaged diskettes in the drive first, which `install` must refuse. It
takes the compiler and leaves `nroff` out, and the new system must have
`cc`, `include` and `clibs` and no `nroff`. With `SIZE=1.2` it leaves the
compiler out too, and `install` must not ask for the last diskette. At
the end it adds a package from an MS-DOS diskette.
