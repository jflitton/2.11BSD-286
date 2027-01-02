# How the build works

The system is built by the Makefiles that 2.11BSD is distributed with,
called upstream's Makefiles here. This page explains how they were
changed for the 286, what they build besides programs, and how the same
Makefiles run on the host, the Linux or macOS machine that builds the
system. Read it before you change a Makefile or the build itself. To run
a build, see [Building and testing](building-and-testing.md) or
[Building on the 286](building-on-the-286.md).

## The Makefiles

Upstream's Makefiles build the compiler, the libraries, the programs,
the files that are not programs, and the manual. `make build` in
`usr/src/Makefile` runs the Makefiles of the directories that
`usr/src/Makefile` names, such as `usr/src/lib/Makefile`,
`usr/src/lib/libc/Makefile`, `usr/src/usr.lib/Makefile`,
`usr/src/bin/Makefile`, `usr/src/bin/sh/Makefile`,
`usr/src/share/Makefile` and `usr/src/man/Makefile`. They are 2.11BSD's
Makefiles, changed where the 286 differs from the PDP-11
([below](#upstreams-makefiles)). The Makefiles are the same in the
repository and on the system, so a change made to one in the repository
is a change to the system's sources.

The kernel and the programs that load it are also built by Makefiles.
The kernel's Makefile is the one `config` writes in `sys/PC` from the
machine's configuration file, `sys/conf/PC`, as 2.11BSD writes a
kernel's Makefile in a directory of `/sys` ([configuring the
kernel](building-and-testing.md#configuring-the-kernel)). The Makefile for
`/boot` and the boot blocks is the one in `sys/i286stand`, modelled on
the one in `pdpstand`. Beside each Makefile is a `GNUmakefile` for the
host build, which GNU make reads first.

`config` is needed only when `sys/conf/PC` has changed, because `sys/PC`
already holds what `config` writes from that file:

- a header for each device count;
- `param.c`, from `conf/param.c`;
- the Makefile, which has the options and then `conf/Make.nsunix`;
- `Make.sys`, `Make.net`, `Make.i286`, `Make.i286at` and `Make.i286net`,
  one for each source directory's objects;
- the `GNUmakefile`, which is a copy of `conf/Make.host`.

The `GNUmakefile` builds the kernel in a directory of the same name in
`obj`, which is `obj/nPC` when the system's own tools build the kernel
and `obj/PC` when the cross compiler does. The `GNUmakefile` first runs
`config` again in that directory, and stops if the output differs from
what `sys/PC` holds, since a difference means `config` must be run. The
PDP-11's files in `conf` are upstream's, and `config` refuses a PDP-11
configuration file. Once `make depend` has recorded which headers each
of the kernel's object files uses, the objects are rebuilt when a header
changes, as upstream's are.

The C library's system call stubs are generated as the library is built.
`mkstubs` (`sys/mkstubs.c`) reads the list of calls in
`lib/libc/i286/sys/syscalls.tab`, beside its own source, and writes an
assembly file for each call in each model, and for profiling. The host
build and the system's own build both compile and run `mkstubs`, and
`mkstubs` makes sure each stub agrees with the kernel's table of system
calls.

## Upstream's Makefiles

A program's Makefile is the one 2.11BSD has for it, and builds the
program the way 2.11BSD does:

- `yacc` and `lex` generate the parsers and scanners.
- A program of `awk`'s own generates `awk`'s table.
- `xstr` extracts the strings of `csh`, `make`, `fsck`, `yacc`, `Mail`,
  `sendmail` and others.
- The messages of `ex` and `tcsh` are extracted first, into
  `/usr/share/misc/exstrings` by `mkstr` and into `/etc/tcsh6.00strgs`
  by `tcsh`'s own `mkprstr`.
- The manual page is built with the program.

The host build runs the same Makefiles, with `xstr`, `mkstr` and
`mkprstr` compiled for the host (`tools/build/commands.sh`). The host
build gives each file installed in the root the same place, mode, owner,
group and other names that upstream installs it with. A file is owned by
root, with its directory's group, unless its Makefile says otherwise.

The Makefiles were changed for the 286 in these ways:

- A program too large for the small model, which has one segment of code
  and one of data, has its model, `-mm` or `-ml`, in its Makefile, where
  the PDP-11 used overlays (`ld -Z`). The medium-model programs are
  listed in [porting a program](porting.md#building). `make`, `window`,
  `c2l`, `gzip`, `pkg`, `wget`, `sudo` and `visudo` use the large model.
- A program that needs a stack larger than the default 8K has `-stack N`
  in its Makefile. These programs are `make`, `ftp`, `ftpd`, `rshd`,
  `rexecd`, `tcpd` and the other programs in its directory, `Mail`,
  `sendmail`, `syslogd`, `px`, `refer`, `sortbib`, `afio`, `mtools`,
  `csh`, `tcsh`, `cp`, `tar`, `rcp`, `exrecover`, `inetd`, `named`,
  `lpd`, `uux`, `uuxqt`, `uucico`, `nntpd`, `nntpxmit`, `jove`,
  `sysctl`, `rdist`, `window`, `wget`, `sudo` and `visudo`. `spell` and
  `dprog` have a smaller stack, to leave room for their data.
- `bin/as` and `bin/ld` build the 286 assembler and linker, whose
  sources are in `i286` in those directories. `timed`'s checksum is
  `i286/cksum.c`, with the compiler's output used unchanged.
- `lib/ccom` builds the compiler's 286 second pass from `i286`, where
  the PDP-11 second pass was built with its code tables (`optable`,
  through `cvopt`). `lib/c2` builds the 286 optimizer, `c2`, from `i286`
  for the small model, and for the large model as `c2l`, with its
  objects in `l`. `lib/cpp` builds a `cpp` that keeps its data in memory
  and in segments, not in a file through `libvmf`. `lib`'s list of
  directories does not include `libkern`, the PDP-11 kernel's library,
  so `make build` does not build it.
- A directory's list of programs leaves out the programs the port does
  not have, which are the PDP-11 debugger and the tape format programs.
  `usr/src/local`'s Makefile adds `PORT`, a list of the port's own
  programs: `adduser`, `bench`, `gzip`, `pkg`, `sudo`, `tinyirc`, `unfsd`,
  `uweb`, `ve` and `wget`.
  That Makefile's list of upstream's programs, `UPSTREAM`, leaves out
  `mkovmake`, which is for the PDP-11's overlays. `man`'s lists have the
  pages for what the port has.
- The Fortran libraries, `libF77`, `libI77` and `libU77`, are built for
  the small model only, with no profiled library. Their objects are not
  joined with `ld -x -r`, which the port does not have.
- `as(1)`, `ld(1)` and `a.out(5)` are the 286 versions, in
  `bin/as/i286` and `bin/ld/i286`. The Makefiles in `bin/as` and
  `bin/ld` install them; `a.out(5)` is installed with `ld`, as `ar(5)`
  is with `ar`. The lists in `man1` and `man5` leave out upstream's
  versions.
- `-i`, `-n` and `-z`, the PDP-11 options for separate instruction and
  data spaces, are left in place, because the system's `ld` accepts them
  and does nothing.

A library is built for each of the 286's three models, where upstream
built each library a second time for profiling. Each file is compiled
three times. The medium model's object goes in `m` and the large
model's in `l`, where upstream's profiled object went in `profiled`.
Each model has its own library, installed where `cc` looks when it
links a program of that model (`/lib`, `/lib/m`, `/lib/l`; `/usr/lib`,
`/usr/lib/m`, `/usr/lib/l`). The C library is also built for profiling,
as upstream's is. Each of its C files is compiled a fourth time, with
`cc -p`, into `profiled`, to make `/usr/lib/libc_p.a`. That library is
for the small model ([profiling](debugging.md#profiling)).

The libraries' Makefiles have these other changes:

- The PDP-11 build ran `ld -x -r` on each object to remove its local
  symbols. The 286 build does not, because the 286 `ld` makes only
  programs. `libdbm` and `liberrlst`, which upstream makes with `ld -r`,
  are each an `ar` library with a `ranlib` table, which the 286 `ld`
  searches.
- The C library's machine-dependent directory is `i286`. Its Makefiles
  are modelled on `pdp`'s, in `crt`, `csu`, `gen`, `net` and `sys`,
  where `sys` has the stubs. `gen` has in C what the PDP-11 has in
  assembly, as its Makefile says to do on machines other than the
  PDP-11. `compat-sys5` has `strchr` and `strrchr`, which on the PDP-11
  are aliases in `index`'s assembly. The large model's `malloc` is
  `i286/gen/lmalloc.c`, which gets segments from the system, where
  `malloc.c` moves the break, the end of the program's data segment.
- The profiling monitor is two files, `mon.o` and `mcount.o`, in
  `libc.a` and `libc_p.a`. The 286 `mcount` is a separate assembly
  file, where upstream's was appended to `mon.c`'s. `mcrt0.o`, the
  start-up code of a profiled program, is `crt0.s` assembled with only
  `MCRT0` defined, where upstream joined `mcrt0.o` to `mon.o` with
  `ld -r`. The stubs in `libc_p.a` count their calls (`mkstubs -p`). The
  rest of `libc_p.a`'s assembly is the small model's.
- There is no `fakcu.o`, which has an empty `_cleanup` for a program
  that does not use `stdio`. `fakcu.o` works only if the library's
  objects are in the right order. The 286 `ld` once linked `fakcu.o`'s
  `_cleanup` in place of `stdio`'s, and the program did not flush its
  output at exit.
- There is no `fpfcom.o`, which is a `printf` without floating point.
  `fpfcom.o` would be linked unless the compiler marked each program
  that uses floating point, and the 286 compiler marks none.
- `usr.lib` builds the libraries the programs are linked with, except
  `libwrap`, which belongs to `tcpd`. `tcpd`'s Makefile builds `libwrap`
  and does not install it.

The host build makes the C library with the same Makefile, including
`lorder *.o | tsort` and two `ar ma` commands. The host build uses
`tools/lorder.py`, which prints what the system's `lorder` prints, and
the tree's `tsort` compiled for the host.

`hack` does not start without the files that its `READ_ME` says the game
reads and writes in its directory. `hack`'s install step puts them there:
`data`, `help`, `hh` and `rumors`, an empty `record` and `perm`, and
`save`.

The sources test for `unix` and `BSD2_11`, and the Makefiles do not
define them. `/lib/cpp` defines both, as upstream's does on the PDP-11.

## What is not a program

`share`'s Makefiles install the system's files that are neither
programs nor manual pages, and build some of them:

- They build `termcap` from `termcap.src`, with `ex` and `reorder`.
  `/etc/termcap` is another name for that file.
- They install the `mdoc` macros and the `-me` macros, with their
  comments removed by `sed`.
- They copy `learn`'s lessons with `tar`, and build with `cc` the two
  object files that its C lessons link with.
- They build the time zone files with the `zic` that `share/zoneinfo`'s
  Makefile builds, along with `zdump`.

`man`'s Makefiles format each page in `man1` to `man8` with `manroff`
(`nroff -man -h`), putting `eqn(1)` through `eqn` first. They install
the pages with links for their other names, and build `/usr/man/whatis`
from every page in `/usr/man` with `makewhatis.sed` and `sort -u`. `man`
is built last, as in upstream's Makefile in `/usr/src`, after the
programs, whose Makefiles install their own pages.

The programs' own Makefiles build the rest:

- `/etc/syserrlst`, which `mkerrlst`'s install step writes;
- spell's word lists;
- the tables in `/usr/share/term`;
- the games' data files;
- the message files of `ex` and `tcsh`;
- `refer`'s index of `/usr/dict/papers`, which its install step builds
  by running its `runinv`, with `mkey` and `inv`.

The host build makes some of these with host programs or Python
scripts that produce the same output, byte for byte:
`tools/runinv.py`, `tools/mkerrlst.py`, `tools/mktermcap.py`, and the
system's `zic` and `eqn` compiled for the host. `eqn` keeps a pointer in
the values that `yacc`'s parser passes around, so on the host those
values are a long (`usr.bin/eqn/e.h`).

`etc`'s Makefile makes the password database, the aliases database and
`fstab` only for a new root (`make distribution`), because a system in
use has its own users and disks.

## The root file system

The root file system holds what upstream's Makefiles install, and is made
the way 2.11BSD's is:

1. `etc`'s `distribution` target (`usr/src/etc/Makefile`) makes the
   root's directories as `usr/src/etc/dirs` lists them, with their
   modes, owners and groups. Then it makes `/etc`, and the devices with
   `MAKEDEV all`.
2. `make build` and `make installsrc` in `/usr/src` install the system.
3. The kernel's Makefile installs the kernel, and the boot programs'
   Makefile installs `/boot`.

`/etc` has upstream's `gettytab`, `master.passwd`, `group` and `shells`,
and this port's own `rc`, `rc.conf`, `netstart`, `ttys`, `fstab` and
`motd`, which are in `usr/src/etc` in place of upstream's. `/etc` also
has the files the Makefiles make, which are `syserrlst`, the terminal
capabilities, and `passwd` with the password database. As upstream has
them, the capabilities are in `/usr/share/misc/termcap`, and
`/etc/termcap` is a symbolic link to that file. `fstab` names the disk
the root file system is to be on. That is `wd0`, the first disk on the
AT disk controller, unless `make root ROOTDISK=sd0` makes it the first
SCSI disk.

Root's `.profile`, `.cshrc` and `.login`, and the short `/.profile` for
the single-user shell, are upstream's (`usr/src/etc/root`) with two
changes. `.profile` and `.login` make the erase character ^H, but only on
the console's screens ([the console](console.md)). On a new system
`.profile` also tells root that root has no password, and that there are
no user accounts yet, until each has been done.

Root's `.exrc`, which sets up `vi`'s keys, is this port's own, and
`etc/root`'s Makefile installs it too. A new user gets the same maps:
`adduser`'s Makefile installs them in `/usr/skel`, and `adduser` copies
that directory's files to each new home. `/etc/csh.cshrc`, which every
tcsh reads first, is also this port's own. It binds Home, End and Delete
for tcsh's line editor, as an xterm and the console's screens send them.

`getpwnam` and the other lookup routines look users up in the password
database, `passwd.dir` and `passwd.pag`. Without the database they read
`master.passwd`, which only root may read, so no other user can tell who
owns a file. Upstream makes the database and `passwd` with
`mkpasswd -p master.passwd`, as `distribution` does. On the build host,
`tools/mkpasswd.py` makes the database and `passwd`, and writes the same
bytes as `mkpasswd` on the 286. `tests/system` checks that the bytes
match.

`/var/run/utmp` exists from the start and is readable by everyone, as
upstream installs it. If it did not exist, `init` would create it under
the kernel's umask, 026, and only root could run `who`. The root file
system has a `lost+found`, as every file system that `mkfs` makes does,
a `/mnt`, and a `/home` for users.

Upstream's `rc` is written for the PDP-11, with its buses and network
interfaces. This port's `rc` checks the file systems as upstream's does.
At an automatic boot `fsck -p` checks each file system in `fstab` that
was not unmounted cleanly, the root first and by itself. If `fsck` had
to change the root, which is mounted, `rc` restarts the system with
`reboot -n`, so that nothing the kernel held from before is written over
what `fsck` wrote. Coming up from single-user mode, `rc` checks nothing,
because the file systems were checked by hand in single-user mode. Then
`rc` does the following:

- `mount -a` mounts the rest of `fstab`.
- `quotacheck -a` and `quotaon -a` count and turn on the quotas of the
  file systems that `fstab` marks `rq`, if it marks any. The kernel as
  shipped has no quotas ([quotas](configuring.md#disk-quotas)).
- `dev_mkdb` and `ps -U` make the databases of devices and of the
  kernel's symbols that `ps` reads
  ([programs that read the kernel](porting.md#programs-that-read-the-kernel)).
- `rc` removes the locks that `tip` and `uucp` leave in
  `/usr/spool/uucp`, and `uucico`'s notes of each call.

Then `rc` reads `/etc/rc.conf`, which names the machine and gives the
Ethernet interface's address, netmask and gateway. `rc` runs
`/etc/netstart`, which sets up the loopback interface and, if `rc.conf`
gives an address, the Ethernet interface and the default route, as
upstream's `rc.conf` and `netstart` do for the PDP-11's interfaces. If
`rc.conf` has `address=dhcp`, `netstart` runs `dhclient` instead, which
gets the address and the route from the network's DHCP server. `rc.conf`
as shipped has no address, because each machine needs its own.

If `rc.conf` has `ntpdate=YES`, `rc` then sets the clock from the
Internet with `ntp`. `rc` also makes uucp's two spool directories for the
machine's name, if they are missing
([UUCP](../usr/src/usr.bin/uucp/README.286)). Then, in upstream's order,
`rc`:

- starts `syslogd`;
- has `savecore` save the dump a panic left, if `/etc/crash` is a
  directory ([crash dumps](debugging.md#crash-dumps));
- has `expreserve` save the files `ex` was editing when the system went
  down;
- clears `/tmp`;
- starts `update`, which every 30 seconds has the kernel write the disk
  blocks it holds, and `cron`;
- starts `moused` for the mouse `rc.conf` names, or for a PS/2 mouse the
  kernel found ([the mouse](console.md#the-mouse));
- turns accounting on if `rc.conf` asks
  ([the log, and what the clock runs](../usr/src/libexec/acctd/README.286));
- starts `inetd`, and `lpd` ([printers](configuring.md#printers)) and
  the other daemons `rc.conf` asks for ([the network's
  programs](network.md#the-networks-programs)).

The daemons `rc.conf` can ask for include `named`, which `rc` starts
before `inetd` as upstream's does, and `sendmail`'s daemon
([mail](../usr/src/usr.sbin/sendmail/README.286)). All of them are off as
shipped. Upstream's `rc` always starts accounting and `lpd`, and
FreeBSD's starts neither unless asked.

`inetd.conf`, `hosts.allow` and `hosts.equiv` are this port's own, and
so is a `hosts` file that names only `localhost`. `services`,
`protocols`, `hosts.deny`, `ftpusers` and `ntp.conf` are upstream's
([the network](network.md)).

The Makefiles install each program as root's unless they say otherwise,
as they do for `at`, `atq`, `atrm` and their queue, which belong to
`daemon`, and for the programs that run with the group `kmem`.

The programs are installed without their symbol tables, as upstream's
`install -s` leaves them. `obj/nbuild/syms`, or `obj/build/syms` for the
cross compiler's build, has each program as it was linked, with its
symbols, under the name it is installed as. Look in that directory for
the address a program faulted at. On the build host, `install -s` keeps
the copy with symbols before it strips the copy on the root file system
(`tools/build/install.py`). The kernel loads neither the symbols nor
their names (`kern_exec.c` reads the header, the segment table and the
segments), so a stripped program takes the same memory and starts the
same way. `make root STRIP=no` installs the programs unstripped, for
when the symbols are wanted on the system itself. `/unix` always keeps
its symbols, because `ps` and other programs look them up there
([programs that read the
kernel](porting.md#programs-that-read-the-kernel)). The system's own
`strip` makes the same file from a program as `tools/strip.py` does,
which `tests/programs` checks on the kernel.

The file system is 28000 blocks of 1K unless it is given another size
(`make root ROOTSIZE=...`, or `tools/mkfs.py -s`). A machine's own disk
is given as many blocks as it has room for.

## The host build

The tests boot a root that the same Makefiles build on the host
(`make -C usr/src root`, `tools/build/build.sh`). The host build runs
`make build` and `make installsrc` in `usr/src`, after `etc`'s
`distribution`. These Makefiles run under the host's `make`, with the
rules the system's `make` has and none of the host's own, and with the
system's compiler, assembler and linker compiled for the host. What
`make install` would put in the system's root goes into a root of the
build's own, and the mode, owner and group each file would have are
recorded beside it. `tools/mkfs.py` makes the root file system from that
root.

Most of the commands that the Makefiles run are Python scripts on the host,
and a full build runs thousands of them. Starting Python takes
longer than most of the scripts do, so `build.sh` starts Python once, as a
server (`tools/build/server.py`), and each command has the server run its
script in a new process (`tools/build/client.c`). The server ends with the
build. A command that finds no server starts Python itself, so the
commands in `obj/nbuild/bin` also work by hand.

The compilers write down which headers each C file includes, in
`obj/nbuild/headers`. When a header changes, the next build cleans the
directories where something includes the header, and compiles them again
(`tools/build/stage.py`). When a header is added or removed in
`/usr/include`, the build compiles everything again, because the change can
alter which file an `#include` finds.

The host build assumes that the root's directories exist, as the
system's own build does. It assumes the same of two other things that a
system already has:

- `/usr/dict`, which the Makefiles read and no Makefile installs;
- the scripts `manroff` and `makewhatis`, which `man`'s Makefile installs
  and other Makefiles run. The host build installs those two scripts
  first.

`sendmail.MX`, which upstream has but does not build, is built after the
rest and not installed (`EXTRA` in `build.sh`). `tests/mx` installs it. A
change to `sendmail.MX` needs `tests/mx` and no build on the 286.

A program that a Makefile builds and then runs is a 286 program, which
the host cannot run. On the host, one of these runs in its place:

- the same C source compiled for the host, for `awk`'s `proc`, `tcsh`'s
  `mkprstr`, `hack`'s `crypt` and `makedefs`, `warp`'s `sm`, `boggle`'s
  `comp` and `nroff`'s tables;
- a script of the host build, where the program writes data laid out as
  on the 286, for `strfile`, `initdeck`, `setfiles`, `mkerrlst` and
  `refer`'s `runinv`;
- one of the tree's own programs built for the host: `ex` for `termcap`
  and `awk`'s `tokenscript`, `zic`, `spellin`, `tbl` and `eqn`.

The host build skips a Makefile line that only runs such a program when
nothing can stand in for the program, such as `ntp`'s `ntest`.
`adventure`'s game is not built on the host, because only a 286 can write
it. Instead `adventure`'s Makefile installs what builds the game on the
286 when the game is first played, which is the program, its text, and a
Makefile of the port's own (`tools/build/adventure.mk`).

The host's `make` and `cc` needed two more adjustments. The host's `make`
strips `./` from a name and then looks for the name in `VPATH`, which the
system's `make` does not do. So the host build gives such a name to
`make` whole, as with `ranlib`'s `./misc.o`, which is not `ar`'s. The
host's `cc` links an object named twice only once, as the system's does.
`hack` names one twice.

### Differences between hosts

The system comes out the same on a Mac and on Linux, with GCC or clang,
and with any GNU `make` from 3.81 on. These differences between hosts had
to be dealt with for that:

- GNU `make` from version 4 passes a command that takes up several lines
  of a Makefile to the shell as it stands. The system's `make` passes it
  as one line, and so does `sh.py`.
- GCC looks for `as` and `ld` in the `PATH`, where the build has the
  286's. When a Makefile runs a program that it built, `sh.py` compiles
  that program for the host without the build's commands in the `PATH`.
- A `char` has no sign on a 64-bit ARM with Linux, so the host's compiler
  is told that it has one (`-fsigned-char`).
- Linux has no `fgetln`, which `mkstr` uses, and no `struct sgttyb`, which
  `nroff` uses. `tools/hostmkstr.h` and `tools/hostsgtty.h` stand in for
  them.
- On Linux the heap ends exactly where `sbrk` puts the end, and `c1` read a
  few bytes past it. `c1` now always has memory for a whole tree node after
  the newest one.
- `tar` and `expr` are in `/bin` on some hosts and in `/usr/bin` on
  others, so the build looks in both.
- `git` writes the files of a checkout one after another, so `sudo`'s
  ready-made `toke.c` can be older than `toke.l`. `sudo`'s Makefile says
  not to make it again.

`tests/hostbuild/hosts.py` checks these, and `tests/hostbuild/list.py`
lists what a build made, to compare it with another host's.

## What it needed

The system could not build itself, or match the host's build, without
these changes:

- `make` is a large-model program, because the programs' Makefile names
  thousands of files. `make` allocates its table of names from the heap,
  with a hash that spreads the names out. `make` gives a command at most
  254 arguments, and the kernel accepts at most 5120 characters of them
  (`NCARGS`).
- `/lib/c2`, which holds a whole function in memory, has no room for the
  kernel's longest functions, such as `namei` and `tcp_input`. `cc`
  gives what `c2` cannot hold to `/lib/c2l`, `c2` built for the large
  model, which is slower and so is not tried first.
- `cc` has the option `-nd=NAME` for the kernel's network code, whose
  data is in a segment of its own ([the network](network.md)).
- The compiler's second pass works out a floating-point constant's
  value itself, using integers (`ctod`, `lib/ccom/i286/c14.c`), so that
  the compiler on the host and on the system write the same bits.
- In both builds the compiler is given a file's name as `/usr/src/...`
  (`tools/ncc`), because `assert` puts the name in the program.
- `/usr/include` has `DEFS.inc`, the library's conventions for an
  assembly file, because `cc` has the assembler look there. It also has
  `netimp`, for `netstat`.
- A file that must be identical each time it is built cannot hold
  whatever a program's memory held, so `setfiles` and `initdeck` write
  zeros in those places.
- `/usr/lib/libtermlib.a` is another name for `libtermcap.a`, as upstream
  installs it, because `battlestar`'s Makefile and others ask for
  `-ltermlib`.
- `tcsh`'s `sh.err.c` has the 286's flags under `#ifdef i286`, because
  the `unifdef` that its Makefile runs does not read `#if defined`.
