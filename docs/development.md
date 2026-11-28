# Building and testing

The toolchain and why it was chosen, how the system is built, the
reference material, the tools and the tests.

## Layout

| path | what | in git |
|------|------|--------|
| `usr/src/` | the 2.11BSD source tree, at its real path | yes |
| `usr/src/sys/` | the kernel; `sys/`, `h/`, `net*/` are machine-independent, `pdp*/` and `mdec/` are the PDP-11 | yes |
| `usr/include/` | the system's headers; mostly links into `usr/src/sys` | yes |
| `sys` | link to `usr/src/sys`, as on the running system; the links in `usr/include` go through it | yes |
| `tools/` | host-side tools (below) | yes |
| `tests/` | tests that boot in an emulator (below) | yes |
| `docs/` | our notes | yes |
| `LICENSE`, `COPYRIGHT` | the port's license, and whose each part of the tree is | yes |
| `reference/MANIFEST` | what third-party material we use, where it comes from, checksums | yes |
| `reference/upstream/` | the install tape, patches, setup guide | no |
| `reference/manuals/` | Intel, IBM, Adaptec and DEC manuals; Ralf Brown's Interrupt List | no |
| `reference/prior-art/` | MINIX, RetroBSD, DiscoBSD, ELKS, Coherent sources | no |
| `reference/toolchain/` | the cross-compiler's distribution archive | no |
| `toolchain/` | the installed cross-compiler | no |
| `obj/`, `images/`, `vm/` | build output, disk images, emulator state | no |

Where the 286 code goes, beside its PDP-11 counterpart in each case:

