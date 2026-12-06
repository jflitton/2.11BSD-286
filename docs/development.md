# Building and testing

This document covers the toolchain and why it was chosen, how the system is
built, the reference material, the tools and the tests.

## Layout

| path | what | in git |
|------|------|--------|
| `usr/src/` | the 2.11BSD source tree, at its real path | yes |
| `usr/src/sys/` | the kernel; `sys/`, `h/`, `net*/` are machine-independent, `pdp*/` and `mdec/` are for the PDP-11 | yes |
| `usr/include/` | the system's headers; mostly links into `usr/src/sys` | yes |
| `sys` | a link to `usr/src/sys`, as on the running system; the links in `usr/include` go through it | yes |
| `tools/` | host-side tools (below) | yes |
| `tests/` | tests that boot in an emulator (below) | yes |
| `docs/` | our notes | yes |
| `LICENSE`, `COPYRIGHT` | the port's licence, and who holds the copyright on each part of the tree | yes |
| `reference/MANIFEST` | the third-party material we use, where it comes from, and its checksums | yes |
| `reference/upstream/` | the install tape, patches, setup guide | no |
| `reference/manuals/` | Intel, IBM, Adaptec and DEC manuals; Ralf Brown's Interrupt List | no |
| `reference/prior-art/` | MINIX, RetroBSD, DiscoBSD, ELKS, Coherent sources | no |
| `reference/toolchain/` | the cross-compiler's distribution archive | no |
| `toolchain/` | the installed cross-compiler | no |
| `obj/`, `images/`, `vm/` | build output, disk images, emulator state | no |

The 286 code goes in these directories, each beside its PDP-11 counterpart:

