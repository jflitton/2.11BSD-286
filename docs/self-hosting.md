# The system makes itself

The system is built on the machine where it is developed, the host, by
its own compiler, assembler and linker compiled for the host
([building](development.md#building)). It can also be built on itself.
With its sources on a disk, the 286 builds:

- its own kernel and the programs that load the kernel;
- its libraries and its programs;
- the databases, tables and manual it has as well.

Each one is identical, byte for byte, to what the host build makes. The
286 installs them and restarts on what it built. It can also make
another disk into one that boots the system, with all of that and the
sources on it, the way 2.11BSD makes such a disk.

## The sources

`tools/srcmk.py` writes what the system needs for this:

```sh
python3 tools/srcmk.py obj/src          # obj/src/proto
python3 tools/mkfs.py -s 64000 obj/src/proto obj/src.fs
```

`obj/src.fs` is a file system to mount on `/usr/src`, as a partition of
the system's disk (`tools/mkdisk.py ... d=obj/src.fs`,
[disks](disks.md)). It holds the sources, in the same directories as
in the repository, and room for the files built from them, which
are left beside the sources. The root file system has the `/usr/src`
directory, and `/sys` is another name for `/usr/src/sys`.

The compiler, the libraries, the programs, the files that are not
programs, and the manual are built by upstream's Makefiles: `make build`
in `usr/src/Makefile`, and the Makefiles of the directories it names,
such as `usr/src/lib/Makefile`, `usr/src/lib/libc/Makefile`,
`usr/src/usr.lib/Makefile`, `usr/src/bin/Makefile`,
`usr/src/bin/sh/Makefile`, `usr/src/share/Makefile`,
`usr/src/man/Makefile` and the rest. They are 2.11BSD's Makefiles,
changed where the 286 differs from the PDP-11
([below](#upstreams-makefiles)). The Makefiles are the same in the
repository and on the system, so a change made to one in the
repository is a change to the system's sources.

The kernel and the programs that load it are also built by Makefiles.
The kernel's Makefile is the one `config` writes in `sys/PC` from the
machine's configuration file, `sys/conf/PC`, as 2.11BSD writes a
kernel's Makefile in a directory of `/sys` ([configuring the
kernel](development.md#configuring-the-kernel)). The Makefile for
`/boot` and the boot blocks is the one in `sys/i286stand`, modelled on
the one in `pdpstand`. Beside each Makefile is a `GNUmakefile` for the
host build, which GNU make reads first.

## Making it

On the system, as root:

```sh
mount /dev/wd0d /usr/src

cd /usr/src; make build; make installsrc         # all but the kernel

cd /usr/src/sys/i286stand; make; make install    # /boot, the boot blocks
cd /usr/src/sys/conf; ./config PC                # the kernel's directory
cd /usr/src/sys/PC; make; make install           # the kernel
```

`make build` is upstream's. It:

1. builds the C library and installs it;
2. builds the compiler with that library and installs it (`cpp`, `c0`,
   `c1`, `c2` and `c2l`), keeping each previous one as `/lib/oc0` and
   so on;
3. builds the library and the compiler again, with what it installed,
   and installs them;
4. builds the other libraries and installs them;
5. builds `share`, `bin`, `sbin`, `etc`, `games`, `libexec`, `local`,
   `new`, `ucb`, `usr.bin`, `usr.sbin` and `man`, in that order, with
   those libraries and that compiler.

`make installsrc` then installs what step 5 built. The kernel and the
programs that load it are built separately, as upstream's are. Each
directory can also be built on its own the same way, with
`make; make install` in that directory, such as `/usr/src/lib/libc`,
`/usr/src/bin` or `/usr/src/man`:

| in | `make` makes | `make install` |
|---|---|---|
| `sys/i286stand` | `boot`, `hdboot.bin`, `flboot.bin`, `mbr.bin`, `fdboot.bin` | `/boot`; `/mdec/wduboot`, with `sduboot` as another name for it; `/mdec/fluboot` |
| `sys/conf`, `./config PC` | `sys/PC`: its Makefiles, the device counts and `param.c`; and `sys/h/localopts.h` | |
| `sys/PC` | `unix`, and `unix.map` | `/unix`, owner root, group `kmem`, mode 744; the previous one becomes `/unix.old` |
| `lib` | the compiler and the C library, as `lib/ccom`, `lib/c2`, `lib/cpp` and `lib/libc` build them | |
| `lib/ccom`, `lib/c2`, `lib/cpp` | `c0` and `c1`; `c2` and `c2l`; `cpp`, and `cpp.0` | `/lib`, keeping the previous ones as `oc0`, `oc1`, `oc2` and `oc2l`; `/usr/man/cat1/cpp.0` |
| `lib/libc` | `libc.a`, `libc_m.a`, `libc_l.a`, and `crt0.o` for each model in `i286/csu`; `libc_p.a` and `mcrt0.o`, for profiling | `/lib`, `/lib/m`, `/lib/l`; `libc_p.a` in `/usr/lib` |
| `usr.lib` | each library, for each model, beside its sources | `/usr/lib`, `/usr/lib/m`, `/usr/lib/l` |
| `share` | `termcap`; `zic` and `zdump` ([what is not a program](#what-is-not-a-program)) | `/usr/share`: `misc`, `tmac`, `me`, `ms`, `tabset`, `learn`, `zoneinfo`; `/etc/termcap`, a symbolic link; `zic` and `zdump` in `/usr/sbin` |
| `bin`, `sbin`, `libexec`, `ucb`, `usr.bin`, `usr.sbin`, `games`, `local`, `new` | each program, beside its sources, and its manual page | each program where upstream's Makefile installs it, with the mode, owner and group the Makefile gives |
| `man` | the pages in `man1` to `man8` | `/usr/man/cat1` to `cat8`, with links for their other names; `/usr/man/whatis` |

If a new kernel does not start, the previous one can be booted by
giving its name to `/boot`: `wd(0,0)unix.old` ([booting](boot.md)).
`make` in a program's own directory, such as `/usr/src/bin/sed`, builds
only that program. `make clean` in any of these directories removes
what was built.

`config` is needed only when `sys/conf/PC` has changed: `sys/PC`
already holds what `config` writes from that file. Once `make depend`
has recorded which headers each of the kernel's object files uses, the
objects are rebuilt when a header changes, as upstream's are. The C
library's system call stubs are generated as the library is built: one
assembly file for each call and each model, and for profiling, from
`lib/libc/i286/sys/syscalls.tab`. `mkstubs` (`sys/mkstubs.c`, beside
it) generates them. Both builds compile and run `mkstubs`, and it makes
sure each stub agrees with the kernel's table of system calls.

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
`mkprstr` compiled for the host (`tools/build/commands.sh`). It gives
each file installed in the root the same place, mode, owner, group and
other names that upstream installs it with. A file is owned by root,
with its directory's group, unless its Makefile says otherwise. What
was changed in the Makefiles for the 286:

- A program too large for the small model has its model, `-mm` or
  `-ml`, in its Makefile, where the PDP-11 used overlays (`ld -Z`). The
  medium-model programs are listed in [the C library and
  programs](userland.md#building); `make`, `window` and `c2l` use the
  large model.
- A program that needs a stack larger than the default 8K has
  `-stack N`: `make`, `ftp`, `ftpd`, `rshd`, `rexecd`, `tcpd` and the
  other programs in its directory, `Mail`, `sendmail`, `syslogd`, `px`,
  `refer`, `sortbib`, `afio`, `mtools`, `csh`, `tcsh`, `cp`, `tar`,
  `rcp`, `exrecover`, `inetd`, `named`, `lpd`, `uux`, `uuxqt`, `uucico`,
  `nntpd`, `nntpxmit`, `jove`, `sysctl`, `rdist` and `window`. `spell`
  and `dprog` have a smaller one, to leave room for their data.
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
  `PORT`: `adduser`, `bench` and `ve`. Its list of upstream's,
  `UPSTREAM`, leaves out `mkovmake`, for the PDP-11's overlays. `man`'s
  lists have the pages for what the port has.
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
the small model ([profiling](userland.md#profiling)). Other changes:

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
  `crt0.s` assembled with only `MCRT0` defined; upstream joined it to
  `mon.o` with `ld -r`. The stubs in `libc_p.a` count their calls
  (`mkstubs -p`); its other assembly is the small model's.
- There is no `fakcu.o`, an empty `_cleanup` for a program that does
  not use `stdio`. It depends on the order of the library: the 286 `ld`
  once linked it in place of `stdio`'s, and the program did not flush
  its output at exit. There is no `fpfcom.o`, a `printf` without
  floating point. It is linked unless the compiler marks a program that
  uses floating point, and the 286 compiler does not.
- `usr.lib` builds the libraries the programs are linked with.
  `libwrap` belongs to `tcpd`; `tcpd`'s Makefile builds it and does not
  install it.

The host build makes the C library with the same Makefile, including
`lorder *.o | tsort` and two `ar ma` commands. It uses
`tools/lorder.py`, which prints what the system's `lorder` prints, and
the tree's `tsort` compiled for the host.

`hack`'s install step puts in its directory the files that its
`READ_ME` says the game reads and writes there, without which it does
not start: `data`, `help`, `hh` and `rumors`, an empty `record` and
`perm`, and `save`.

`/lib/cpp` defines `unix` and `BSD2_11`, as upstream's does on the
PDP-11. The Makefiles do not define them, and the sources test for
them.

## What is not a program

`share`'s Makefiles install the system's files that are neither
programs nor manual pages, and build some of them:

- `termcap`, from `termcap.src`, with `ex` and `reorder`;
  `/etc/termcap` is another name for it;
- the `mdoc` macros and the `-me` macros, with their comments removed
  by `sed`;
- `learn`'s lessons, copied with `tar`, and the two object files that
  its C lessons link with, built with `cc`;
- the time zone files, with the `zic` that it builds, along with
  `zdump`.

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

## A disk

A bootable disk is made the way 2.11BSD makes one
(`usr/doc/2.10/setup.2.10`), with the same programs, but with the
running system where upstream has a tape. The root is a dump of the
root of the system that built and installed itself above, and the
sources come from `/usr/src`. For the second drive on the AT disk
controller, as root (`sd1` is the second SCSI disk):

```sh
disklabel wd1 > label           # the label it has, or the kernel's for it
ed label                        # its partitions, as below
disklabel -W wd1; disklabel -R -r wd1 label; disklabel -N wd1

newfs wd1a                      # the root
dump 0f - /dev/rwd0a | restor rf - /dev/rwd1a
fsck -y /dev/rwd1a
disklabel -B wd1                # the boot block, /mdec/wduboot

newfs wd1d                      # the sources
mount /dev/wd1d /mnt
cd /usr/src; tar cf - . | (cd /mnt; tar xpf -)
cd /; umount /mnt
fsck -y /dev/rwd1d
```

The label gives the disk a root, a swap area, a partition for the whole
disk as is the custom, and space for the sources, in sectors:

```
4 partitions:
  a: 96000 0 2.11BSD 1024 1024
  b: 32768 96000 swap
  c: 272000 0 unused 0 0
  d: 128000 128768 2.11BSD 1024 1024
```

- A disk with no label has one partition, covering all of the disk
  that the system has ([disks](disks.md#whose-disk-it-is)). `disklabel`
  has that partition open, and the new label makes it smaller. `-W`
  makes the kernel allow the label to be changed, and `-N` turns that
  off again. `-r` writes the label sector directly, because the kernel
  writes a label only over an existing one.
- The root can be no smaller than the root being dumped.
- `restor` writes the file system through its raw device and leaves
  the free block list to `fsck`, and upstream's document likewise says
  to check the file system. `fsck` also marks it clean, so the system
  boots from it without checking it and rebooting.
- The dump is of a root that is in use, so it has what a running system
  writes: its logs, `/var/run`, `/tmp`. A dump made in single-user mode
  has less.
- `/etc/fstab` is copied from the old disk, which is right for a disk
  of the same kind that will be the first disk of that kind: `wd0`. A
  disk that will be `sd0` needs it edited.
- `tar` copies the files built in `/usr/src` along with the sources.
  `make clean` in each directory first removes the built files and
  keeps the sources.
- A disk shared with another operating system has the partition table
  for both in its first sector, which the system cannot write. The disk
  boots if the code in that sector loads the boot block of the system's
  PC partition, as `mbr.bin` does.

## A diskette

A boot diskette is made the way upstream makes one on an RX02
([rx(4)](../usr/src/man/man4/rx.4)), with the kernel on it; the root
stays on the hard disk
([disks](disks.md#the-diskette-controller-sysi286atflc)). In a 3.5
inch drive, with a 1.44 MB diskette:

```
flformat /dev/rfl0
newfs /dev/rfl0
mount /dev/fl0 /mnt
cp /boot /unix /mnt
umount /mnt
dd if=/mdec/fluboot of=/dev/rfl0 count=1
```

In a 5.25 inch drive the same commands make a 1.2 MB diskette: the
driver detects the type of diskette and tells `newfs`. A 720K diskette,
formatted with `flformat -f 720 /dev/rfl0`, is for files: use `newfs`
and `mount`, or `tar cf /dev/rfl0`.

## A machine with nothing on its disk

A machine with an empty disk is booted from a diskette that holds,
besides `/boot` and the kernel, the file `miniroot`. This is an 800K
root file system that `/boot` loads into memory along with the kernel.
It has the programs that label a disk, make a file system and restore
a dump. 2.11BSD ran its own standalone versions of these programs from
tape, with no kernel, each with drivers of its own (`sys/pdpstand`).
The 286 kernel runs with its root in memory, so the programs are the
system's own and the drivers are the kernel's, as with 4.3BSD's
miniroot. The diskette is made the way 4.3BSD's `buildmini` makes one,
on a formatted diskette, and the root goes with it as a dump:

```
flformat /dev/rfl0
sh /usr/src/sys/i286stand/buildmini fl0
dump 0Bf 1440 /dev/rfl0 /dev/rwd0a
```

`dump` asks for the next diskette as each one fills, at 1440 blocks
per diskette. On the new
machine, booted from the first diskette, the shell runs on the
console. The rest is done as for [a disk](#a-disk), with the dump read
from the diskettes:

```
disklabel wd0 > label
ed label
disklabel -W wd0
disklabel -R -r wd0 label
disklabel -N wd0
newfs wd0a
restor rf /dev/rfl0 /dev/rwd0a
fsck /dev/rwd0a
disklabel -B wd0
reboot
```

- The miniroot's device files are made by `/dev/MAKEDEV`, which is
  upstream's with the 286's devices in place of the PDP-11's
  (`usr/src/etc/MAKEDEV`). It makes the root's device files too, when
  `etc`'s `distribution` runs it (`MAKEDEV all`).
- The machine needs 800K of memory above 1M for the miniroot, plus
  what the programs use.
- `/boot` loads `miniroot` only from a diskette.

### Over the network

The same diskette installs the system from its packages instead of a
dump ([pkg](pkg.md#the-systems-packages)), over an Ethernet card the
kernel drives: an NE1000, an NE2000 or a clone of one
([network](network.md#the-ethernet-card)). The miniroot has
`ifconfig`, `route`, `pkg`, the `gunzip` that `pkg` runs, and `chroot`.
A release has the diskettes ([releases](release.md)). Label the disk
as above, then:

```
newfs wd0a
mount /dev/wd0a /mnt
ifconfig ne0 inet 192.168.1.50 netmask 255.255.255.0 up
route add default 192.168.1.1 1
echo nameserver 192.168.1.1 > /etc/resolv.conf
pkg -r /mnt install -x '^base-' '^pkg$'
chroot /mnt /bin/sh -c "cd /dev; sh MAKEDEV all"
umount /mnt
fsck /dev/rwd0a
disklabel -B wd0
reboot
```

The addresses are the new machine's, the network's gateway and its
name server.

- `pkg -r /mnt` installs under `/mnt`, and keeps its records there, in
  `/mnt/var/db/pkg`, so the new system upgrades what it installed with
  `pkg upgrade`. `-x` takes each name as a pattern. The `base-`
  packages are the system without its sources, and `pkg` is `pkg`'s
  own: 7.6 MB to fetch and 19 MB of files, which take 22.5 MB of the
  root. `pkg` fetches each package to `/mnt/var/db/pkg/download` and
  removes it once it is installed, so a root of 32 MB is room enough.
  On the 10 MHz 286 the tests run on, it takes 50 minutes; 86Box's
  disks respond at once, so a real disk adds to that.
- Packages hold no devices. `MAKEDEV all`, run in the new root, makes
  them with that root's programs and groups, as `etc`'s `distribution`
  does.
- The new root's `/etc/fstab` names `wd0`. For a SCSI disk, make it
  `sd0` before `umount`:
  `sed s/wd0/sd0/ /mnt/etc/fstab > /tmp/f; cp /tmp/f /mnt/etc/fstab`.
  The machine's name and address go in `/etc/rc.conf`, as on any
  machine.
- The sources are packages too, `src-` and the directory's name. With
  a partition `d` for them: `newfs wd0d`,
  `mount /dev/wd0d /mnt/usr/src`, `pkg -r /mnt install -x '^src-'`, and
  a line in `/mnt/etc/fstab` that mounts it, as the release's has.
- The miniroot's swap area is 256K of memory (`rdswap`,
  `sys/i286/rd.c`). The kernel may say `lo swap` when `pkg` starts: the
  swap area is full of the programs run before, and the kernel frees
  it of those and goes on, as 2.11BSD does.

## What it takes

On the machine the tests run on, a 10 MHz 286 with 4 MB as 86Box
emulates it (86Box runs it about eight times as fast as the real
machine would run):

| | time on the 286 |
|---|---|
| `/boot`, the boot blocks and the kernel | 37 minutes |
| the C library, for each model | 20 to 25 minutes |
| the other libraries, for all three models | 24 minutes |
| the programs | 7 hours 10 minutes |
| installing the programs | 7 minutes |
| building and installing `share` and the manual | 2 hours 40 minutes |
| all of it | 12 hours |
| making a disk of it, with the sources | 20 minutes, on the emulator's disks, which respond at once |

The compiler handles about 20 lines a second. Among the programs,
`tcsh`, `ex`, `hack`, `sendmail` and `window` each take half an hour or
more.

Those times are for building the directories one at a time.
`make build` builds the C library twice, and the compiler twice as
well. With the faster processor ([below](#what-is-checked)),
`make build` and `make installsrc` took 4 hours 37 minutes, which was
42 minutes of the host's time.

## What is checked

`tests/self/run.sh` boots the system with that file system, and has it
build `/boot`, run `config` and build the kernel. It compares each
object file, the kernel, `/boot`, and what `config` writes with what
the same sources produce on the host. Last, the kernel is built so that
it says it was built on the system, and is installed with `/boot`, and
the machine is restarted. It must come up on that kernel, with the
`init`, `getty`, `login` and shell that it built. `PARTS=stand` or
`PARTS=kernel` builds only one of the two.

`tests/self/progs.sh` has the system build the compiler, the
libraries, the programs, the files that are not programs, and the
manual. It runs `make build` and `make installsrc` in `/usr/src`, or
`make` and `make install` in each directory it is given
(`sh tests/self/progs.sh lib/libc bin/sed usr.bin/yacc man`). `make`
must also not report that a command failed, since a Makefile that runs
`make` in its subdirectories carries on after a failure. The root must
then be as it was before, which is what the same Makefiles built on
the host, name for name:

- each file, with its contents, mode, owner, group and other names;
- each directory, with its mode, owner and group;
- each device and symbolic link.

A library contains the date it was built and the owners of its
members, so it is compared member by member: each member's name and
contents, in order, including the table of contents. Nothing may be
missing and nothing may be new, except:

- what a running system writes (`tests/self/running`);
- the `NAME.old` files that `tcsh`'s and `init`'s Makefiles keep of
  what they install over;
- the compiler's `oc0`, `oc1`, `oc2` and `oc2l`.

Every program in the root whose sources are in those directories must
have been installed; so must every library in `/lib` and `/usr/lib`,
and every manual page whose source is in one of those directories. A
page has the date it was formatted at its foot, and is compared
without it. The files in `tests/self/differs`, below, are not compared.

All of this takes half a day of the 286's time, which is for a release,
not for each change. A change is checked in two ways, and
`sh tests/self/changed.sh` does both:

- Without booting. The root the tests boot is built by the same
  Makefiles on the host (`make -C usr/src root`,
  `tools/build/build.sh`). The host runs `make build` and
  `make installsrc` in `usr/src`, after `etc`'s `distribution`, which
  makes the root's directories, `/etc` and `/dev`. These run under the
  host's `make`, with the rules the system's `make` has and none of the
  host's own, and with the system's compiler, assembler and linker
  compiled for the host. What `make install` would put in the system's
  root goes into a root of the build's own, with the mode, owner and
  group each file would have recorded beside it. `tools/mkfs.py` makes
  the root file system from that.

  The host's `make` assumes that the root's directories exist, as the
  system's does. It assumes the same of `/usr/dict`, which a system
  already has, which the Makefiles read and none installs, and of the
  scripts `manroff` and `makewhatis`, which `man`'s Makefile installs
  and other Makefiles run. Those two scripts are installed first.
  `sendmail.MX`, which upstream has but does not build, is built after
  the rest and not installed (`EXTRA` in `build.sh`); `tests/mx`
  installs it. A change to `sendmail.MX` needs that test and no build
  on the machine.

  `sh tests/make/run.sh` builds the root and compares it with
  `tests/make/list`: each file, directory, device and link, with its
  mode, owner and group. It takes seven minutes the
  first time, two or three after a change, and seconds when nothing the root
  is built from has changed (`build.sh` keeps the root it built).
  `HOST=1 sh tests/self/run.sh` builds `/boot` and the kernel with
  their Makefiles the same way, and compares the output, object by
  object (`tests/self/host.sh`). This shows that the Makefiles name the
  right files, flags and order, and install each file where the system
  has it. It does not show that the system's `make` reads them the same
  way, or that the tools do the same on the 286 as on the host.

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
  which only a 286 can write, is not built. Instead its Makefile
  installs what builds the game on the 286 when it is first played: the
  program, its text, and a Makefile of the port's own
  (`tools/build/adventure.mk`). The host's `make` strips `./` from a
  name and then looks for the name in `VPATH`, which the system's
  `make` does not do, so such a name is given to it whole (`ranlib`'s
  `./misc.o`, which is not `ar`'s). The host's `cc` links an object
  named twice only once, as the system's does (`hack`'s).

  `tests/self/differs` lists what the system does not build the same
  way, which `tests/self/progs.sh` does not compare: `backgammon` and
  `pi`, whose Makefiles write the date or time into them; `adventure`'s
  game; `fortune`'s table, which `strfile -r` shuffles by the time; and
  `phantasia`'s `void`. `tests/programs` and `tests/network` take a
  root as `ROOTFS`.
- With machines. Machines are then booted, at most three at once, to
  build only what the changed files are part of
  (`tests/self/select.py`). The compiler and the kernel go to one
  machine, and the directories are shared out among the others by how
  many files each has. Each machine boots the root that `tests/make`
  built, and runs `make` in the directory whose Makefile builds a
  changed file, in the directories of the programs whose sources
  include it, and for the kernel or the boot programs. A change to the
  build tools, or to a header in `/usr/include` or `sys/h`, has the
  system build its compiler (`tests/ccom/self.sh`), the kernel, and one
  program of each model: `sed`, `csh` and `make`. A change to the host
  build, or to what writes `/usr/src` for the system, has it build the
  five programs above that the host check does not cover.
  `changed.sh -n` says which, and why, and runs nothing.

`tests/self/progs.sh` and `tests/self/changed.sh` boot the machine with
a faster processor unless `CPU=286` is in the environment: IBM's
486SLC3 at 100 MHz, an upgrade for this same machine, in place of its
286 (`tests/harness/86box-486.cfg`). What the system builds on it is
identical byte for byte, in less than half the time. This shows
nothing about whether a 286 runs the system; that is for `run.sh` and
the other suites, on the 286.

`sh tests/self/split.sh` runs all of it, one directory at a time, on
two or three machines at once, each with a fixed share. Three is the
most, since each machine keeps one host processor busy for as long as
it runs. With the faster processor that takes a quarter of an hour.

`tests/disk/run.sh` has the system make a disk this way, on a blank
second drive with no label. `tools/fsck.py` must find nothing
wrong with the new disk's two file systems, and lists each one (`-l`).
The root must have what the system's own root has, name for name:
each file's contents, mode and owner, and each other name, link and
device, except what a running system writes. The sources must be what
`/usr/src` has. Then the machine boots from that disk alone, and must
come up and build `/boot` and the boot block from its sources,
identical to the ones it booted from. Last, the machine boots from the
first disk with both disks attached, and the second disk's system is
booted from `/boot`'s prompt with `wd(1)` ([another system's
disk](boot.md#another-systems-disk)). Only the second disk then has the
kernel that is loaded, and that kernel comes up on the first disk's
root.

`tests/floppy/run.sh` has the system format a 1.44 MB diskette that
was never formatted, in the second drive, and make it a boot diskette,
as above. `tools/fsck.py` must find nothing wrong with it. It must hold
`/boot` and `/unix` identical to the root's, begin with the boot block,
and have no sector left as it was. The machine then boots from it, with
a hard disk that the BIOS finds nothing to boot on, and from there
makes a 1.2 MB boot diskette the same way in a 5.25 inch drive. Booted
from that diskette, it formats a 720K diskette, writes the kernel and
the boot programs to it with `tar`, reads them back unchanged, and
makes a file system on it.

`tests/install/run.sh` has the system make the installation diskette,
and dump its root to a second disk as it would to a tape. A machine
with that diskette and a blank disk is then booted. It must come up on
the miniroot, and there label the disk, make the file system, restore
the dump, check it and write the boot block. The disk must have nothing
wrong with it and must hold what the system's root has, compared as
`tests/disk` compares a root, and the machine must boot from that disk
alone. A dump on more than one diskette has not been tried.

`tests/netinstall/run.sh` has the system make the same diskette. A
machine with it, a blank disk and an NE2000 on 86Box's network is
booted, and installs over the network as above, from the system's
packages made from the build's root and served from the host with a
key of the test's own. The disk must have nothing wrong with it, and
must hold what the build's root has, but for `pkg`'s records. Started
from that disk alone, `pkg check -a` must find every file as it was
installed.

## What it needed

- `make` is a large-model program, with its table of names allocated
  from the heap and a hash that spreads them out, because the programs'
  Makefile names thousands of files. It gives a command at most 254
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
  zeros there.
- `/usr/lib/libtermlib.a`, another name for `libtermcap.a`, as upstream
  installs it: `battlestar`'s Makefile and others ask for `-ltermlib`.
- `tcsh`'s `sh.err.c` has the 286's flags under `#ifdef i286`, which the
  `unifdef` that its Makefile runs can read. That `unifdef` does not
  read `#if defined`.

## What it does not make yet

- The first sector of a disk shared with another operating system
  (`mbr.bin`, which is built): there is no device to write it with.