| new | beside | holds |
|-----|--------|-------|
| `usr/src/sys/i286/` | `pdp/` | startup, traps, system calls, copy routines, segments, switching between processes, signals, the 287, the clock, the console on the display, a RAM disk; the calls between the kernel and the network, and the network's side of them ([the network](network.md)) |
| `usr/src/sys/i286at/` | `pdpuba/` | AT-bus drivers: the Adaptec SCSI adapter and its disks, the AT disk controller (IDE), the PC partition table, and the diskette controller; the serial ports, the keyboard, and the console's VT102 terminal emulator ([the console](console.md)) |
| `usr/src/sys/i286if/` | `pdpif/` | network interfaces: the NE1000 and NE2000 and the cards that copy them ([the network](network.md)) |
| `usr/src/sys/i286stand/` | `pdpstand/`, `mdec/` | what loads the kernel: for a hard disk its first sector, the boot block and `/boot`; a diskette's boot block, and the boot sector of a diskette with no file system; the Makefile the system makes them with, after `pdpstand`'s, and `GNUmakefile`, which makes them where the system is built: `make -C usr/src/sys/i286stand` builds them in `obj/nstand` |
| `usr/src/sys/conf/PC` | `conf/GENERIC` | the configuration of the kernel the system is built with, from which `config` writes `sys/PC` ([configuring the kernel](#configuring-the-kernel)) |
| `usr/src/sys/PC/` | `GENERIC/` | what `config` wrote: the devices' counts, `param.c`, the Makefile the system makes the kernel with, and `GNUmakefile`, which makes it where the system is built: `make -C usr/src/sys/PC` builds `obj/nPC/unix` |
| `usr/src/lib/libc/i286/` | `lib/libc/pdp/` | libc's machine-dependent part, with the Makefiles the system makes it with, and `GNUmakefile`, which builds the library from it and the tree's portable C where the system is built: `make -C usr/src/lib/libc/i286` makes `obj/nlib/s/libc.a` |
| `usr/src/GNUmakefile`, `tools/build/` | `usr/src/Makefile` | what has the system's Makefiles make it where the system is built, as `make build` makes it on the system: the system's commands as this machine has them, a root of their own to install in, and `etc`'s `distribution`; `make -C usr/src root` makes the libraries, the programs, the manual and the root file system, `obj/root/root.fs` ([the C library and programs](userland.md)) |

The kernel picks its machine through the link `usr/src/sys/machine`, which
points at `pdp` upstream and at `i286` here, as does `usr/include/machine`.

Assembly is NASM syntax, in files ending `.s` as elsewhere in the tree.

## Toolchain

The system is built by its own compiler, assembler and linker
([the compiler](toolchain.md)), compiled for the machine it is built
on by that machine's C compiler. It is built as well by a cross
compiler, Open Watcom v2, which runs on Linux (x64, arm64) and macOS
(x64, arm64), with NASM for the assembly: `TOOLS=cross` to `make`. That
was the first way, it is kept working, and the tests build things
with it.

```sh
tools/fetch-reference.py toolchain   # the archive, about 150 MB
tools/install-watcom.sh              # unpack this host's build into toolchain/
. tools/env.sh                       # wcc, wasm, wlink, wlib, wdis on PATH
```

The build also uses the C compiler of the machine it runs on, `cc`, for
the tree's own `yacc` and `lex`, which make the parsers and scanners of
the system's programs, for the tree's `nroff`, which formats the manual
([the C library and programs](userland.md)), and for `tests/vt`.

Why Open Watcom, from compiling test code and 448 unmodified files of this
tree with each candidate (November 2026):

- It has the large and huge memory models, where pointers are far by
  default, so an existing program gets several data segments without source
  changes. gcc-ia16 stops at the medium model: one data segment, and
  anything outside it needs `__far` on every pointer.
- It generates 287 instructions in line. gcc-ia16 calls a software routine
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

- It cannot run on the 286, so the system does not compile itself. None of
  the compilers small enough to run there (pcc, ACK, C86, the Fuzix
  compiler, bcc) has far data today. A native compiler is a later project.
- Objects are OMF and the assembler takes Intel syntax; nothing of the
  tree's own `as`, `ld`, `ar`, `nm` or a.out format carries over unchanged.
- It is stricter than the tree's compiler. About one file in seven fails
  as distributed, mostly old-style definitions that disagree with a
  prototype and functions that mix `return;` with `return x;`. gcc-ia16
  rejects about as many.

Flags that worked in those trials: `-2` (286 instructions), `-fpi87 -fp2`
(in-line 287), `-ecc` (arguments on the stack, caller removes them, which
old-style calls with mismatched argument counts depend on), `-s` (no stack
probes), `-zl -zls` (no references to Open Watcom's libraries), `-ms`,
`-mm`, `-ml`, `-mh` for the memory model, and `-Drestrict=` because the
headers use `restrict` while other files use `inline` as an identifier.
One the trials did not show the need for: `-j`, which makes a plain `char`
signed. Open Watcom's is unsigned unless told, the tree's code keeps
negative numbers in them, and nothing fails to compile either way.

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

That is the system's own tools' work. The third runs the Makefiles of
`usr/src` as `make build` and `make installsrc` run them on the system,
with this machine's make, in a copy of `usr/src` in `obj/nbuild`, where
what they make is kept from one build to the next; what `make install`
would put in the system's root it puts in `obj/nbuild/dest`, and each
program with its symbols in `obj/nbuild/syms` (`tools/build/build.sh`
says how). With `TOOLS=cross` each `make` has the cross compiler do the
same, in `obj/PC`, `obj/stand` and `obj/build`, and the root is made of
those: the cross compiler compiles the programs, which are linked with
libraries of its objects that the libraries' own Makefiles make of
them, and the root has the libraries and the compiler of the system's
own tools, which make programs on it. `f77`, `efl`, `struct`, `prof`
and Pascal's programs are the system's own tools' work too: their C is
older than the cross compiler takes, and `px` is of the system's
assembler; and an object a Makefile compiles in the root as it
installs, as `learn`'s `getnum.o`, is for the system's linker
(`tools/build/native.py`).

The last makes a bootable image of a 40 MB IDE disk with the root and
2 MB of swap. The root file system is 24 MB, with 16 MB in it;
`make root ROOTSIZE=` makes it larger, and `ROOTDISK=sd0` makes it for a
SCSI disk, whose image `mkdisk.py -t scsi` makes; `KERNEL=` and
`STAND=` name another kernel, or directory of `/boot` and the boot
block, than those of the build. [Booting](boot.md) and
[disks](disks.md) say more, and [the root file
system](userland.md#the-root-file-system) what is in it.

### Configuring the kernel

The kernel is configured as 2.11BSD's is
(`usr/doc/2.10/setup.2.10/4.t`): a file in `usr/src/sys/conf` describes
the machine, a name and a value to a line, and the script `config`
there writes from it a directory of `usr/src/sys` with the file's name,
where the kernel is made. `PC` is the file of the kernel the system is
built with, and the repository has `sys/PC` as `config` writes it, as
upstream has `GENERIC`. A kernel of one's own:

```sh
cd usr/src/sys/conf
cp PC MINE                          # and change MINE
sh config MINE                      # ./config MINE on the system
make -C ../MINE                     # obj/nMINE/unix, here
```

The file gives the clock's rate, `MAXUSERS`, which sizes the tables of
processes, files and inodes, the most buffers, the slots
([processes](processes.md#slots-the-user-structure-and-kernel-stack)),
`UCB_METER`, and a count of each device: `NWD` IDE disks, `NSD` SCSI
disks, `NST` SCSI tapes, `NFL` diskette drives, `NRD` disks in memory, `NCOM` serial
ports, `NLP` parallel ports, `NNE` NE1000s and NE2000s, `NSL` SLIP
interfaces, `NPTY` pseudo-terminals. A driver whose
count is 0 is nothing in the kernel, and its places in the device
switches are `nodev` (`sys/i286/conf.c`), as 2.11BSD has it. A kernel
of the IDE disks, the console and the serial ports alone is 196,475
bytes, where `PC`'s is 222,562, and starts the system from its disk.

`config` writes there a header of each count, `param.c` from
`conf/param.c`, and the Makefile: the options, and after them
`conf/Make.nsunix`, beside which it puts `Make.sys`, `Make.net`,
`Make.i286`, `Make.i286at` and `Make.i286net`, which compile the
objects of their directories there. It puts `conf/Make.host` there as
`GNUmakefile`, which GNU make reads before the Makefile, and which
makes the same kernel here, in `obj` under the directory's name (`n`
before it for the system's own tools). That runs `config` again first,
in `obj`, and stops if what it writes is not what the directory has:
when the file has changed, `config` is to be run. The PDP-11's files
of `conf`, its `GENERIC` and its templates, are as upstream has them,
and `config` refuses a PDP-11's file.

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

2.11BSD's own papers are the documentation for the code we keep. They are
on the tape rather than in git; after a fetch,
`tar xf reference/upstream/PL500/tape/file6 -C reference/upstream/PL500/usr doc`
unpacks them as troff source. The ones that matter here:

| under `reference/upstream/PL500/usr/doc/` | what |
|------|------|
| `2.10/kchanges.2.11`, `kchanges.2.10`, `setup.2.11` | what the 2.11BSD kernel changed, and how the system is set up |
| `2.10/ovpap`, `ovtutorial` | how overlays work, in the kernel and in user programs |
| `2.10/assembler` | the PDP-11 assembler `sys/pdp/*.s` is written in |
| `smm/02.config` | kernel configuration |
| `smm/14.fastfs`, `smm/15.net` | the file system and the networking implementation |
| `smm/19.porttour` | a tour of the portable C compiler |

The driver also knows the AHA-1542CP, the Plug and Play member of the
1540C series. Its guide says it also runs in machines without Plug and
Play, at the settings on its switches and in SCSISelect (defaults: port
330h, IRQ 11, DMA 5), so the 1540C technical reference describes what the
driver talks to.

## Tools

| tool | does |
|------|------|
| `tools/fetch-reference.py` | fetches `reference/` from the manifest |
| `tools/install-watcom.sh` | installs the cross-compiler for this host into `toolchain/` |
| `tools/env.sh` | sourced, puts the toolchain on `PATH` |
| `tools/cc286`, `tools/cc286.h` | compile one C file with the system's memory model and calling convention |
| `tools/cc` | compiles and links programs against the C library, as `cc` would; with `-ccom`, by the system's own compiler, assembler and linker ([toolchain](toolchain.md)) |
| `tools/ncc` | compiles one file with the system's own preprocessor, compiler and assembler, as built for this machine |
| `tools/ar.py` | makes a library of the system's objects with its table of contents, as `ar` and `ranlib` do |
| `tools/ccproto.py` | lists `/usr/include` for the root file system |
| `tools/commonize.py` | gives an object's uninitialized variables common storage, as the tree's C expects |
| `tools/mkerrlst.py` | makes `/etc/syserrlst`, the system's error messages |
| `tools/strfile.py` | makes `fortune`'s table of fortunes, as `strfile -r` does |
| `tools/initdeck.py` | packs `monop`'s cards, as `initdeck` does |
| `tools/setfiles.py` | makes `phantasia`'s files of characters and of the grail, as its `setfiles` does when it is installed |
| `tools/mkpasswd.py` | makes `/etc/passwd` and the password database from `master.passwd`, as `mkpasswd -p` does |
| `tools/mkaliases.py` | makes the database of `/etc/aliases`, as `newaliases` does |
| `tools/build/` | has the system's Makefiles make it here: `build.sh`, which `make -C usr/src` runs, and the system's commands as this machine has them, the C compiler and the rest, each of which puts what `make install` installs in a root of its own and says how the system's would have it, its mode, owner and group (`proto.py` lists that root for `mkfs.py`) |
| `tools/ne2aout.py` | turns the linker's output into the system's executable format; `--dump` prints one |
| `tools/mkfd.py` | makes a bootable diskette image from an executable, with a file system image for the kernel's RAM disk if wanted |
| `tools/mkfs.py` | makes a file system image from a list of files, with their modes, owners and groups |
| `tools/mkdisk.py` | makes a hard disk image: a partition table or none, a label, partitions, and the sectors that boot it |
| `tools/fsck.py` | checks a file system in an image without changing it, prints a file from it, or lists what is in it |
| `tools/card.py` | builds a new system image for a SCSI card emulator (ZuluSCSI, BlueSCSI) and writes it to the card, keeping the machine's own files from the image the card had: one command, below |
| `tools/kpatch.py` | changes a variable in an executable file, or a word of one, by name |
| `tools/kprof.py` | says where the system spent its time: the functions, in the kernel and in programs, that the samples `runtest.py --profile` took of the emulated processor fell in |
| `tools/strip.py` | copies an executable file without its symbol table, as `strip` leaves one: the programs in the root file system are such copies, unless it is made with `STRIP=no` |
| `tools/farlint.py` | looks for far pointers that kernel code truncates without the compiler noticing |
| `tools/lmlint.py` | looks a program over before it is made large-model: a `0` for a pointer or a pointer for an `int` where no prototype says which, a function that returns a pointer called undeclared, and arguments that differ in number from the definition |
| `tools/preflight.py` | looks a program over before it is built: what the compiler rejects, calls that disagree with a definition in another file or in the library, lines that match what has gone wrong before, and whether it links and how large it is |
| `tools/netcheck.py` | looks in the kernel's objects, either compiler's, for calls and references between it and the network that do not switch the data segment; run at every link |
| `tools/layouts.py` | compares how the two compilers lay out each structure and union of the headers and of the programs' sources, in each model; and the host tools' structures with both compilers' (`tests/layouts`) |
| `tools/untap.py` | splits a SimH `.tap` tape image into its files |
| `tools/tar2git.py` | commits tar archives to a branch without unpacking them |
| `tools/import-upstream.sh` | rebuilds the `upstream` import from the tape, to check it |

## Tests

Tests run real 286 code in an emulator. `tests/harness/runtest.py` puts a
program on a diskette image behind the boot sector
(`usr/src/sys/i286stand/fdboot.s`), boots it, prints what it wrote to the
serial port and takes the `@exit` line it ends with as the result. It can
also give the machine a hard disk, and a second one on the same
controller, boot from the first with no diskette, type
at the serial port, type on the keyboard once the screen shows a
prompt, let the system start the machine again, and give the machine an
NE1000 or NE2000 on a network of the emulator's own, with the host able
to telnet to it there, as a terminal of a type and window size given.

```sh
. tools/env.sh
tests/crt/run.sh        # the compiler's helper routines: 5,161 checks
tests/pm/run.sh         # the kernel's start-up and trap entry: 54 checks
tests/user/run.sh       # a process in ring 3: 58 checks
tests/kernel/run.sh     # the kernel, with a test program as init, booted
                        # six times: 82 checks, then 98 on each of five
                        # disks
tests/libc/run.sh       # the C library, with a test program as init: 74
                        # checks in the small model, 74 in the medium
                        # and 84 in the large
tests/ccom/run.sh       # the system's own C compiler, run here: 1781
                        # checks of the code it generates, as it is and
                        # again as c2 improves it; 59 by a program it
                        # compiled, in the small model and the medium,
                        # and 62 in the large, that the system's
                        # assembler and linker made; the 1781 again in
                        # the large model, run on the system; and the
                        # compiler's two passes and c2 as it compiled
                        # them, run there too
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
tests/disk/run.sh       # the system making a disk, as upstream has one
                        # made: a label, a dump of its root restored,
                        # the boot block and its sources on a second
                        # drive, which must have what the system has,
                        # and start it, alone and from the first
                        # disk's /boot (wd(1))
tests/as/run.sh         # the system's assembler against NASM: 455
                        # files that both are to make the same of, the
                        # kernel's assembly and the boot blocks among
                        # them (no emulator)
tests/preflight/run.sh  # tools/preflight.py, on two files with one of each
                        # thing it looks for (no emulator)
tests/layouts/run.sh    # the host tools that write the system's
                        # structures in files, mkfs.py and the rest:
                        # each laid out as both compilers lay it out
                        # (no emulator)
tests/bench/run.sh      # how fast the system is: its benchmark, each
                        # of 18 tests timed by the system's clock and by
                        # the emulator's, and a profile of each; fails
                        # only if the measuring does
tests/network/run.sh    # the network's programs, on the system booted to
                        # multi-user with an emulated NE2000: 45 checks,
                        # of ftp, rsh, rcp, tftp, finger, tcpd, nc, the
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
                        # rcs: 189 checks,
                        # each a few lines for the shell and what they
                        # must write,
                        # and more, man, script, lock, tset, six games,
                        # window, ve and shutdown at a terminal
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
                        # the system is built on: 302 checks
tests/ve/run.sh         # the editor ve, built for that machine too: 115
                        # checks, of what it makes of a file and of
                        # the screen it draws (no emulator)
```

The tests that boot the system as a machine has it, `tests/system`,
`tests/network`, `tests/programs`, `tests/crash`, `tests/quota`,
`tests/mx`, `tests/slip`, `tests/lp`, `tests/tape`, `tests/uucp`,
`tests/fortran`, `tests/pascal`, `tests/prof`, `tests/bench`,
`tests/libc` and `tests/ccom` with `self.sh`, boot either build of it:
with `TOOLS=cross` the cross compiler's, and with `TOOLS=native` the
system's own compiler's, assembler's and linker's throughout, the
kernel, the libraries, every program on the disk and the boot programs
(`tests/harness/system.sh`). Without it they boot the default build,
the system's own tools', which is one line of that file. `TOOLS_KERNEL`,
`TOOLS_PROGRAMS` and `TOOLS_BOOT` choose for the kernel, the
programs and the libraries, or `/boot` and the boot blocks, alone:
each is `native` or `cross`, as the Makefiles' `TOOLS` is. Each case is in a
directory of its own in `obj/tests`, the suite's name for the cross
compiler's and with `-n` after it for the system's own tools', or
`-n` and `k`, `p` and `b` for the parts that are theirs when not all
are (`-nk`, `-np`, `-nkp`), so that one can be compared with
another, as `tests/bench`'s `BASE` does. The four that boot a program
of their own take the same switches: `tests/crt` and `tests/user`'s
process are programs, `tests/pm` and `tests/user`'s other half a
kernel, and `tests/kernel` has the kernel, its test programs and the
boot programs each as the switches say (`tests/crt` in `obj/tests/crt-n`,
and so on).

- `tests/crt` is a small-model program in real mode, built through the
  normal path (`cc286`, `wlink`, `ne2aout.py`) behind the start-up code in
  `tests/harness/start.s`; or by the system's own tools (`tools/ncc`,
  `as`, `ld -real`).
- `tests/ccom` is another, whose tests are compiled by the tree's own
  compiler, `usr/src/lib/ccom`, with the second pass for the 286,
  `usr/src/lib/ccom/i286`. Both passes are built for the machine the
  system is built on and run there by `tools/ncc`. What checks each
  value, `support.c`, is compiled as the harness compiles a program:
  by the same compiler, or with `TOOLS_PROGRAMS=cross` by the cross
  compiler, NASM then assembling what the tests' compiler wrote and
  the cross tools linking it, which tests the two compilers' calling
  conventions against each other. `REF=1` compiles the tests with the
  cross compiler too, to check a test. `t_nd.c` is compiled with `-nd=ND`, so that its DS is not SS,
  as the kernel's network's is not, and `nd.s` sets its DS as it is
  entered and gives the checks theirs back. The tests are run twice: as the two passes leave them, and
  with `tools/ncc -O`, which has `c2` improve the code
  (`usr/src/lib/c2/i286`); everything else the compiler makes is made
  with `-O`. It ends by booting the kernel with programs that are the
  system's own tools' work throughout, compiled, assembled and linked
  by them (`tools/cc -ccom`) with the C library as they made it: an
  `/etc/init` that runs one program built for the small model, again
  for the medium and again for the large, then the tests above as one
  program of the large model, with `support.c` compiled by the same
  compiler, and then the compiler as it compiled itself, the two
  passes on a C file and `c2` on a file of assembly, each of which is
  to make there exactly what it made here.
  The library is in `obj/nlib`, where `make -C usr/src/lib/libc/i286
  TOOLS=native` puts it and `tools/cc -ccom` looks for it. The same
  tools make every program of the root by default, with the
  libraries their Makefiles make (`make -C usr/src`).
- `tests/as` has the system's assembler and NASM assemble the same
  files: one with every instruction, the C library's assembly, `ve`'s
  and the system call stubs for each model, and what the compiler
  writes in each for
  the programs of `tests/ccom`. `tests/as/objcmp.py` reads NASM's
  object and the assembler's and says where they differ. The boot
  blocks each makes an image of (`nasm -f bin`, `as -b`), which are to
  be the same to the byte.
- `tests/pm` is a medium-model program that takes the place of the
  kernel's `main` and `trap`, linked with the kernel's own start-up
  (`usr/src/sys/i286`). It checks the descriptor tables, far calls between
  code segments, the far versions of the helper routines, that each kind of
  protection fault arrives as the right exception and can be returned from,
  memory above 1M, the clock interrupt and the 287.
- `tests/user` is two programs. A small-model one runs as a process in
  ring 3: it makes system calls, passes the kernel addresses it has no
  right to, and tries everything a process must not do. A medium-model
  one is the kernel under it, with the kernel's own entry and copy
  routines and a stand-in for `trap` and `syscall`; it carries the first
  as data.
- `tests/kernel` builds the kernel and boots it with a root file system
  made by `tools/mkfs.py`, which the kernel loads as its RAM disk. Its
  `/etc/init` is a test program: files, the break, `fork`, `execve`,
  `vfork`, `wait`, pipes, signals and faults, twelve processes at once in
  five slots, and 24 processes that need more memory between them than
  the kernel has been left, so that some are swapped out and in.
  It then boots five more times with the root file system and the swap
  area on a hard disk, IDE and SCSI ([disks](disks.md)), where the
  test also reads and writes a partition directly and keeps files of
  300K, and afterwards `tools/fsck.py` checks what the kernel left on
  the disk. Three of the five boot from the hard disk itself: the BIOS
  starts the boot block, which loads `/boot`, which loads `/unix`
  ([booting](boot.md)).
- `tests/libc` builds the C library and boots the kernel with a program
  that calls into each part of it as `/etc/init`. The program is built
  for each of the three models; the small one runs the medium one and
  then the large one when it is done, and the large one has checks of
  its own, of `malloc` over many segments and of `__huge` pointers.
  With `TOOLS_PROGRAMS=native` it does the same with the library and the
  program compiled by the system's own compiler, whose large-model one
  goes through its piece of more than 64K with `SEGADDR`, having no
  `__huge`.
- `tests/system` builds the kernel, `/boot`, the library, the programs and
  the root file system as for a real machine, and boots them from an IDE
  disk, whose root is not marked clean, so that `/etc/rc` has `fsck`
  check it and starts the system again. It waits for `login:`, types
  `root`, gives the shell and then
  the C shell some commands, edits a file with `ex` and `vi`, uses
  `tcsh`'s line editor, all on the first serial port. Then it logs in on
  two of the console's screens with the keyboard, edits with `vi` on
  one, and checks what the screens showed. Back on the serial port it
  adds a user with `adduser`, makes a file system, checks it and mounts
  it, runs `ps`, `vmstat` and `iostat`, looks in the log for what the
  kernel and `logger` wrote there, fills a small file system so that the
  kernel complains, reads the accounting with `lastcomm` and `sa`,
  reckons with `expr`, `awk`, `bc` and `dc`, uses `egrep` and `make`,
  has the system's `yacc` and `lex` make of `awk`'s grammar and scanner
  the same C as the build's own made, pings the loopback interface,
  and logs in over it with `telnet` as the new user, who runs `ps`, `w`
  and `netstat`, gives `cron` and `at` each a job that must run as the
  user, and changes the full name and the password. It
  sets up the Ethernet interface, an NE2000 of the emulator's on a
  network of the emulator's own, pings the gateway, and the host logs in
  over it with telnet, sends a file each way, and edits with `vi` in a
  window of 200 by 80. Then it halts the
  machine, after which `tools/fsck.py` checks the disk
  ([the C library and programs](userland.md),
  [the console](console.md), [the network](network.md)).
- `tests/programs` boots that system too, with a file system of checks
  beside the root: 187 of them, each a few lines for the shell and what
  they must write, to the byte, for `sort`, `sed`, `diff`, `tar`,
  `patch`, `m4`, `compress` and the other programs that work on text and
  files, for `nroff`, which must format three of the manual's pages
  as the build did, and `man`, for `tbl`, `eqn`, `refer`, `spell` and
  the rest that documents go through, for `zic` and `zdump` and
  `/usr/adm`'s `daily`, `weekly` and `monthly`, for `disklabel`, `fsck`
  and its elders, `dump`, `restor`, `rdump`, `gcore`, `chflags` and
  `fstat`, with a second disk to write labels, file systems and dumps
  on, for `adb` on a program's core, the program running and the
  kernel, and for the games that can be played from a file. Then it uses
  the ones that need a terminal, `more`, `man`, `script`, `lock` and
  `tset`, `battlestar`, `hack`, `rogue`, `robots` and `hangman`, and
  `window`, and stops the system with `shutdown` ([the C library and
  programs](userland.md)).
- `tests/network` boots it with the Ethernet card and has it run 45
  checks of the same kind: `finger`, `rsh`, `rcp`, `tftp` and `ftp`, as
  a user and as the anonymous one, against their daemons on the loopback
  interface; `tcpd`'s rules and a connection it refuses; `nc`, `whois`
  and `traceroute`; `rwhod`, `timed`, `ntpd` and `routed` on the
  Ethernet card, with the programs that ask them, and `hunt` looking
  for a game there; news: `inews` posts to a server on the host
  (`tests/network/nntpd.py`), and `newsetup` and `rn -c` find the
  articles there; `nntpd` serving news written by hand, with
  `nntpxmit` offering it articles and `nntpxfer` fetching them from the
  host's server; and mail, sent, read, taken by SMTP and fetched by
  POP3. Then root reads the news with `rn`, uses `rlogin`, with a
  password and without, and talks
  with `talk` to a user whom the host has logged in with `telnet`, and
  whom `comsat` tells of a letter ([the C library and
  programs](userland.md#the-networks-programs)).
- `tests/crash` boots it from a hard disk whose swap area has room for a
  dump, with `/etc/crash` a link to `/usr/crash`, and a kernel in which
  `tools/kpatch.py` has given a system call no program makes a function
  in no segment. A program that makes it faults the kernel, which
  panics, brings the disks up to date, writes its memory to the swap
  area and starts again, and `/etc/rc` has `savecore` save the dump and
  the kernel. Then `reboot -d` takes a dump without a panic. For each,
  what `savecore` saved and wrote in `/usr/adm/shutdownlog`, the stack
  `adb` finds in the dump and the panic's message, the processes `ps`
  finds there and the sizes of the tables `pstat` does must be as
  `expected` has them, or `expected-cross` for the cross compiler's kernel, whose
  stack differs. It does this on an IDE disk and on a SCSI disk on the
  Adaptec, whose drivers each write the dump
  ([disks](disks.md#crash-dumps), [the C library and
  programs](userland.md#crash-dumps)).
- `tests/quota` boots it with `/home` a file system of its own, which
  `/etc/fstab` says `rq` for, so that `/etc/rc` makes its quota file
  and turns its quotas on, and a user, `quser`, at home there. Root
  gives the user limits with `edquota`, and the user writes past the
  soft limits, where the kernel warns, to the hard ones, where it
  refuses; then logs in three times, each login using up a warning,
  until the soft limits are hard, and removes files, which gives their
  bytes back. Root turns the quotas off, gives the user a file, has
  `quotacheck` count it, and starts the system again. What `quota`,
  `repquota` and the kernel say must be as `expected` has it ([the C
  library and programs](userland.md#quotas)).
- `tests/mx` boots it with `sendmail.MX`, which the build makes and
  does not install, installed as `/usr/sbin/sendmail`, as its Makefile
  would. Root has it deliver a letter here, one by an alias that
  `newaliases` made anew, and one with the configuration frozen; then
  has `named` serve a domain whose relay has three MX records, the two
  preferred naming hosts that are not there, and `sendmail` send a
  letter by SMTP, through the third, to its own daemon, started while
  the machine had another name; and a letter for a relay that is no
  host come back at once. What they say must be as `expected` has it
  ([the C library and programs](userland.md#mail)).
- `tests/slip` boots it with `/etc/rc.conf` giving `sl0` COM2, whose
  other end is the harness (`runtest.py --slip`): it sends back each
  packet with its source and destination swapped, so that the system
  talks to itself across the line. Root pings the far end, with packets
  that fit a frame and packets IP divides, copies `sh` there and back
  with `rcp`, and runs a command there with `rsh`. What they say must
  be as `expected` has it, and neither `sl0` nor IP may count an error
  ([the network](network.md#slip)).
- `tests/lp` boots it with 86Box's generic text printer on the
  parallel port (`runtest.py --lpt`), which keeps what it prints as
  text. Root prints more than a page straight to `/dev/lp0`, and a
  file of a tab, a carriage return, spaces at the end of a line and a
  form feed, and then three lines and that file by `lpr`. What the
  printer printed must be as `printed` has it, and what `lpq` and
  `lpc` say as `expected` has it ([the
  console](console.md#the-parallel-port)).
- `tests/tape` boots it from a SCSI disk with two of 86Box's tape
  drives on the same Adaptec (`runtest.py --tape`): an Archive Viper
  150, a QIC drive of 512-byte blocks, with a tape that has nothing on
  it, and an Archive Python, a DAT drive of records of any length, with a
  tape the harness wrote, a tar archive and four records of their own
  sizes. Root reads that tape with `tcopy`, `tar` and `dd`; writes two
  archives on the QIC tape and finds each again with `mt`, moves over
  blocks and reads each file to its mark; dumps a file system to the QIC
  tape and restores it onto another, the disk's commands and the
  tape's out on the adapter together; writes the DAT tape with
  `ansitape` and reads it back, then with `tar`; and takes the QIC
  tape out. What they say must be as `expected` has
  it, and the host must find on the DAT tape the archive written there
  ([tapes](disks.md#scsi-tapes-sysi286atstc)).
- `tests/uucp` boots it with `/etc/uucp/L.sys` naming it twice, as
  `loop`, called by TCP, where `inetd` starts `uucpd`, and as `ploop`,
  called by a direct line that is a pty, with a `uucico` at its other
  end, so that the system calls itself in both of UUCP's protocols, `t`
  and `g`. Root queues a file and a program to send by TCP, with a
  letter by `uux` to `rmail`, and a program to send and a file to fetch
  by the pty, and runs `uucico` for each, and then `clean.daily`, as
  `daily` does. What arrived, and what `uuname`, `uusnap` and `uulog`
  say, must be as `expected` has it ([the C library and
  programs](userland.md#uucp)).
- `tests/fortran` boots it with Fortran programs in `/root`, which root
  compiles with `f77` and runs: control, arithmetic, subprograms in
  two files, characters and files, one in Ratfor, and one as it is and
  as `struct` writes it again; and `efl` translates upstream's tests.
  What they print must be as `expected` has it, which was worked out
  from the programs, there being no other Fortran to compare with; and
  what `f77 -O -S` makes of `libU77`'s `ioinit.f` must be
  `tools/build/ioinit.s`, which is what the build here is given of it.
  When it is not, the test puts the system's in `obj/tests/fortran` for
  `tools/build` ([the toolchain](toolchain.md#fortran)).
- `tests/pascal` boots it with Pascal programs in `/root`, which root
  translates with `pi` and runs: control, and arithmetic with how
  numbers are written, by `px`; sets, arrays, records and pointers by
  `pix`; files and the input as an object that runs itself; Berkeley
  Pascal's own built in routines; each error `px` finds, with the calls
  it was made in; and `pxp` printing a program again, and with how
  often each part ran. What they print must be as `expected` has it,
  which was worked out from the programs and from how `px` prints
  ([the C library and programs](userland.md#pascal)).
- `tests/prof` boots it with a C program and a Fortran one in `/root`,
  which root compiles with `cc -p` and `f77 -p` and runs, and reads
  what they leave in `mon.out` with `prof`: how many times each of
  some functions was called, which must be as `expected` has it, and
  not the times, but that the function that takes the most had some
  ([profiling](userland.md#profiling)).
- `tests/bench` boots it and runs `bench`, this port's benchmark, while
  the harness times each test by the marks it writes and samples where
  the processor is. It prints what each test took and leaves
  `tools/kprof.py`'s account of where the time went. It is run for
  those, and to compare one build with another; it fails if `bench`,
  the timing or the profile does not work, or `top`, `tracebuf` or
  `sysctl`, which it tries on the way
  ([performance](performance.md)).
- `tests/vt` is the console's terminal emulator, which touches no
  hardware, built with the C compiler of the machine the system is built
  on and run there: what each sequence leaves on the screen, where it
  leaves the cursor and what the terminal answers, as a VT102 would.
- `tests/ve` is the editor `ve`, built there in the same way from the
  sources the system's is built from, with the system's termcap library
  and with `tests/ve/host` for what it has from the 286: segments, which
  come from `malloc`, the copying between them, and the terminal, of
  which there is none; and the file its blocks go to can be made to
  fill (`VEFULL`). Each check in `tests/ve/checks` types keys at it
  and gives what it must leave in a file, or on the screen, which
  `check.py` works out from what `ve` wrote as a terminal would. That
  it runs on the system is `tests/programs`'s to say.

### Running suites

`tests/run.sh` runs suites one at a time and prints one line for each
run: PASS or FAIL, how long it took, its log, and the system's serial
output. It sets up the toolchain's `PATH` itself, and refuses to start
while another run or a build is going, because builds share
`obj/root/root.fs`. It warns if the source tree changed during a run.

```sh
sh tests/run.sh programs                  # the native build, the default
sh tests/run.sh -t both programs network  # native, then cross
sh tests/run.sh 'self/progs.sh new'       # a script with its arguments
ONLY=kermit-transfer sh tests/run.sh -t both programs
```

`ONLY` names some checks of `tests/programs` or `tests/network`,
separated by spaces or commas. Only those run, and the steps at a
terminal are skipped, so a run takes the boot and the checks alone.
`tests/network` always runs its `setup` check too, which brings the
network up.

### A system image for a SCSI card

`tools/card.py` makes the image a real machine boots from a card in a
SCSI disk emulator, such as a ZuluSCSI, and writes it to the card:

```sh
python3 tools/card.py /Volumes/CARD/HD0_2.11BSD.hda
```

1. It copies the card's image to `obj/card` as a backup.
2. It builds the system with its own tools.
3. It makes a 128 MB image: the root on `a`, swap on `b`, and the
   sources on `d`, mounted on `/usr/src`.
4. It carries over the machine's own files from the card's image:
   settings in `/etc/rc.conf`, accounts and groups, and files the
   machine changed or added, such as those under `/home`.
5. It checks the image, writes it to the card, compares the copy, and
   ejects the card.

It keeps the image it wrote as `obj/card/base.hda`; next time, a file
that differs from that copy is one the machine changed. Where the new
build changed the same file, the new build's copy is put beside the
machine's as `FILE.new`. `obj/card/report.txt` lists what was carried.
With `--no-write` it only makes `obj/card/new.hda`. The script's
comment has the rules in full.

### Which test a change wants

The smallest that covers it; all of them are for a release. The times
are from single runs with an 86Box that has the automation socket.

| Change | Test | Time |
|---|---|---|
| one program | its own disk, below | 1 minute |
| the C library | `tests/libc`, with a check of what changed | 1 minute |
| the C library, as each program is linked with it | `tests/programs`: the build links every program again, then its checks run | 10 minutes, 7 of them the build |
| `login`, the shells, `telnetd`, `vi`, `top` | `tests/system` | 1¼ minutes, 7 when the build makes every program again |
| a header, or the tools every program is made with | the build that `tests/programs` or `tests/system` starts with, which makes everything again | 7 minutes and more |
| a Makefile, a large source, the compiler or the other tools | `tests/self/changed.sh` | |
| a panic, the disks' dump routines, `savecore`, `adb -k`, `ps -k`, `pstat -k` | `tests/crash` | 3½ minutes |
| the quotas, in the kernel or the programs | `tests/quota` | 2½ minutes |
| UUCP, its programs or its files in `/etc` | `tests/uucp` | 2¼ minutes |
| `f77`, its libraries, `ratfor`, `struct` or `efl`, or what `c1` does for Fortran | `tests/fortran` | 3¼ minutes, 9 when the build makes every program again |
| `pi`, `px`, `pix`, `pxp` or `eyacc` | `tests/pascal` | 3 minutes, 17 when the build makes every program again |
| `cc -p`, `mcrt0.o`, the monitor, `libc_p.a` or `prof` | `tests/prof` | 3 minutes, 16 when the build makes every program again |
| SLIP, `slattach`, or the serial ports' driver | `tests/slip` | 3½ minutes |
| the parallel port's driver, or `lpr` and `lpd` printing on it | `tests/lp` | 2 minutes |
| the SCSI tapes' driver, `mt`, `tcopy`, `ansitape`, or `dump` and `restor` on a tape; the Adaptec's driver, with `tests/kernel` for the disks | `tests/tape` | 3 minutes |
| `sendmail.MX`, or what `sendmail.cf` does with mail for another machine | `tests/mx` | 2½ minutes |

The build here makes what the system makes of the same Makefiles, to
the byte but for the few files `tests/self/differs` names, which are
made with the time in them. What only the system itself can show is
what its tools cannot do in their 64K segments, and what its `sh` and
`make` do otherwise; `tests/self/changed.sh` is for that.

One program can be tried on a disk of its own: compiled with the cross
compiler as its Makefile would have it, put in the place it has in the
cross build's root (`make -C usr/src root TOOLS=cross` writes
`obj/build/root.proto`), and booted. A disk made this way is clean, so
`/etc/rc` does not check it.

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

The emulator is [86Box](https://github.com/86Box/86Box), as an
AT-compatible 286 with a 287 and one wait state
(`tests/harness/86box.cfg`): a real 286, which faults on anything a 286
lacks. `EMU=qemu` uses `qemu-system-i386` instead, which proves less: it
runs 386 instructions, and it does not enforce segment limits or the
write protection of code segments. `tests/pm` checks all three and so
refuses to run there.

With `CPU=486` in the environment the same machine has IBM's 486SLC3 at
100 MHz in place of the 286 (`tests/harness/86box-486.cfg`), which does
the same work in less than half the time. It is for the tests of what
the system makes of itself (`tests/self/changed.sh`, `split.sh`), which
compare bytes, and for nothing that is to say a 286 runs the system.

`runtest.py` works with a released 86Box, which opens a window and runs in
real time. It does better with one built with the automation socket, an
option of 86Box's source that no release has turned on at the time of
writing: no window, the helper-routine tests in 3 seconds instead of 23,
and for a test that gives no result, the machine's screen and where it was
executing. To build one, follow 86Box's own build instructions with one
option added:

```sh
cmake -S . -B build/automation --preset regular -D AUTOMATION=ON
cmake --build build/automation
```

Then set `BOX86` to the program, or link the application as
`toolchain/86Box.app`. `doc/specifications/automation.md` in 86Box's source
describes the socket; adding `-D GDBSTUB=ON` gives a second build for
debugging, which waits for a GDB client before it runs.