| new | beside | holds |
|-----|--------|-------|
| `usr/src/sys/i286/` | `pdp/` | startup, traps, system calls, copy routines, segments, context switching, signals, the 287, the clock, the display console, a RAM disk; the calls between the kernel and the network code, and the network code's side of those calls ([the network](network.md)) |
| `usr/src/sys/i286at/` | `pdpuba/` | AT-bus drivers: the Adaptec SCSI adapter and its disks and tapes, the AT disk controller (IDE), the PC partition table, and the diskette controller; the serial ports, the parallel port, the keyboard, and the console's VT102 terminal emulator ([the console](console.md)) |
| `usr/src/sys/i286if/` | `pdpif/` | network interface drivers: the NE1000 and NE2000 and compatible cards ([the network](network.md)) |
| `usr/src/sys/i286stand/` | `pdpstand/`, `mdec/` | the programs that load the kernel: for a hard disk, its first sector, the boot block and `/boot`; for a diskette, its boot block, and the boot sector of a diskette with no file system. Also the Makefile that the system builds them with, based on `pdpstand`'s, and a `GNUmakefile` that builds them on this machine: `make -C usr/src/sys/i286stand` builds them in `obj/nstand` |
| `usr/src/sys/conf/PC` | `conf/GENERIC` | the configuration file of the kernel that the system is built with; `config` writes `sys/PC` from it ([configuring the kernel](#configuring-the-kernel)) |
| `usr/src/sys/PC/` | `GENERIC/` | the output of `config`: the device counts, `param.c`, the Makefile that the system builds the kernel with, and a `GNUmakefile` that builds the kernel on this machine: `make -C usr/src/sys/PC` builds `obj/nPC/unix` |
| `usr/src/lib/libc/i286/` | `lib/libc/pdp/` | the machine-dependent part of libc, with the Makefiles that the system builds it with, and a `GNUmakefile` that builds the library on this machine from this directory and the tree's portable C code: `make -C usr/src/lib/libc/i286` makes `obj/nlib/s/libc.a` |
| `usr/src/GNUmakefile`, `tools/build/` | `usr/src/Makefile` | runs the system's Makefiles on this machine to build the system, as `make build` builds it on the system. They provide versions of the system's commands that run on this machine, a separate root to install into, and `etc`'s `distribution` target. `make -C usr/src root` makes the libraries, the programs, the manual and the root file system, `obj/root/root.fs` ([the C library and programs](userland.md)) |

The kernel finds its machine-dependent code through the link
`usr/src/sys/machine`, which points at `pdp` upstream and at `i286` here.
`usr/include/machine` points the same way.

Assembly code uses NASM syntax, in files ending in `.s` as elsewhere in the
tree.

## Toolchain

The system is built by its own compiler, assembler and linker ([the
compiler](toolchain.md)). These are compiled for the machine the system is
built on, by that machine's C compiler. The system can also be built by a
cross compiler, Open Watcom v2, which runs on Linux (x64, arm64) and macOS
(x64, arm64), with NASM for the assembly code: pass `TOOLS=cross` to `make`.
The cross compiler was the first way to build the system. It is kept
working, and the tests use it to build things.

```sh
tools/fetch-reference.py toolchain   # the archive, about 150 MB
tools/install-watcom.sh              # unpack this host's build into toolchain/
. tools/env.sh                       # wcc, wasm, wlink, wlib, wdis on PATH
```

The build also uses the C compiler of the machine it runs on, `cc`, to build
the tree's own `yacc` and `lex`, which generate the parsers and scanners of
the system's programs; the tree's `nroff` and `eqn`, which format the manual
([the C library and programs](userland.md)); `zic` (`tools/build/host.mk`);
and `tests/vt`.

Why Open Watcom was chosen, based on compiling test code and 448 unmodified
files of this tree with each candidate compiler (November 2026):

- It has the large and huge memory models, where pointers are far by
  default, so an existing program gets several data segments without source
  changes. gcc-ia16 stops at the medium model: one data segment, and
  anything outside it needs `__far` on every pointer.
- It generates 287 instructions inline. gcc-ia16 calls a software routine
  for every floating-point operation.
- Its far-pointer code loads segment registers only with selectors it was
  given and does no segment arithmetic, which protected mode requires.
- Based pointers (`__based`) let near-data code reach another segment with
  a 16-bit offset. That is the kernel's situation when it touches a buffer
  or a user's memory.
- Its linker writes segmented executables with a segment table and
  per-segment relocations. ELKS loads that format for the same compiler.
- Compiled code needs only a handful of helper routines (32-bit multiply
  and divide, float-to-integer rounding, huge-pointer arithmetic), small
  enough to write here instead of taking Open Watcom's library.

What it costs:

- It cannot run on the 286. When it was chosen, none of the compilers
  small enough to run there (pcc, ACK, C86, the Fuzix compiler, bcc) had
  far data. The system now has its own compiler
  ([the compiler](toolchain.md)).
- Its object files are OMF, and its assembler takes Intel syntax. None of
  the tree's own `as`, `ld`, `ar`, `nm` or a.out format carries over
  unchanged.
- It is stricter than the tree's compiler. About one file in seven fails to
  compile as distributed, mostly because of old-style definitions that
  disagree with a prototype, and functions that mix `return;` with
  `return x;`. gcc-ia16 rejects about as many.

`tools/cc286` gives the flags the build uses, each with its reason.

## Building

```sh
. tools/env.sh
make -C usr/src/sys/PC              # the kernel, obj/nPC/unix
make -C usr/src/sys/i286stand       # the boot sectors and /boot, obj/nstand
make -C usr/src root                # the libraries, the programs and the
                                    # manual, by their Makefiles, and the
                                    # root file system, obj/root/root.fs
python3 tools/mkdisk.py -p -g 977,5,17 -b obj/nstand/hdboot.bin \
    -m obj/nstand/mbr.bin disk.img a=obj/root/root.fs b=swap:4000
```

These commands build the system with its own tools. The third command runs
the Makefiles in `usr/src` the way `make build` and `make installsrc` run
them on the system, but with this machine's make, in a copy of `usr/src` in
`obj/nbuild`. The files they build there are kept from one build to the
next. Files that `make install` would put in the system's root go in
`obj/nbuild/dest` instead, and each program is also kept with its symbols in
`obj/nbuild/syms` (`tools/build/build.sh` explains how).

With `TOOLS=cross`, each `make` does the same work with the cross compiler,
in `obj/PC`, `obj/stand` and `obj/build`, and the root is made from those.
The cross compiler compiles the programs. They are linked with libraries
that the libraries' own Makefiles build from the cross compiler's object
files. The root itself gets the system's own compiler and libraries built by
the system's own tools; programs built on the running system use these. The
system's own tools also build `f77`, `efl`, `struct`, `prof` and the Pascal
programs: their C is older than the cross compiler accepts, and `px` is
written for the system's assembler. An object file that a Makefile compiles
in the root at install time, such as `learn`'s `getnum.o`, is for the
system's linker, so the system's own tools build it too
(`tools/build/native.py`).

The last command makes a bootable image of a 40 MB IDE disk with the root
and 2 MB of swap. The root file system is 24 MB.
`make root ROOTSIZE=` makes it larger. `ROOTDISK=sd0` makes it for a SCSI
disk, and `mkdisk.py -t scsi` makes the image of that disk. `KERNEL=` names
a different kernel, and `STAND=` a different directory holding `/boot` and
the boot block, instead of the ones from the build. `JOBS=` sets how many
commands the build runs at once: by default as many as the machine has
processors, and `JOBS=1` builds one thing at a time. A build from nothing
takes about 7 minutes, 6½ of them for the programs and libraries.
[Booting](boot.md) and [disks](disks.md) give more detail, and [the root
file system](userland.md#the-root-file-system) describes what is in it.

### Configuring the kernel

The kernel is configured the same way as in 2.11BSD
(`usr/doc/2.10/setup.2.10/4.t`). A file in `usr/src/sys/conf` describes the
machine, with one name and value on each line. From that file, the script
`config` in the same directory writes a directory with the same name under
`usr/src/sys`, where the kernel is built. `PC` is the configuration file of
the kernel that the system is built with. The repository includes `sys/PC`
as `config` writes it, as upstream includes `GENERIC`. To make a kernel of
your own:

```sh
cd usr/src/sys/conf
cp PC MINE                          # and change MINE
sh config MINE                      # ./config MINE on the system
make -C ../MINE                     # obj/nMINE/unix, here
```

The file sets:

- the clock rate (`LINEHZ`) and the time zone (`TIMEZONE`);
- `MAXUSERS`, which sets the size of the process, file and inode tables;
- the maximum number of buffers;
- the slots
  ([processes](processes.md#slots-the-user-structure-and-kernel-stack));
- `UCB_METER` and `QUOTA`, and `INET` for the network;
- a count of each device: `NWD` IDE disks, `NSD` SCSI disks, `NST` SCSI
  tapes, `NFL` diskette drives, `NRD` RAM disks, `NCOM` serial ports, `NLP`
  parallel ports, `NNE` NE1000s and NE2000s, `NSL` SLIP interfaces, `NPTY`
  pseudo-terminals.

A driver whose count is 0 is left out of the kernel, and its entries in the
device switch tables are `nodev` (`sys/i286/conf.c`), as in 2.11BSD.

In the directory it writes under `usr/src/sys`, `config` puts a header file
for each count, `param.c` from `conf/param.c`, and the Makefile. The
Makefile holds the options, followed by `conf/Make.nsunix`. Beside the
Makefile, `config` puts `Make.sys`, `Make.net`, `Make.i286`, `Make.i286at`
and `Make.i286net`, which compile the object files of their own source
directories there. It also puts `conf/Make.host` there as `GNUmakefile`,
which GNU make reads before the Makefile. The `GNUmakefile` builds the same
kernel on this machine, in `obj`, in a directory with the kernel directory's
name (with `n` in front for the system's own tools). It first runs `config`
again, in `obj`, and stops if the output differs from what the kernel
directory holds. That means the configuration file has changed and `config`
must be run. The PDP-11 files in `conf` (its `GENERIC` and its templates)
are unchanged from upstream, and `config` refuses a PDP-11 configuration
file.

## Branches

- `upstream` is 2.11BSD exactly as distributed, one commit per patch level.
  Nothing of ours goes on it.
- `main` branches from it. `git diff upstream main -- usr sys` is the port.

How `upstream` was made and how to take a new patch: [upstream](upstream.md).

## Reference material

```sh
tools/fetch-reference.py            # fetch whatever is missing
tools/fetch-reference.py --list     # what there is
tools/fetch-reference.py manuals    # only entries whose path contains "manuals"
```

`reference/MANIFEST` says what each item is for. To add one, add a line with
`-` as its checksum and run `tools/fetch-reference.py --pin`.

2.11BSD's own papers document the code we keep. They are on the tape, not in
git. After a fetch,
`tar xf reference/upstream/PL500/tape/file6 -C reference/upstream/PL500/usr doc`
unpacks them as troff source. The ones that matter here:

| under `reference/upstream/PL500/usr/doc/` | what |
|------|------|
| `2.10/kchanges.2.11`, `kchanges.2.10`, `setup.2.11` | what changed in the 2.11BSD kernel, and how to set up the system |
| `2.10/ovpap`, `ovtutorial` | how overlays work, in the kernel and in user programs |
| `2.10/assembler` | the PDP-11 assembler that `sys/pdp/*.s` is written for |
| `smm/02.config` | kernel configuration |
| `smm/14.fastfs`, `smm/15.net` | the file system and the networking implementation |
| `smm/19.porttour` | a tour of the portable C compiler |

The Adaptec SCSI driver also supports the AHA-1542CP, the Plug and Play
member of the 1540C series. The card's guide says it also runs in machines
without Plug and Play, using the settings on its switches and in SCSISelect
(defaults: port 330h, IRQ 11, DMA 5). So the 1540C technical reference
describes the hardware that the driver talks to.

## Tools

| tool | does |
|------|------|
| `tools/fetch-reference.py` | fetches `reference/` from the manifest |
| `tools/install-watcom.sh` | installs the cross-compiler for this host into `toolchain/` |
| `tools/env.sh` | when sourced, puts the toolchain on `PATH` |
| `tools/cc286`, `tools/cc286.h` | compile one C file with the cross compiler, in the system's memory model and calling convention |
| `tools/cc` | compiles programs and links them with the C library, as `cc` would; with `-ccom`, uses the system's own compiler, assembler and linker ([toolchain](toolchain.md)) |
| `tools/ncc` | compiles one file with the system's own preprocessor, compiler and assembler, as built for this machine |
| `tools/ar.py` | makes a library from the system's object files, with its table of contents, as `ar` and `ranlib` do |
| `tools/ccproto.py` | lists `/usr/include` for the root file system |
| `tools/commonize.py` | turns an object file's uninitialised variables into common symbols, as the tree's C code expects |
| `tools/mkerrlst.py` | makes `/etc/syserrlst`, the system's error messages |
| `tools/strfile.py` | makes `fortune`'s table of fortunes, as `strfile -r` does |
| `tools/initdeck.py` | packs `monop`'s cards, as `initdeck` does |
| `tools/setfiles.py` | makes `phantasia`'s character and grail files, as its `setfiles` does when it is installed |
| `tools/mkpasswd.py` | makes `/etc/passwd` and the password database from `master.passwd`, as `mkpasswd -p` does |
| `tools/mkaliases.py` | makes the database for `/etc/aliases`, as `newaliases` does |
| `tools/mktermcap.py` | makes the terminal capability file, as `share/termcap`'s Makefile does |
| `tools/runinv.py` | makes the index `refer` searches `/usr/dict/papers` with, as its `runinv` does |
| `tools/lorder.py` | prints what the system's `lorder` prints for a set of object files |
| `tools/srcmk.py` | writes the system's own `/usr/src`, for building it on the system ([the system makes itself](self-hosting.md)) |
| `tools/pkg-build.py` | makes a package for `pkg` from a directory ([pkg](pkg.md)) |
| `tools/pkg-repo.py` | makes the signing key of a repository, and its signed package list; `tools/ed25519.py` signs |
| `tools/pkg-publish.py`, `tools/pkg-upload.sh` | add packages to the repository in S3, and upload a signed list and its packages there |
| `tools/pkg-self.py` | makes `pkg`'s own package from the build, and the root's record of it as installed |
| `tools/pkg-base.py` | makes the system's own packages from a root's proto and the sources', their records as installed, and fetches the newest of them from the server ([pkg](pkg.md#the-systems-packages)) |
| `tools/build/` | builds the system on this machine with the system's own Makefiles. It holds `build.sh`, which `make -C usr/src` runs, and versions of the system's commands that run on this machine (the C compiler and the rest). Each of these commands puts what `make install` installs into a separate root, and records the mode, owner and group the file would have on the system (`proto.py` lists that root for `mkfs.py`) |
| `tools/ne2aout.py` | converts wlink's output to the system's executable format; `--dump` prints the contents of an executable |
| `tools/stack.asm` | a program's stack, for the cross compiler's linker: `tools/cc` links it after the start-up code, so the stack is the bottom of the data segment, below the data, as the system's own `ld` puts it ([executable format](executable-format.md)) |
| `tools/mkfd.py` | makes a bootable diskette image from an executable, optionally with a file system image for the kernel's RAM disk |
| `tools/mkfs.py` | makes a file system image from a list of files, with their modes, owners and groups |
| `tools/mkdisk.py` | makes a hard disk image: with or without a partition table, a label, partitions, and the boot sectors |
| `tools/fsck.py` | checks a file system in an image without changing it, prints a file from it, or lists its contents |
| `tools/findcodes.py` | writes `/var/db/find.codes`, the database `find` *name* searches, for a disk's file systems, as the system's `updatedb` would write it; `release.py` puts one in the release's root |
| `tools/card.py` | builds a new system image for a SCSI card emulator (ZuluSCSI, BlueSCSI) and writes it to the card, carrying over the machine's own files from the card's old image; one command, see below |
| `tools/release.py` | makes a release: builds the system, makes the system's packages, the SCSI disk image and the 86Box machine that runs it, boots the image on that machine, has it make the install diskettes, and zips them ([releases](release.md)); with `--packages`, the packages of a fix |
| `tools/kpatch.py` | changes a variable, or one word of a variable, in an executable file, by name |
| `tools/dsfree.py` | says how many bytes of an executable's data segment are free; the kernel's build prints this for the kernel, whose near data must fit in one 64K segment |
| `tools/kprof.py` | shows where the system spent its time: the functions, in the kernel and in programs, that the samples of the emulated processor taken by `runtest.py --profile` fell in, and with `-c` which functions called a kernel function such as `copy` |
| `tools/kstack.py` | says how much of each kernel stack the running kernel has used; `runtest.py` writes this to `stacks.txt` at the end of a run when `STACKS` in the environment names the kernel: `STACKS=obj/nPC/unix sh tests/run.sh system` ([slots](processes.md#slots-the-user-structure-and-kernel-stack)) |
| `tools/stackuse.py` | estimates how deep each program's calls go into its stack, from its code, and names the programs whose deepest calls may need more stack than they have (`ld -stack`); the build runs it on the programs it keeps with their symbols, `obj/nbuild/syms` or `obj/build/syms`, and prints what it finds. `-a` lists every program, with its deepest chain of calls |
| `tools/strip.py` | copies an executable file without its symbol table, as `strip` would; the programs in the root file system are such copies, unless the root is made with `STRIP=no` |
| `tools/farlint.py` | looks for far pointers that kernel code truncates without the compiler noticing |
| `tools/lmlint.py` | checks a program before it is converted to the large model: a `0` used as a pointer, or a pointer used as an `int`, where no prototype gives the type; a call to an undeclared function that returns a pointer; and calls whose number of arguments differs from the definition |
| `tools/preflight.py` | checks a program before it is built: code the compiler rejects, calls that disagree with a definition in another file or in the library, lines that match problems seen before, and whether it links and how large it is |
| `tools/netcheck.py` | checks the kernel's object files, from either compiler, for calls and references between the kernel and the network code that do not switch the data segment; runs at every link |
| `tools/layouts.py` | compares how the two compilers lay out each structure and union in the headers and in the programs' sources, in each memory model; also compares the host tools' structures with both compilers' layouts (`tests/layouts`) |
| `tools/untap.py` | splits a SimH `.tap` tape image into its files |
| `tools/tar2git.py` | commits tar archives to a branch without unpacking them |
| `tools/import-upstream.sh` | rebuilds the `upstream` import from the tape, to check it |

## Tests

Tests run real 286 code in an emulator. `tests/harness/runtest.py` puts a
program on a diskette image after the boot sector
(`usr/src/sys/i286stand/fdboot.s`) and boots it. It prints what the program
wrote to the serial port, and takes the `@exit` line that the program ends
with as the result. It can also:

- give the machine a hard disk, and a second one on the same controller;
- boot from the first hard disk with no diskette;
- type at the serial port;
- type on the keyboard once the screen shows a prompt;
- let the system restart the machine;
- give the machine an NE1000 or NE2000 on a network inside the emulator, so
  that the host can telnet to the machine as a terminal of a given type and
  window size.

```sh
. tools/env.sh
tests/crt/run.sh        # the compiler's helper routines
tests/pm/run.sh         # the kernel's start-up and trap entry
tests/user/run.sh       # a process in ring 3
tests/kernel/run.sh     # the kernel, with a test program as init, booted
                        # from a RAM disk and then from five hard disks
tests/libc/run.sh       # the C library, with a test program as init, in
                        # each model
tests/ccom/run.sh       # the system's own C compiler, run here: the code
                        # it generates, as it is and again as c2
                        # improves it, and a program it compiled in each
                        # model, that the system's assembler and linker
                        # made; the same checks in the large model, run
                        # on the system; and the compiler's two passes
                        # and c2 as it compiled them, run there too
tests/ccom/self.sh      # the system making its compiler: cc, cpp, the
                        # passes, as, ld and the rest, twelve programs
                        # from their sources on the 286, twice, the
                        # second time with the ones it had just made,
                        # each to be what is made of it here
tests/self/run.sh       # the system making itself: the kernel and
                        # /boot, from /usr/src on the 286, each to be
                        # what is made of it here; installed, and
                        # started again (docs/self-hosting.md)
tests/self/progs.sh     # the system making its compiler, libraries,
                        # programs, share's files and manual with
                        # upstream's Makefiles, make build in /usr/src,
                        # and installing them: the root to be after it
                        # as it was before
tests/make/run.sh       # those Makefiles run here, with no machine:
                        # the root they make is to have each file,
                        # directory and device tests/make/list has,
                        # with its mode, owner and group, and no more
tests/self/changed.sh   # as much of that as a change calls for: the
                        # Makefiles run here with no machine, then up
                        # to three machines at once for what the
                        # changed files are part of
tests/self/split.sh     # all of it, a directory at a time, shared
                        # between two machines or three at once
tests/floppy/run.sh     # the system formatting diskettes and making
                        # ones that start it, of 1.44 MB and 1.2 MB,
                        # and the machine started from each; one of
                        # 720K for tar and for a file system
tests/install/run.sh    # the system making the diskette a machine
                        # with nothing on its disk starts from, and
                        # that machine restoring a dump of the root
                        # and starting from its disk
tests/netinstall/run.sh # the same diskette, and that machine installing
                        # the system's packages over the network from a
                        # server on the host: its root to be the
                        # build's, and to start from its disk
tests/disk/run.sh       # the system making a disk, as upstream has one
                        # made: a label, a dump of its root restored,
                        # the boot block and its sources on a second
                        # drive, which must have what the system has,
                        # and start it, alone and from the first
                        # disk's /boot (wd(1))
tests/as/run.sh         # the system's assembler against NASM: files
                        # that both are to make the same of, the
                        # kernel's assembly and the boot blocks among
                        # them (no emulator)
tests/preflight/run.sh  # tools/preflight.py, on two files with one of each
                        # thing it looks for (no emulator)
tests/layouts/run.sh    # the host tools that write the system's
                        # structures in files, mkfs.py and the rest:
                        # each laid out as both compilers lay it out
                        # (no emulator)
tests/pkg/run.sh        # pkg, built for the host, against repositories
                        # the tools make, served on the host: every
                        # command, the formats and signatures, servers
                        # that misbehave; then the system's packages,
                        # installed to give back the build's root and
                        # the sources, and upgraded (no emulator)
tests/bench/run.sh      # how fast the system is: its benchmark, each
                        # test timed by the system's clock and by the
                        # emulator's, and a profile of each; fails
                        # only if the measuring does
tests/network/run.sh    # the network's programs, on the system booted to
                        # multi-user with an emulated NE2000: ftp, rsh,
                        # rcp, tftp, finger, tcpd, nc, the
                        # daemons, hunt, mail, news and nntpd, and
                        # rlogin, rn, biff and talk at terminals
tests/programs/run.sh   # the programs that work on text and files, on the
                        # system booted to multi-user, nroff and man,
                        # tbl, eqn, refer, spell and their kind, zic
                        # and /usr/adm's scripts, disklabel, fsck and
                        # the other checkers, dump and restor on a second
                        # disk, cc and what goes with it compiling a
                        # program there and adb on its core, yacc and
                        # lex with their libraries, mkdep, calendar and
                        # learn, the games, segalloc, ve, kermit and
                        # rcs, each check a few lines for the shell
                        # and what they must write; and more, man,
                        # script, lock, tset, six games, window, ve,
                        # less, jove, tip and shutdown at a terminal
tests/system/run.sh     # the system, booted from a hard disk to multi-user:
                        # checks its root with fsck and starts again,
                        # logs in on a serial port and on two of the
                        # console's screens, uses sh, csh and tcsh,
                        # edits with ex and vi, adds a user with a
                        # password, makes a file system, reads the log
                        # and the accounting, logs in again over the
                        # loopback interface with telnet as that user,
                        # who gives cron and at something to run, and
                        # from the host over an emulated NE2000, as an
                        # xterm in a big window
tests/crash/run.sh      # crash dumps: the kernel made to panic, and
                        # reboot -d, on an IDE disk and a SCSI one, each
                        # dump saved by savecore and read with adb, ps
                        # and pstat
tests/quota/run.sh      # disk quotas: limits given with edquota, filled
                        # past the soft ones to the hard ones, the
                        # warnings at login used up, counted again with
                        # quotacheck and kept as the system starts again
tests/mx/run.sh         # sendmail.MX in place of sendmail: letters
                        # delivered here, and sent by SMTP to the
                        # exchanger an MX record names
tests/slip/run.sh       # SLIP on COM2, whose far end sends each packet
                        # back as its own: pings, and a program sent
                        # and fetched with rcp
tests/lp/run.sh         # a printer on the parallel port: printing to
                        # /dev/lp0 and by lpr, and what came out
tests/tape/run.sh       # SCSI tapes, QIC and DAT: a tape the host wrote
                        # read, archives written and found again with
                        # mt, a dump restored, a tape taken out
tests/uucp/run.sh       # UUCP: the system calls itself by TCP, through
                        # uucpd, and by a pty, the t protocol and the g,
                        # and sends and fetches files and a letter
tests/fortran/run.sh    # f77, ratfor, struct and efl: programs compiled
                        # on the system and run, and what they print
tests/pascal/run.sh     # pi, px, pix and pxp: programs translated on
                        # the system and run, the errors px finds, and
                        # pxp's listings, and what they print
tests/prof/run.sh       # cc -p, f77 -p and prof: programs profiled on
                        # the system, and the calls prof counted
tests/vt/run.sh         # the console's terminal emulator, on the machine
                        # the system is built on
tests/ve/run.sh         # the editor ve, built for that machine too: what
                        # it makes of a file and the screen it draws
                        # (no emulator)
```

Some tests boot the system as a real machine would have it: `tests/system`,
`tests/network`, `tests/programs`, `tests/crash`, `tests/quota`, `tests/mx`,
`tests/slip`, `tests/lp`, `tests/tape`, `tests/uucp`, `tests/fortran`,
`tests/pascal`, `tests/prof`, `tests/bench`, `tests/libc`, `tests/disk`,
`tests/floppy`, `tests/install`, `tests/netinstall`, `tests/self`, and
`tests/ccom` with `self.sh`. These can boot either build of the system
(`tests/harness/system.sh`):

- with `TOOLS=cross`, the cross compiler's build;
- with `TOOLS=native`, the build made throughout by the system's own
  compiler, assembler and linker: the kernel, the libraries, every program
  on the disk and the boot programs.

Without `TOOLS`, they boot the default build, which is the system's own
tools' build. One line of `tests/harness/system.sh` sets that default.
`TOOLS_KERNEL`, `TOOLS_PROGRAMS` and `TOOLS_BOOT` set the choice for one
part alone: the kernel; the programs and the libraries; or `/boot` and the
boot blocks. Each is `native` or `cross`, like the Makefiles' `TOOLS`.

Each case runs in its own directory in `obj/tests`, so that one case can be
compared with another, as `tests/bench`'s `BASE` does. The directory has the
suite's name for the cross compiler's build, with `-n` added for the
system's own tools' build. When the system's own tools build only some of
the parts, `-n` is followed by `k`, `p` and `b` for the parts they build:
the kernel, the programs, the boot programs (`-nk`, `-np`, `-nkp`).

The four suites that boot a program of their own take the same settings.
`tests/crt` and the process in `tests/user` count as programs; `tests/pm`
and the other half of `tests/user` count as a kernel. `tests/kernel` builds
the kernel, its test programs and the boot programs, each as the settings
say. Their directories are named the same way (`tests/crt` in
`obj/tests/crt-n`, and so on).

- `tests/crt` is a small-model program that runs in real mode. It is built
  the normal way (`cc286`, `wlink`, `ne2aout.py`) and placed after the
  start-up code in `tests/harness/start.s`, or built by the system's own
  tools (`tools/ncc`, `as`, `ld -real`).
- `tests/ccom` is another such program. Its tests are compiled by the
  tree's own compiler, `usr/src/lib/ccom`, with the second pass for the 286,
  `usr/src/lib/ccom/i286`. Both passes are built for the machine the system
  is built on, and `tools/ncc` runs them there. The code that checks each
  value, `support.c`, is compiled the way the harness compiles a program: by
  the same compiler, or, with `TOOLS_PROGRAMS=cross`, by the cross compiler.
  In that case NASM assembles what the compiler under test wrote, and the
  cross tools link it, which tests the two compilers' calling conventions
  against each other. `REF=1` compiles the tests with the cross compiler
  too, to check a test. `t_nd.c` is compiled with `-nd=ND`, so that its DS
  is not SS, as in the kernel's network code. `nd.s` sets that DS when the
  file's code is entered, and gives the checks back their own DS. The tests
  run twice: once as the two passes leave the code, and once with
  `tools/ncc -O`, which has `c2` optimise the code (`usr/src/lib/c2/i286`).
  Everything else the compiler builds is built with `-O`. The suite ends by
  booting the kernel with programs built entirely by the system's own tools:
  compiled, assembled and linked by them (`tools/cc -ccom`), with the C
  library they built. Its `/etc/init` first runs one program built for the
  small model, again for the medium model and again for the large. Then it
  runs the tests above as one large-model program, with `support.c` compiled
  by the same compiler. Last, it runs the compiler as it compiled itself:
  the two passes on a C file, and `c2` on an assembly file. Each of these
  must produce on the 286 exactly what it produced on this machine. The
  library is in `obj/nlib`, where
  `make -C usr/src/lib/libc/i286 TOOLS=native` puts it and where
  `tools/cc -ccom` looks for it. By default the same tools build every
  program in the root, with the libraries that their Makefiles build
  (`make -C usr/src`).
- `tests/as` has the system's assembler and NASM assemble the same files:
  one file with every instruction; the C library's assembly code, `ve`'s,
  and the system call stubs for each model; and what the compiler writes in
  each model for the programs of `tests/ccom`. `tests/as/objcmp.py` reads
  the object files from NASM and from the assembler, and reports where they
  differ. Each assembler also makes an image of the boot blocks
  (`nasm -f bin`, `as -b`), and the two images must be identical to the
  byte.
- `tests/pm` is a medium-model program that takes the place of the
  kernel's `main` and `trap`, linked with the kernel's own start-up
  (`usr/src/sys/i286`). It checks the descriptor tables, far calls between
  code segments, the far versions of the helper routines, that each kind of
  protection fault arrives as the right exception and can be returned from,
  memory above 1M, the clock interrupt and the 287.
- `tests/user` is two programs. A small-model program runs as a process in
  ring 3: it makes system calls, passes the kernel addresses it has no right
  to, and tries everything a process must not do. A medium-model program is
  the kernel under it, with the kernel's own entry and copy routines and a
  stand-in for `trap` and `syscall`. The medium-model program carries the
  small-model one as data.
- `tests/kernel` builds the kernel and boots it with a root file system
  made by `tools/mkfs.py`, which the kernel loads as its RAM disk. Its
  `/etc/init` is a test program. It tests files, the break, `fork`,
  `execve`, `vfork`, `wait`, pipes, signals, faults and a 287 error. It
  runs twelve
  processes at once in five slots, and 24 processes that together need more
  memory than the kernel has available, so that some are swapped out and
  back in. The test then boots five more times with the root file system and
  the swap area on IDE and SCSI hard disks ([disks](disks.md)). On these
  boots the test also reads and writes a partition directly and keeps files
  of 300K, and afterwards `tools/fsck.py` checks what the kernel left on the
  disk. Three of the five boot from the hard disk itself: the BIOS starts
  the boot block, which loads `/boot`, which loads `/unix`
  ([booting](boot.md)).
- `tests/libc` builds the C library and boots the kernel with a program as
  `/etc/init` that calls into each part of the library. The program is built
  for each of the three models. When the small-model one is done, it runs
  the medium-model one and then the large-model one. The large-model one has
  extra checks of its own: `malloc` over many segments, and `__huge`
  pointers. With `TOOLS_PROGRAMS=native`, the test does the same with the
  library and the program compiled by the system's own compiler. That
  compiler has no `__huge`, so its large-model program uses `SEGADDR` to go
  through its block of more than 64K.
- `tests/system` builds the kernel, `/boot`, the library, the programs and
  the root file system as for a real machine, and boots them from an IDE
  disk. The root is not marked clean, so `/etc/rc` has `fsck` check it and
  then starts the system again. On the first serial port, the test waits for
  `login:`, types `root`, gives the shell and then the C shell some
  commands, edits a file with `ex` and `vi`, and uses `tcsh`'s line editor.
  Then it logs in with the keyboard on two of the console's screens, edits
  with `vi` on one, and checks what the screens showed. Back on the serial
  port, it adds a user with `adduser`, and makes, checks and mounts a file
  system. It runs `ps`, `vmstat` and `iostat`, and looks in the log for what
  the kernel and `logger` wrote there. It fills a small file system so that
  the kernel complains, and reads the accounting with `lastcomm` and `sa`.
  It does arithmetic with `expr`, `awk`, `bc` and `dc`, and uses `egrep` and
  `make`. It has the system's `yacc` and `lex` turn `awk`'s grammar and
  scanner into C, which must be the same C that the build's own `yacc` and
  `lex` made. It pings the loopback interface and logs in over it with
  `telnet` as the new user. That user runs `ps`, `w` and `netstat`, gives
  `cron` and `at` each a job that must run as that user, and changes the
  full name and the password. The test then sets up the Ethernet interface,
  an emulated NE2000 on the emulator's own network, and pings the gateway.
  The host logs in over that network with telnet, sends a file each way, and
  edits with `vi` in a window of 200 by 80. Then the test halts the machine,
  and `tools/fsck.py` checks the disk ([the C library and
  programs](userland.md), [the console](console.md), [the
  network](network.md)).
- `tests/programs` boots the same system, with a file system of checks
  beside the root. Each check is a few lines for the shell and the output
  they must write, to the byte. Some test `sort`, `sed`, `diff`,
  `tar`, `patch`, `m4`, `compress` and the other programs that work on text
  and files. Others test `nroff`, which must format three of the manual's
  pages as the build did, and `man`; `tbl`, `eqn`, `refer`, `spell` and the
  other programs that documents go through; and `zic` and `zdump`, and
  `/usr/adm`'s `daily`, `weekly` and `monthly`. Others test `disklabel`,
  `fsck` and the older checkers, `dump`, `restor`, `rdump`, `gcore`,
  `chflags` and `fstat`, with a second disk to write labels, file systems
  and dumps on. The rest test `adb` on a program's core file, on the running
  program and on the kernel, and the games that can be played from a file.
  Then the test uses the programs that need a terminal: `more`, `man`,
  `script`, `lock` and `tset`; `battlestar`, `hack`, `backgammon`, `rogue`,
  `robots` and `hangman`; and `window`, `ve`, `less`, `jove`, `tip`, `qterm`
  and `tk`. Last, it stops the system with `shutdown` ([the C library and
  programs](userland.md)).
- `tests/network` boots the system with the Ethernet card and runs
  checks of the same kind. `finger`, `rsh`, `rcp`, `tftp` and `ftp` are
  tested against their daemons on the loopback interface, as a normal user
  and as the anonymous user. Other checks test `tcpd`'s rules and a
  connection it refuses; `nc`, `whois` and `traceroute`; and `rwhod`,
  `timed`, `ntpd` and `routed` on the Ethernet card, with the programs that
  query them, and `hunt` looking for a game there. For news, `inews` posts
  to a server on the host (`tests/network/nntpd.py`), and `newsetup` and
  `rn -c` find the articles there. `nntpd` serves news written by hand, with
  `nntpxmit` offering it articles and `nntpxfer` fetching articles from the
  host's server. Mail is sent, read, received by SMTP and fetched by POP3.
  Then root reads the news with `rn`, and uses `rlogin` with and without a
  password. Root also uses `talk` to talk to a user whom the host has logged
  in with `telnet`, and whom `comsat` tells about a new letter ([the C
  library and programs](userland.md#the-networks-programs)).
- `tests/crash` boots the system from a hard disk whose swap area has room
  for a dump, with `/etc/crash` a link to `/usr/crash`. In its kernel,
  `tools/kpatch.py` has pointed a system call that no program makes at a
  function that is in no segment. A program that makes that call faults the
  kernel. The kernel panics, syncs the disks, writes its memory to the swap
  area and restarts, and `/etc/rc` has `savecore` save the dump and the
  kernel. Then `reboot -d` takes a dump without a panic. For each dump, the
  following must match `expected`, or `expected-cross` for the cross
  compiler's kernel, whose stack differs: what `savecore` saved and wrote in
  `/usr/adm/shutdownlog`; the stack that `adb` finds in the dump, and the
  panic message; the processes that `ps` finds there; and the table sizes
  that `pstat` finds. The test does this on an IDE disk and on a SCSI disk
  on the Adaptec, and each disk's driver writes its own dump
  ([disks](disks.md#crash-dumps), [the C library and
  programs](userland.md#crash-dumps)).
- `tests/quota` boots the system with `/home` on a separate file system,
  marked `rq` in `/etc/fstab`, so that `/etc/rc` makes its quota file and
  turns its quotas on. A user, `quser`, has a home directory there. Root
  gives the user limits with `edquota`. The user writes past the soft
  limits, where the kernel warns, up to the hard limits, where the kernel
  refuses. The user then logs in three times, each login using up a warning,
  until the soft limits act as hard limits. Then the user removes files,
  which gives their space back. Root turns the quotas off, gives the user a
  file, has `quotacheck` count it, and restarts the system. What `quota`,
  `repquota` and the kernel print must match `expected` ([the C library and
  programs](userland.md#quotas)).
- `tests/mx` boots the system with `sendmail.MX` installed as
  `/usr/sbin/sendmail`, as its Makefile would install it. (The build makes
  `sendmail.MX` but does not install it.) Root has it deliver a letter
  locally, one by an alias that `newaliases` has just rebuilt, and one with
  the configuration frozen. Then root has `named` serve a domain whose relay
  has three MX records. The two preferred records name hosts that do not
  exist. `sendmail` sends a letter by SMTP, through the third, to its own
  daemon, which was started while the machine had another name. A letter for
  a relay that is not a host comes back at once. What these programs print
  must match `expected` ([the C library and programs](userland.md#mail)).
- `tests/slip` boots the system with `/etc/rc.conf` assigning COM2 to
  `sl0`. The other end of the line is the harness (`runtest.py --slip`). The
  harness sends back each packet with its source and destination swapped, so
  that the system talks to itself across the line. Root pings the far end,
  with packets that fit in one frame and packets that IP fragments, copies
  `sh` there and back with `rcp`, and runs a command there with `rsh`. The
  output must match `expected`, and neither `sl0` nor IP may count an error
  ([the network](network.md#slip)).
- `tests/lp` boots the system with 86Box's generic text printer on the
  parallel port (`runtest.py --lpt`), which saves what it prints as text.
  Root prints more than a page directly to `/dev/lp0`, and a file that
  contains a tab, a carriage return, trailing spaces and a form feed. Then
  it prints three lines and that file with `lpr`. What the printer printed
  must match `printed`, and what `lpq` and `lpc` print must match `expected`
  ([the console](console.md#the-parallel-port)).
- `tests/tape` boots the system from a SCSI disk with two of 86Box's tape
  drives on the same Adaptec (`runtest.py --tape`). One is an Archive Viper
  150, a QIC drive with 512-byte blocks, with a blank tape. The other is an
  Archive Python, a DAT drive with variable-length records, with a tape that
  the harness wrote: a tar archive and four records of different sizes. Root
  reads the DAT tape with `tcopy`, `tar` and `dd`. It writes two archives on
  the QIC tape, finds each again with `mt`, moves over blocks, and reads
  each file up to its file mark. It dumps a file system to the QIC tape and
  restores it onto another, with commands for the disk and the tape
  outstanding on the adapter at the same time. It writes the DAT tape with
  `ansitape` and reads it back, then does the same with `tar`. Last, it
  ejects the QIC tape. The output must match `expected`, and the host must
  find the archive written to the DAT tape
  ([tapes](disks.md#scsi-tapes-sysi286atstc)).
- `tests/uucp` boots the system with `/etc/uucp/L.sys` listing it twice. As
  `loop`, it is called by TCP, where `inetd` starts `uucpd`. As `ploop`, it
  is called over a direct line that is a pty, with a `uucico` at the other
  end. So the system calls itself with both of UUCP's protocols, `t` and
  `g`. By TCP, root queues a file and a program to send, with a letter by
  `uux` to `rmail`. By the pty, it queues a program to send and a file to
  fetch. It runs `uucico` for each, and then `clean.daily`, as `daily` does.
  What arrived, and what `uuname`, `uusnap` and `uulog` print, must match
  `expected` ([the C library and programs](userland.md#uucp)).
- `tests/fortran` boots the system with Fortran programs in `/root`, which
  root compiles with `f77` and runs. They test control flow, arithmetic,
  subprograms in two files, characters and files. One is in Ratfor, and one
  is compiled both as written and as `struct` rewrites it. `efl` translates
  upstream's tests. What they print must match `expected`, which was worked
  out from the programs, because there is no other Fortran compiler to
  compare with. Also, what `f77 -O -S` makes of `libU77`'s `ioinit.f` must
  be `tools/build/ioinit.s`, which is what the build on this machine is
  given in its place. When it differs, the test puts the system's version in
  `obj/tests/fortran` for `tools/build` ([the
  toolchain](toolchain.md#fortran)).
- `tests/pascal` boots the system with Pascal programs in `/root`, which
  root translates with `pi` and runs. `px` runs the programs that test
  control flow, and arithmetic including how numbers are written out. `pix`
  runs the programs that test sets, arrays, records and pointers. Other
  programs test files, and the input as an object that runs itself; Berkeley
  Pascal's own built-in routines; and each error that `px` finds, with the
  calls it occurred in. `pxp` pretty-prints a program, both plain and with
  how often each part ran. What they print must match `expected`, which was
  worked out from the programs and from how `px` prints ([the C library and
  programs](userland.md#pascal)).
- `tests/prof` boots the system with a C program and a Fortran program in
  `/root`. Root compiles them with `cc -p` and `f77 -p`, runs them, and
  reads what they leave in `mon.out` with `prof`. The number of calls to
  each of some functions must match `expected`. The times are not compared;
  the test only checks that the function that takes the most time had some
  ([profiling](userland.md#profiling)).
- `tests/bench` boots the system and runs `bench`, this port's benchmark.
  The harness times each test by the marks `bench` writes, and samples where
  the processor is executing. The suite prints how long each test took and
  leaves `tools/kprof.py`'s report of where the time went. It is run for
  those results, and to compare one build with another. It fails if `bench`,
  the timing or the profile does not work. It also tries `top`, `tracebuf`
  and `sysctl` along the way, and fails if any of them does not work
  ([performance](performance.md)).
- `tests/vt` tests the console's terminal emulator, which touches no
  hardware. The emulator is built with the C compiler of the machine the
  system is built on, and runs there. The test checks what each sequence
  leaves on the screen, where it leaves the cursor and what the terminal
  answers, against what a VT102 would do.
- `tests/ve` tests the editor `ve`, built on the same machine in the same
  way, from the same sources as the system's `ve`. It uses the system's
  termcap library, and `tests/ve/host` for what `ve` gets from the 286:
  segments, which come from `malloc`; copying between segments; and the
  terminal, of which there is none. The file that `ve`'s blocks go to can be
  made to fill up (`VEFULL`). Each check in `tests/ve/checks` types keys at
  `ve` and gives what it must leave in a file or on the screen. `check.py`
  works out the screen from what `ve` wrote, as a terminal would. Whether
  `ve` runs on the system is for `tests/programs` to show.

### Running suites

`tests/run.sh` runs suites and prints one line for each run as it ends:
PASS or FAIL, how long it took, its log, and the system's serial output.
It runs them one at a time, or with `-j N` up to N at once. With `-j` it
first builds the system once for each `-t`, as a run named `build`, and
the suites skip their own build, which would rewrite `obj/root/root.fs`
while another suite copies it. Each machine keeps one of the host's
processors busy. `tests/self/changed.sh` runs three machines of its own,
so run it by itself. `run.sh` sets up the toolchain's `PATH` itself. It
refuses to start while another run or a build is in progress, because
builds share `obj/root/root.fs`. It warns if the source tree changed
during a run.

```sh
sh tests/run.sh programs                  # the native build, the default
sh tests/run.sh -t both programs network  # native, then cross
sh tests/run.sh -j 3 -t both ccom libc programs system network pkg
sh tests/run.sh 'self/progs.sh new'       # a script with its arguments
ONLY=kermit-transfer sh tests/run.sh -t both programs
```

`ONLY` names some checks of `tests/programs` or `tests/network`, separated
by spaces or commas. Only those checks run, and the steps at a terminal are
skipped, so a run takes only as long as the boot and those checks.
`tests/network` always runs its `setup` check too, which brings the network
up.

### A system image for a SCSI card

`tools/card.py` makes the image a real machine boots from a card in a
SCSI disk emulator, such as a ZuluSCSI, and writes it to the card:

```sh
python3 tools/card.py /Volumes/CARD/HD0_2.11BSD.hda
```

1. It copies the card's image to `obj/card` as a backup.
2. It builds the system with its own tools.
3. It makes a 128 MB image: the root on `a`, swap on `b`, and the
   sources on `d`, mounted on `/usr/src`. The root has a record of each
   of the system's packages ([pkg](pkg.md#the-systems-packages)), made
   from this build, so `pkg upgrade` installs their fixes and the next
   release. Their version is the release the build is or follows, as
   `git describe` names it: `0.5-12-gabc1234`, twelve commits after
   v0.5, comes after v0.5's fixes and before v0.6.
4. It carries over the machine's own files from the card's image:
   settings in `/etc/rc.conf`, accounts and groups, and files the
   machine changed or added, such as those under `/home`.
5. It checks the image, writes it to the card, compares the copy, and
   ejects the card.

It keeps the root of the build it wrote, as the build made it, before
anything was carried into it, as `obj/card/base.fs`. Next time, a file that
differs from that root, or that the root lacks, is one the machine changed.
If the new build changed the same file, the new build's copy is put beside
the machine's as `FILE.new`. `obj/card/report.txt` lists what was carried
over. With `--no-write`, it only makes `obj/card/new.hda`. With
`--from IMAGE`, it takes the machine's files from `IMAGE`, such as one of
its backups, in place of the card's image. The comment in the script gives
the rules in full.

### Which test a change wants

Run the smallest test that covers the change; run all of them for a release.
The times are from single runs with an 86Box that has the automation socket.

| Change | Test | Time |
|---|---|---|
| one program | its own disk, below | 1 minute |
| the C library | `tests/libc`, with a check of what changed | 1 minute |
| the C library, as linked into each program | `tests/programs`: the build links every program again, then its checks run | 8½ minutes, 5½ of them for the build |
| `login`, the shells, `telnetd`, `vi`, `top` | `tests/system` | 1¼ minutes, 6½ when the build rebuilds every program |
| a header, or the tools every program is built with | the build that `tests/programs` or `tests/system` starts with, which rebuilds everything | 7 minutes |
| a Makefile, a large source, the compiler or the other tools | `tests/self/changed.sh` | |
| a panic, the disk drivers' dump routines, `savecore`, `adb -k`, `ps -k`, `pstat -k` | `tests/crash` | 3½ minutes |
| quotas, in the kernel or in the programs | `tests/quota` | 2½ minutes |
| UUCP, its programs or its files in `/etc` | `tests/uucp` | 2¼ minutes |
| `f77`, its libraries, `ratfor`, `struct` or `efl`, or what `c1` does for Fortran | `tests/fortran` | 3¼ minutes, 8½ when the build rebuilds every program |
| `pi`, `px`, `pix`, `pxp` or `eyacc` | `tests/pascal` | 3 minutes, 8¼ when the build rebuilds every program |
| `cc -p`, `mcrt0.o`, the monitor, `libc_p.a` or `prof` | `tests/prof` | 3 minutes, 8¼ when the build rebuilds every program |
| SLIP, `slattach`, or the serial port driver | `tests/slip` | 3½ minutes |
| the parallel port driver, or `lpr` and `lpd` printing to it | `tests/lp` | 2 minutes |
| the SCSI tape driver, `mt`, `tcopy`, `ansitape`, or `dump` and `restor` on a tape; the Adaptec driver, with `tests/kernel` for the disks | `tests/tape` | 3 minutes |
| `sendmail.MX`, or what `sendmail.cf` does with mail for another machine | `tests/mx` | 2½ minutes |
| `pkg`, or the tools that make packages and lists | `tests/pkg`, then `ONLY=pkg` of `tests/programs` | 5 seconds; 3 minutes |
| the system's packages (`tools/pkg-base.py`), `buildmini`, or the miniroot's programs | `tests/pkg`, then `tests/netinstall` | 2½ minutes; 6½ minutes |

The build on this machine makes the same files that the system makes from
the same Makefiles, identical to the byte, except for the few files that
`tests/self/differs` names, which contain the time they were made. Only the
system itself can show what its tools cannot do within their 64K segments,
and what its `sh` and `make` do differently; `tests/self/changed.sh` is for
that.

One program can be tried on a disk of its own. Compile it with the cross
compiler as its Makefile would, put it in its place in the cross build's
root (`make -C usr/src root TOOLS=cross` writes `obj/build/root.proto`), and
boot. A disk made this way is clean, so `/etc/rc` does not check it.

```sh
. tools/env.sh
tools/cc -O -Dunix=1 -DBSD2_11=1 -D__BSD2_11__=1 -o prog usr/src/ucb/prog.c
sed "s|^\(f /usr/ucb/prog [^ ]*\) .*|\1 $PWD/prog|" obj/build/root.proto > root.proto
python3 tools/mkfs.py -s 24000 root.proto root.fs
python3 tools/mkdisk.py -p -g 977,5,17 -b obj/nstand/hdboot.bin \
    -m obj/nstand/mbr.bin sys.img a=root.fs b=swap:4000
tests/harness/runtest.py --hd sys.img,977,5,17,xtide \
    --type "login: " root --type "# " 'prog; echo "@ex""it 00"' --boot prog
```

The emulator is [86Box](https://github.com/86Box/86Box), set up as an
AT-compatible 286 with a 287 and one wait state (`tests/harness/86box.cfg`).
It emulates a real 286, which faults on anything a 286 lacks. `EMU=qemu`
uses `qemu-system-i386` instead, which proves less: it runs 386
instructions, and it does not enforce segment limits or the write protection
of code segments. `tests/pm` checks all three, so it refuses to run under
QEMU.

With `CPU=486` in the environment, the same machine has IBM's 486SLC3 at
100 MHz in place of the 286 (`tests/harness/86box-486.cfg`), which does the
same work in less than half the time. It is for the tests of what the system
builds from itself (`tests/self/changed.sh`, `split.sh`), which compare
bytes. It is not for any test that is meant to show that a 286 runs the
system.

With `CPU=fast`, the same machine has a 286 at 25 MHz, the fastest 286
86Box has, with no wait states and 86Box's fast timer chip
(`tests/harness/86box-fast.cfg`). 86Box gives the PS/2 no highest speed,
and keeps it. It is still a 286, which faults on anything a
286 lacks, so it is for any test but those that time the system
(`tests/bench`, [performance](performance.md)). Where a suite waits on
the machine more than it waits on typed steps it gains most: `tests/system`
took 46 seconds instead of 73. The harness runs 86Box unpaced either way:
the speed sets how much emulated time the work takes, and so how much of
the host's time goes on what 86Box does each emulated second, the clock,
the devices and the screen. The exact timer chip, which 86Box gives a 286,
steps each of its 1.19 million counts a second, and took more of the
host's time than the 286 did.

With `CPU=at`, the machine is the one a release ships: a GW-286CT GEAR,
an AT clone with the C&T SCAT chipset, at 25 MHz with a 287 and 16 MB
(`tests/harness/86box-at.cfg`, [releases](release.md)). Each machine's
CMOS memory is the file in `tests/harness` named for it, here
`gw286ct.nvr`. `--fda` and `--fdb` work only on the PS/2, whose CMOS
memory `runtest.py` knows how to change for them.

`runtest.py` works with a released 86Box, which opens a window and runs in
real time. It works better with an 86Box built with the automation socket, a
build option in 86Box's source that no release has turned on at the time of
writing. With such a build there is no window, the helper-routine tests take
3 seconds instead of 23, and for a test that gives no result, `runtest.py`
shows the machine's screen and where it was executing. To build one, follow
86Box's own build instructions with one option added:

```sh
cmake -S . -B build/automation --preset regular -D AUTOMATION=ON
cmake --build build/automation
```

Then set `BOX86` to the program, or link the application as
`toolchain/86Box.app`. `doc/specifications/automation.md` in 86Box's source
describes the socket. Adding `-D GDBSTUB=ON` gives a second build for
debugging, which waits for a GDB client before it runs.
