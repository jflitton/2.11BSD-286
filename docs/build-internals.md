# How the build works

For anyone changing a Makefile or the build: how upstream's
Makefiles were changed for the 286, what they build besides
programs, and how the host runs the same Makefiles. Running a build
is in [Building and testing](building-and-testing.md) and
[Building on the 286](building-on-the-286.md).

## The Makefiles

The compiler, the libraries, the programs, the files that are not
programs, and the manual are built by upstream's Makefiles: `make build`
in `usr/src/Makefile`, and the Makefiles of the directories that
`usr/src/Makefile` names, such as `usr/src/lib/Makefile`,
`usr/src/lib/libc/Makefile`, `usr/src/usr.lib/Makefile`,
`usr/src/bin/Makefile`, `usr/src/bin/sh/Makefile`,
`usr/src/share/Makefile`, `usr/src/man/Makefile` and the rest. They are
2.11BSD's Makefiles, changed where the 286 differs from the PDP-11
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

`config` is needed only when `sys/conf/PC` has changed: `sys/PC` already
holds what `config` writes from that file: a header for each count,
`param.c` from `conf/param.c`, the Makefile (the options, then
`conf/Make.nsunix`), a `Make.sys`, `Make.net`, `Make.i286`,
`Make.i286at` and `Make.i286net` for each source directory's objects,
and `conf/Make.host` as the `GNUmakefile`. The `GNUmakefile` builds the
kernel in `obj`, in a directory of the same name (with `n` in front for
the system's own tools). The `GNUmakefile` first runs `config` again in
that directory, and stops if the output differs from what `sys/PC`
holds, since a difference means `config` must be run. The PDP-11's files
in `conf` are upstream's, and `config` refuses a PDP-11 configuration
file. Once `make depend` has recorded which headers each of the kernel's
object files uses, the objects are rebuilt when a header changes, as
upstream's are. The C library's system call stubs are generated as the
library is built: one assembly file for each call and each model, and
for profiling, from `lib/libc/i286/sys/syscalls.tab`. `mkstubs`
(`sys/mkstubs.c`, beside `syscalls.tab`) generates the stubs. The host
build and the system's own build both compile and run `mkstubs`, and
`mkstubs` makes sure each stub agrees with the kernel's table of system
calls.

## Upstream's Makefiles

A program's Makefile is the one 2.11BSD has for it, and builds the
program the way 2.11BSD does:

- `yacc` and `lex` generate the parsers and scanners;
- a program of `awk`'s own generates `awk`'s table;
- `csh`, `make`, `fsck`, `yacc`, `Mail`, `sendmail` and others have
  their strings extracted by `xstr`;
- `ex` and `tcsh` have their messages extracted first, into
  `/usr/share/misc/exstrings` by `mkstr` and into `/etc/tcsh6.00strgs`
  by `tcsh`'s own `mkprstr`;
- the manual page is built with the program.

The host build runs the same Makefiles, with `xstr`, `mkstr` and
`mkprstr` compiled for the host (`tools/build/commands.sh`). The host
build gives each file installed in the root the same place, mode, owner,
group and other names that upstream installs it with. A file is owned by
root, with its directory's group, unless its Makefile says otherwise.
What was changed in the Makefiles for the 286:

- A program too large for the small model has its model, `-mm` or
  `-ml`, in its Makefile, where the PDP-11 used overlays (`ld -Z`). The
  medium-model programs are listed in [porting a
  program](porting.md#building); `make`, `window`, `c2l`, `gzip`, `pkg`,
  `wget`, `sudo` and `visudo` use the large model.
- A program that needs a stack larger than the default 8K has
  `-stack N`: `make`, `ftp`, `ftpd`, `rshd`, `rexecd`, `tcpd` and the
  other programs in its directory, `Mail`, `sendmail`, `syslogd`, `px`,
  `refer`, `sortbib`, `afio`, `mtools`, `csh`, `tcsh`, `cp`, `tar`,
  `rcp`, `exrecover`, `inetd`, `named`, `lpd`, `uux`, `uuxqt`, `uucico`,
  `nntpd`, `nntpxmit`, `jove`, `sysctl`, `rdist`, `window`, `wget`,
  `sudo` and `visudo`.
  `spell` and `dprog` have a smaller stack, to leave room for their
  data.
- `bin/as` and `bin/ld` build the 286 assembler and linker, whose
  sources are in `i286` in those directories. `timed`'s checksum is
  `i286/cksum.c`, with the compiler's output used unchanged.
- `lib/ccom` builds the 286 second pass from `i286`, where the PDP-11
  second pass was built with its code tables (`optable`, through
  `cvopt`). `lib/c2` builds the 286 `c2`, in `i286`, for the small
  model, and for the large model as `c2l`, with its objects in `l`.
  `lib/cpp` builds a `cpp` that keeps its data in memory and in
  segments, not in a file through `libvmf`. `lib`'s list of directories
  does not include `libkern`, the PDP-11 kernel's library, so
  `make build` does not build it.
- A directory's list of programs leaves out the programs the port does
  not have: the PDP-11 debugger and the tape format programs.
  `usr/src/local`'s Makefile adds a list of the port's own programs,
  `PORT`: `adduser`, `bench`, `gzip`, `pkg`, `sudo`, `ve` and `wget`.
  That Makefile's list of upstream's programs, `UPSTREAM`, leaves out
  `mkovmake`, for the PDP-11's overlays. `man`'s lists have the pages
  for what the port has.
- The Fortran libraries, `libF77`, `libI77` and `libU77`, are built for
  the small model only, with no profiled library. Their objects are not
  joined with `ld -x -r`, which the port does not have.
- `as(1)`, `ld(1)` and `a.out(5)` are the 286 versions, in
  `bin/as/i286` and `bin/ld/i286`. The Makefiles in `bin/as` and
  `bin/ld` install them; `a.out(5)` is installed with `ld`, as `ar(5)`
  is with `ar`. The lists in `man1` and `man5` leave out upstream's
  versions.
- `-i`, `-n` and `-z`, the PDP-11 options for separate instruction and
  data spaces, are left in place: the system's `ld` accepts them and
  does nothing.

A library is built for each of the 286's three models, where upstream
built each library a second time for profiling. Each file is compiled
three times. The medium model's object goes in `m` and the large
model's in `l`, where upstream's profiled object went in `profiled`.
Each model has its own library, installed where `cc` looks when it
links a program of that model (`/lib`, `/lib/m`, `/lib/l`; `/usr/lib`,
`/usr/lib/m`, `/usr/lib/l`). The C library is also built for profiling, as
upstream's is: each of its C files is compiled a fourth time, with
`cc -p`, into `profiled`, for `/usr/lib/libc_p.a`. That library is for
the small model ([profiling](debugging.md#profiling)). Other changes:

- The PDP-11 build ran `ld -x -r` on each object to remove its local
  symbols. That is not done: the 286 `ld` makes only programs. `libdbm`
  and `liberrlst`, which upstream makes with `ld -r`, are each an `ar`
  library with a `ranlib` table, which the 286 `ld` searches.
- The C library's machine-dependent directory is `i286`, with Makefiles
  modelled on `pdp`'s, in `crt`, `csu`, `gen`, `net` and `sys`; `sys`
  has the stubs. `gen` has in C what the PDP-11 has in assembly, as its
  Makefile says to do on machines other than the PDP-11. `compat-sys5`
  has `strchr` and `strrchr`, which on the PDP-11 are aliases in
  `index`'s assembly. The large model's `malloc` is
  `i286/gen/lmalloc.c`, which gets segments from the system, where
  `malloc.c` moves the break.
- The profiling monitor is two files, `mon.o` and `mcount.o`, in
  `libc.a` and `libc_p.a`. The 286 `mcount` is a separate assembly
  file, where upstream's was appended to `mon.c`'s. `mcrt0.o` is
  `crt0.s` assembled with only `MCRT0` defined; upstream joined
  `mcrt0.o` to `mon.o` with `ld -r`. The stubs in `libc_p.a` count
  their calls (`mkstubs -p`); the rest of `libc_p.a`'s assembly is the
  small model's.
- There is no `fakcu.o`, an empty `_cleanup` for a program that does
  not use `stdio`. `fakcu.o` depends on the order of the library: the
  286 `ld` once linked `fakcu.o`'s `_cleanup` in place of `stdio`'s, and
  the program did not flush its output at exit. There is no `fpfcom.o`,
  a `printf` without floating point. `fpfcom.o` would be linked unless
  the compiler marked each program that uses floating point, and the 286
  compiler marks none.
- `usr.lib` builds the libraries the programs are linked with.
  `libwrap` belongs to `tcpd`; `tcpd`'s Makefile builds it and does not
  install it.

The host build makes the C library with the same Makefile, including
`lorder *.o | tsort` and two `ar ma` commands. The host build uses
`tools/lorder.py`, which prints what the system's `lorder` prints, and
the tree's `tsort` compiled for the host.

`hack`'s install step puts in `hack`'s directory the files that its
`READ_ME` says the game reads and writes there, without which `hack`
does not start: `data`, `help`, `hh` and `rumors`, an empty `record` and
`perm`, and `save`.

`/lib/cpp` defines `unix` and `BSD2_11`, as upstream's does on the
PDP-11. The Makefiles do not define them, and the sources test for
them.

## What is not a program

`share`'s Makefiles install the system's files that are neither
programs nor manual pages, and build some of them:

- `termcap`, from `termcap.src`, with `ex` and `reorder`;
  `/etc/termcap` is another name for that file;
- the `mdoc` macros and the `-me` macros, with their comments removed
  by `sed`;
- `learn`'s lessons, copied with `tar`, and the two object files that
  its C lessons link with, built with `cc`;
- the time zone files, with the `zic` that `share/zoneinfo`'s Makefile
  builds, along with `zdump`.

`man`'s Makefiles format each page in `man1` to `man8` with `manroff`
(`nroff -man -h`), putting `eqn(1)` through `eqn` first. They install
the pages with links for their other names, and build `/usr/man/whatis`
from every page in `/usr/man` with `makewhatis.sed` and `sort -u`. `man`
is built last, as in upstream's Makefile in `/usr/src`, after the
programs, whose Makefiles install their own pages.

The programs' Makefiles build the rest:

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
system's `zic` and `eqn` compiled for the host. `eqn` keeps a pointer
in yacc's values, which on the host are a long (`usr.bin/eqn/e.h`).

The password database, the aliases database and `fstab` belong to a
new system; a system in use has its own users and disks. `etc`'s
Makefile makes the initial ones for a new root (`make distribution`).

## The root file system

The root file system holds what upstream's Makefiles install, made the
way 2.11BSD's is made:

- first `etc`'s `distribution` (`usr/src/etc/Makefile`), which makes the
  root's directories as `usr/src/etc/dirs` lists them, with their modes,
  owners and groups, then `/etc`, and then the devices with
  `MAKEDEV all`;
- then what `make build` and `make installsrc` in `/usr/src` install;
- and the kernel and `/boot`, as their Makefiles install them.

`/etc` has upstream's `gettytab`, `master.passwd`, `group` and `shells`,
and this port's own `rc`, `rc.conf`, `netstart`, `ttys`, `fstab` and
`motd`, which are in `usr/src/etc` in place of upstream's. Root's
`.profile`, `.cshrc` and `.login`, and the short `/.profile` for the
single-user shell, are upstream's (`usr/src/etc/root`), except for the
erase character: `.profile` and `.login` make it ^H, but only on the
console's screens ([the console](console.md)), and the hints
`.profile` shows root on a new system until each step is done: that
root has no password, and that there are no user accounts yet. Root's
`.exrc` is this
port's own, and `etc/root`'s Makefile installs it too. A new user gets
the same maps: `adduser`'s Makefile installs them in `/usr/skel`, and
`adduser` copies that directory's files to each new home. So is
`/etc/csh.cshrc`, which every tcsh reads first: it binds Home, End and
Delete for tcsh's line editor, as an xterm and the console's screens
send them. `/etc` also has
the files the Makefiles make: `syserrlst`, the terminal capabilities,
and `passwd` with the password database. As upstream has them, the
capabilities are in `/usr/share/misc/termcap`, and `/etc/termcap` is a
symbolic link to that file. `fstab` names the disk the root file system
is to be on: `wd0`, the first disk on the AT disk controller, unless
`make root ROOTDISK=sd0` makes it the first SCSI disk.

`getpwnam` and the other lookup routines look users up in the password
database, `passwd.dir` and `passwd.pag`. Without the database they read
`master.passwd`, which only root may read, so no other user can tell who
owns a file. Upstream makes the database and `passwd` with
`mkpasswd -p master.passwd`, as `distribution` does. On the build host,
`tools/mkpasswd.py` makes the database and `passwd`, and writes the same
bytes as `mkpasswd` on the 286; `tests/system` checks that the bytes
match. `/var/run/utmp` exists from the start and is readable by
everyone, as upstream installs it. Otherwise `init` creates `utmp` under
the kernel's umask, 026, and only root can run `who`. The root file
system has a `lost+found`, as every file system that `mkfs` makes does,
a `/mnt`, and a `/home` for users.

Upstream's `rc` is written for the PDP-11, with its buses and network
interfaces. This port's `rc` checks the file systems as upstream's does.
At an automatic boot `fsck -p` checks each file system in `fstab` that
was not unmounted cleanly, the root first and by itself. If `fsck` had
to change the root, which is mounted, `rc` restarts the system with
`reboot -n`, so that nothing the kernel held from before is written over
what `fsck` wrote. Coming up from single-user mode, `rc` checks nothing,
because the file systems were checked by hand in single-user mode. Then:

- `mount -a` mounts the rest of `fstab`;
- `quotacheck -a` and `quotaon -a` count and turn on the quotas of the
  file systems that `fstab` marks `rq`, if it marks any; the kernel as
  shipped has no quotas ([quotas](configuring.md#disk-quotas));
- `dev_mkdb` and `ps -U` make the databases of devices and of the
  kernel's symbols that `ps` reads
  ([programs that read the kernel](porting.md#programs-that-read-the-kernel));
- the locks that `tip` and `uucp` leave in `/usr/spool/uucp`, and
  `uucico`'s notes of each call, are removed.

Then `rc` reads `/etc/rc.conf`, which names the machine and gives the
Ethernet interface's address, netmask and gateway. `rc` runs
`/etc/netstart`, which sets up the loopback interface and, if `rc.conf`
gives an address, the Ethernet interface and the default route, as
upstream's `rc.conf` and `netstart` do for the PDP-11's interfaces. As
shipped there is no address; an address has to be set for each machine.
`rc` makes uucp's two spool directories for the machine's name, if they
are missing ([UUCP](../usr/src/usr.bin/uucp/README.286)). Then, in
upstream's order, `rc`:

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
  programs](network.md#the-networks-programs)). Among them are `named`,
  which `rc` starts before `inetd` as upstream's does, and `sendmail`'s
  daemon ([mail](../usr/src/usr.sbin/sendmail/README.286)); all are off
  as shipped. Upstream's `rc` starts accounting and `lpd` always;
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
symbols, under the name it is installed as. That directory is where to
look up the address a program faulted at. On the build host,
`install -s` keeps the copy with symbols before it strips the copy on
the root file system (`tools/build/install.py`). The kernel loads
neither the symbols nor their names (`kern_exec.c` reads the header, the
segment table and the segments), so a stripped program takes the same
memory and starts the same way. `make root STRIP=no` installs the
programs unstripped, for when the symbols are wanted on the system
itself. `/unix` always keeps its symbols, because `ps` and the rest look
them up there ([programs that read the
kernel](porting.md#programs-that-read-the-kernel)). The system's own
`strip` makes the same file from a program as `tools/strip.py` does,
which `tests/programs` checks on the kernel.

The file system is 28000 blocks of 1K unless it is given another size
(`make root ROOTSIZE=...`, or `tools/mkfs.py -s`). A machine's own disk
is given as many blocks as it has room for.

## The host build

The root the tests boot is built by the same Makefiles on the host
(`make -C usr/src root`, `tools/build/build.sh`). The host build runs
`make build` and `make installsrc` in `usr/src`, after `etc`'s
`distribution`, which makes the root's directories, `/etc` and `/dev`.
These Makefiles run under the host's `make`, with the rules the system's
`make` has and none of the host's own, and with the system's compiler,
assembler and linker compiled for the host. What `make install` would
put in the system's root goes into a root of the build's own, with the
mode, owner and group each file would have recorded beside it.
`tools/mkfs.py` makes the root file system from that root.

The host's `make` assumes that the root's directories exist, as the
system's does. The host build assumes the same of `/usr/dict`, which a
system already has, which the Makefiles read and no Makefile installs,
and of the scripts `manroff` and `makewhatis`, which `man`'s Makefile
installs and other Makefiles run. Those two scripts are installed
first. `sendmail.MX`, which upstream has but does not build, is built
after the rest and not installed (`EXTRA` in `build.sh`); `tests/mx`
installs it. A change to `sendmail.MX` needs `tests/mx` and no build on
the 286.

A program that a Makefile builds and then runs is a 286 program, so
on the host a host version runs in its place:

- the same C compiled for the host: `awk`'s `proc`, `tcsh`'s
  `mkprstr`, `hack`'s `crypt` and `makedefs`, `warp`'s `sm`,
  `boggle`'s `comp` and `nroff`'s tables;
- a script of the host build, where the program writes data laid out
  as on the 286: `strfile`, `initdeck`, `setfiles`, `mkerrlst` and
  `refer`'s `runinv`;
- the tree's own programs built for the host: `ex` for `termcap` and
  `awk`'s `tokenscript`, `zic`, `spellin`, `tbl` and `eqn`.

A Makefile line that only runs such a program, with nothing to stand
in for it, such as `ntp`'s `ntest`, is skipped. `adventure`'s game,
which only a 286 can write, is not built. Instead `adventure`'s
Makefile installs what builds the game on the 286 when the game is
first played: the program, its text, and a Makefile of the port's own
(`tools/build/adventure.mk`). The host's `make` strips `./` from a name
and then looks for the name in `VPATH`, which the system's `make` does
not do, so such a name is given to the host's `make` whole (`ranlib`'s
`./misc.o`, which is not `ar`'s). The host's `cc` links an object
named twice only once, as the system's does (`hack`'s).

## What it needed

- `make` is a large-model program, with its table of names allocated
  from the heap and a hash that spreads them out, because the programs'
  Makefile names thousands of files. `make` gives a command at most 254
  arguments, and the kernel accepts at most 5120 characters of them
  (`NCARGS`).
- `/lib/c2`, which holds a whole function in memory, has no room for the
  kernel's longest functions, such as `namei` and `tcp_input`. `cc`
  gives what `c2` cannot hold to `/lib/c2l`, `c2` built for the large
  model, which is slower and so is not tried first.
- `cc -nd=NAME`, for the kernel's network code, whose data is in a
  segment of its own ([the network](network.md)).
- The compiler's second pass works out a floating-point constant's
  value itself, using integers (`ctod`, `lib/ccom/i286/c14.c`), so that
  the compiler on the host and on the system write the same bits.
- In both builds the compiler is given a file's name as `/usr/src/...`
  (`tools/ncc`), because `assert` puts the name in the program.
- `/usr/include/DEFS.inc`, the library's conventions for an assembly
  file, where `cc` has the assembler look; and `/usr/include/netimp`,
  for `netstat`.
- A file that must be identical each time it is built cannot hold
  whatever a program's memory held: `setfiles` and `initdeck` write
  zeros in those places.
- `/usr/lib/libtermlib.a`, another name for `libtermcap.a`, as upstream
  installs it: `battlestar`'s Makefile and others ask for `-ltermlib`.
- `tcsh`'s `sh.err.c` has the 286's flags under `#ifdef i286`, which the
  `unifdef` that its Makefile runs can read. That `unifdef` does not
  read `#if defined`.
