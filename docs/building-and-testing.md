# Building and testing

This page explains how to set up a computer for working on the system,
how to build the system on that computer, and how to test a change.

## Setup

You need a computer that runs Linux or macOS, with a C compiler, GNU make
and Python 3. This computer is called the host in these documents. Its
compiler builds the system's own compiler, and the tree's `yacc`, `lex`,
`nroff`, `eqn` and `zic`, to run on the host.

- The C compiler can be GCC 11 or later, or clang. Python must be 3.9 or
  later. The system comes out the same with any of them.
- Keep the repository on a case-sensitive file system, because some file
  names in the tree differ only in case.
- The tests need 86Box 6.0 or later. A build of 86Box with the
  automation socket, which lets a program control the emulator, runs the
  tests much faster ([the emulator](../tests/README.md#the-emulator)).
- You can also install the cross compiler, Open Watcom v2 with NASM
  ([the compiler](toolchain.md#open-watcom-the-cross-compiler)):

  ```sh
  tools/fetch-reference.py toolchain   # the archive, about 150 MB
  tools/install-watcom.sh              # unpack this host's build into toolchain/
  . tools/env.sh                       # wcc, wasm, wlink, wlib, wdis on PATH
  ```

- `tools/fetch-reference.py` fetches manuals, the 2.11BSD install tape
  and other reference material that you don't have yet. With `--list` it
  shows what there is, and `reference/MANIFEST` says what each item is
  for. To add an item, add a line to `reference/MANIFEST` with `-` as the
  item's checksum, and run `tools/fetch-reference.py --pin`.

## Where things are

| Path | What |
|---|---|
| `usr/src/` | the 2.11BSD source tree, at its real path |
| `usr/src/sys/i286/` | the 286 kernel: start-up, traps, system calls, segments, context switching, the 287, the clock, the console ([processes](processes.md)) |
| `usr/src/sys/i286at/` | drivers for AT devices: IDE, MFM, RLL and SCSI disks, SCSI tapes, diskettes, serial and parallel ports, the keyboard, the PS/2 mouse ([disks](disks.md), [the console](console.md)) |
| `usr/src/sys/i286if/` | network card drivers ([the network](network.md)) |
| `usr/src/sys/i286stand/` | the programs that load the kernel ([booting](boot.md)) |
| `usr/src/sys/conf/PC`, `usr/src/sys/PC/` | the kernel's configuration, and what `config` makes of it ([below](#configuring-the-kernel)) |
| `usr/src/lib/libc/i286/` | the machine-dependent part of the C library |
| `usr/src/GNUmakefile`, `tools/build/` | run the system's Makefiles on the host |
| `tools/` | the host's tools ([tools/README.md](../tools/README.md)) |
| `tests/` | the tests ([tests/README.md](../tests/README.md)) |
| `reference/`, `toolchain/`, `obj/` | fetched material, the cross compiler, and build output; not in git |

Each 286 directory in `usr/src/sys` sits beside the PDP-11 directory that
it replaces. `i286` is beside `pdp`, `i286at` beside `pdpuba`, `i286if`
beside `pdpif`, and `i286stand` beside `pdpstand`. `usr/src/sys/machine`
links to `i286`. Assembly code is in NASM syntax, in `.s` files.

## Building

```sh
. tools/env.sh
make -C usr/src/sys/PC              # the kernel, obj/nPC/unix
make -C usr/src/sys/i286stand       # the boot sectors and /boot, obj/nstand
make -C usr/src root                # the libraries, programs and manual, and
                                    # the root file system, obj/root/root.fs
python3 tools/mkdisk.py -p -g 977,5,17 -b obj/nstand/hdboot.bin \
    -m obj/nstand/mbr.bin disk.img a=obj/root/root.fs b=swap:4000
```

The last command makes `disk.img`, a bootable 40 MB IDE disk with a
28 MB root and 2 MB of swap. To run it, add `disk.img` to an 86Box
machine that can boot from an IDE disk, with 977 cylinders, 5 heads and
17 sectors, and log in as `root`. Or run it in QEMU, with
`qemu-system-i386 -m 16 -drive file=disk.img,format=raw -nic user,model=ne2k_isa`.
The first build takes about 5 minutes, and later builds remake only what
changed. After a change to a header, that is the directories where
something includes it.

`make -C usr/src root` copies the tree to `obj/nbuild` and runs the
system's own Makefiles there, as `make build` and `make installsrc` do
on the system. The files that `make install` would put in the root go in
`obj/nbuild/dest`, and a copy of each program with its symbols goes in
`obj/nbuild/syms` (`tools/build/build.sh` explains how). To build only
the C library, run `make -C usr/src/lib/libc/i286`, which puts it in
`obj/nlib`.

These options go on the `make` command line:

| Option | Effect |
|---|---|
| `ROOTSIZE=` | a larger root file system |
| `ROOTDISK=sd0` | a root for a SCSI disk; `mkdisk.py -t scsi` makes that disk's image |
| `KERNEL=`, `STAND=` | another kernel, or another directory with `/boot` and the boot block |
| `JOBS=` | how many commands run at once; by default one per processor |
| `STRIP=no` | keep the symbols in the root's programs |
| `HOSTCC=` | the host's C compiler, if it isn't `cc`, as in `HOSTCC=gcc-15`; give it to each `make` command |
| `WHOLE=yes` | compile everything again if a header has changed since everything was last compiled |
| `SERVER=no` | start Python again for each command of the build, instead of keeping one running; the result is the same, and takes more than twice as much processor time |
| `TOOLS=cross` | build with the cross compiler, in `obj/PC`, `obj/stand` and `obj/build` |

[Booting](boot.md) and [disks](disks.md) give more detail, and [How the
build works](build-internals.md#the-root-file-system) describes what is
in the root file system.

### Configuring the kernel

The kernel is configured as in 2.11BSD (`usr/doc/2.10/setup.2.10/4.t`).
`usr/src/sys/conf/PC` describes the machine, one name and value per
line, and the script `config` turns that file into `usr/src/sys/PC`,
where the kernel is built. To make a kernel of your own:

```sh
cd usr/src/sys/conf
cp PC MINE                          # and change MINE
sh config MINE                      # ./config MINE on the system
make -C ../MINE                     # obj/nMINE/unix, here
```

The configuration file sets:

- the clock rate (`LINEHZ`) and the time zone (`TIMEZONE`)
- `MAXUSERS`, which sets the size of the process, file and inode tables
- the maximum number of buffers
- the number of slots, the kernel's places for a process's user structure
  and kernel stack
  ([processes](processes.md#slots-the-user-structure-and-kernel-stack))
- the kernel's options, which are `UCB_METER`, `QUOTA` (off as shipped),
  `FPSIM` (the 287 emulator) and `INET` (the network, which must stay on)
- how many of each device the kernel supports

These are the names of the device counts:

| Name | Device |
|---|---|
| `NWD` | disks on the AT disk controller or an XT-IDE card |
| `NSD`, `NST` | SCSI disks and SCSI tapes |
| `NFL`, `NRD` | diskette drives and RAM disks |
| `NCOM`, `NLP` | serial ports and parallel ports |
| `NPSM`, `NNPX` | the PS/2 mouse port and the 287 |
| `NEP`, `NEC`, `NNE` | 3C509s and 3C529s, 3C503s, and NE1000s and NE2000s |
| `NSL`, `NPTY` | SLIP interfaces and pseudo-terminals |

If a device's count is 0, its driver is left out of the kernel, and the
driver's entries in the device switch tables are `nodev`
(`sys/i286/conf.c`), as in 2.11BSD.

## Testing

The tests boot the system, or a test program, in 86Box, and check what
the system or the program does. [tests/README.md](../tests/README.md)
says what each suite checks.

### Running suites

```sh
sh tests/run.sh programs                  # one suite, on the default build
sh tests/run.sh -t both programs network  # the system's own build, then the cross build
sh tests/run.sh -j 3 ccom libc programs   # up to three at once
sh tests/run.sh 'self/progs.sh new'       # a script with its arguments
ONLY=kermit-transfer sh tests/run.sh programs   # only some checks
ONLY=ram,sd sh tests/run.sh kernel        # only some of its boots
```

- As each suite ends, `run.sh` prints one line that says PASS or FAIL,
  how long the suite took, and where to find its log and the system's
  serial output. The line says SKIP for `tests/qemu` if QEMU is not
  installed.
- `-j N` builds the system once, then runs up to N suites at once. Each
  emulator keeps one host processor busy. Run `tests/self/changed.sh` by
  itself, because it starts three emulators of its own.
- `ONLY` names checks of `tests/programs` or `tests/network`, separated
  by spaces or commas. The suite then runs only those checks, and leaves
  out its steps at a terminal. `tests/network` always runs its `setup`
  check too, which brings the network up. For `tests/kernel`, `ONLY`
  names boots instead, separated by commas: the cases in
  `tests/kernel/run.sh`.
- Every run and build in a checkout shares `obj/root/root.fs`, so
  `run.sh` refuses to start while another run or a build is going in the
  same checkout. It also warns you if the sources changed during a run.
  Another checkout, such as a git worktree, has its own `obj`.

### Which test a change wants

The table names the suites that cover each part of the system. A release
runs all of them. The times are from single runs with an 86Box that has
the automation socket.

| Change | Test | Time |
|---|---|---|
| one program | its own disk, below | 1 minute |
| the C library | `tests/libc`, with a check of what changed | 1 minute |
| the C library, as linked into each program | `tests/programs`: the build links every program again, then its checks run | 8½ minutes, 5½ of them for the build |
| `login`, `init`, Ctrl-Alt-Del, the shells, `telnetd`, `vi`, `top`, or the kernel's reading and setting of the clock chip | `tests/system` | 1¼ minutes, 6 when the build rebuilds every program |
| a header | the build that `tests/programs` or `tests/system` starts with, which rebuilds the directories that use the header | 1 to 5 minutes |
| the tools every program is built with | the build that `tests/programs` or `tests/system` starts with, which rebuilds everything | 5 minutes |
| the host build itself, in `tools/build` | `tests/hostbuild`, and with `FULL=1` for what is built again and when; for other compilers and versions of `make`, [the Linux build on GitHub](#sending-a-change) | 10 seconds; 20 minutes |
| a Makefile, a large source, the compiler or the other tools | `tests/self/changed.sh` | |
| the AT disk driver, for IDE, MFM, RLL and XT-IDE disks | `tests/kernel` | |
| the memory the kernel or `/boot` finds, or how `/boot` loads the miniroot | `tests/kernel` | |
| the scheduler, or how the kernel wakes a process | `ONLY=sleep-spin,wake-priority,fair-share` of `tests/programs` | ¼ minute, 5 minutes when the build rebuilds every program |
| swapping, the kernel's tables, or anything that could leak or go wrong only after hours | `tests/soak`, or one cycle of it with `MINUTES=1` | 50 minutes; 6 minutes |
| a panic, the disk drivers' dump routines, `savecore`, `adb -k`, `ps -k`, `pstat -k` | `tests/crash` | 3½ minutes |
| quotas, in the kernel or in the programs | `tests/quota` | 2½ minutes |
| `partition`, `newfs` or `mkfs` | `tests/bigdisk` | 1 minute, 5½ when the build rebuilds every program |
| `fdisk`, the device for a whole disk, or what `install` asks about the partition table | `tests/fdisk`; `tests/flinstall` for an install into a partition that `fdisk` made | ½ minute, 1½ when the build rebuilds `fdisk`; 2½ minutes |
| UUCP, its programs or its files in `/etc` | `tests/uucp` | 2¼ minutes |
| `f77`, its libraries, `ratfor`, `struct` or `efl`, or what `c1` does for Fortran | `tests/fortran` | 3¼ minutes, 8½ when the build rebuilds every program |
| `pi`, `px`, `pix`, `pxp` or `eyacc` | `tests/pascal` | 3 minutes, 8¼ when the build rebuilds every program |
| `cc -p`, `mcrt0.o`, the monitor, `libc_p.a` or `prof` | `tests/prof` | 3 minutes, 8¼ when the build rebuilds every program |
| `cron` or `crontab` | `ONLY=cron-second` of `tests/programs`, and `ONLY=cron` of `tests/network` | ¼ minute each, 3 when the build rebuilds every program |
| `ntp`, or `/etc/rc` setting the clock with it | `ONLY=ntpset` of `tests/network` | ¾ minute, 8 when the build rebuilds every program |
| an Ethernet card's driver, `dhclient`, or `netsetup` | `tests/network` with that card's `NETCARD` (`ne2k8`, `3c503`, `3c509b` or `3c529`), or its `dhclient` check alone with `ONLY=dhclient`; `tests/netinstall` for `netsetup` and for `dhclient` on the install diskette, and again with `ADDRESS=typed` for `install` with typed addresses; `ONLY=netsetup` of `tests/programs` for the files `netsetup` writes | ¾ minute each, 8 when the build rebuilds every program; 4½ minutes |
| the network's buffers, TCP, or the kernel's sockets | `ONLY=stall-send,stall-recv,stall-killed,stall-refused` of `tests/network`, then all of `tests/network` | ¾ minute, 8 when the build rebuilds every program; 1½ minutes |
| `unfsd`, `portmap` or their RPC library | `tests/nfs` | 2 minutes, ½ with `CPU=fast` |
| `mount_nfs`, the kernel's `sys_nfs.c`, or what is between `#ifdef NFS` in the file system | `tests/nfsclient` | 4½ minutes |
| SLIP, `slattach`, or the serial port driver | `tests/slip` | 3½ minutes |
| the serial port driver, where the kernel prints on a terminal's port or a port is closed | `tests/serial` | ¼ minute |
| which device `/dev/console` is, `/boot`'s options, or which lines `init` starts logins on | `tests/console`; `tests/netinstall` for the install diskette | ½ minute, 8 minutes when the build rebuilds every program; 6½ minutes |
| the parallel port driver, or `lpr` and `lpd` printing to it | `tests/lp` | 2 minutes |
| the PS/2 mouse driver, `moused`, or the console's pointer and paste | `tests/mouse` | 15 seconds, 5 minutes when the build rebuilds every program |
| the console's screens, how it turns the display off, or how the kernel finds the display adapter | `tests/video` for an MDA, a Hercules card, a CGA and an EGA; `tests/system` for a VGA | 1 minute, 8 minutes when the build rebuilds every program |
| the 287's driver, the 287 emulator, or floating point in the libraries or `awk` | `tests/fpu` | ½ minute, 5 minutes when the build rebuilds every program |
| the diskette driver, `flformat`, or booting from a diskette | `tests/floppy` | ½ minute, 5 minutes when the build rebuilds every program |
| the SCSI tape driver, `mt`, `tcopy`, `ansitape`, or `dump` and `restor` on a tape; the Adaptec driver, with `tests/kernel` for the disks | `tests/tape` | 3 minutes |
| `sendmail.MX`, or what `sendmail.cf` does with mail for another machine | `tests/mx` | 2½ minutes |
| `pkg`, or the tools that make packages and lists | `tests/pkg`, then `ONLY=pkg` of `tests/programs` | 5 seconds; 3 minutes |
| the system's packages (`tools/pkg-base.py`), `buildmini`, or the miniroot's programs | `tests/pkg`, then `tests/netinstall` | 2½ minutes; 6½ minutes |
| `install`, the base diskettes (`tools/pkg-diskettes.py`), or `pkg`'s `file:///` repositories | `tests/flinstall`, and again with `SIZE=1.2` for the diskettes; `tests/netinstall` for the rest of `install`, and again with `KERNEL_FROM=diskette` for the install diskette's kernel | 2½ minutes each; 6½ minutes |
| the shell's memory (`usr/src/bin/sh`), the diskette driver, or the NE2000 driver's search for the interrupt line, as QEMU differs from 86Box there | `tests/qemu`, besides the suites above | 1¼ minutes, 7 when the build rebuilds every program |
| `memtest`, or how `/boot` loads a program | `tests/memtest` | 2 minutes |
| a command in the documentation, or the name or mode of a script in `tools/` or `tests/` | `tests/docs` | 1 second |

The host build makes the same files that the system makes from the same
Makefiles, identical to the byte, except for the few files that
`tests/self/differs` names, which contain the time they were made. But
the system's own tools have to work within 64K segments, and its `sh` and
`make` do some things differently from the host's. A build on the host
can't show the problems those differences cause, so
`tests/self/changed.sh` builds on the system itself.

You can try one program on a disk of its own. First run
`make -C usr/src root TOOLS=cross`, which writes `obj/build/root.proto`,
the list of the files in the cross build's root. Then compile the program
with the cross compiler as its Makefile would, put your copy in that list
in place of the old one, make a disk from the list, and boot the disk. A
disk made this way is marked clean, so `/etc/rc` does not check its file
system.

```sh
. tools/env.sh
tools/cc -O -Dunix=1 -DBSD2_11=1 -D__BSD2_11__=1 -o prog usr/src/ucb/prog.c
sed "s|^\(f /usr/ucb/prog [^ ]*\) .*|\1 $PWD/prog|" obj/build/root.proto > root.proto
python3 tools/mkfs.py -s 28000 root.proto root.fs
python3 tools/mkdisk.py -p -g 977,5,17 -b obj/nstand/hdboot.bin \
    -m obj/nstand/mbr.bin sys.img a=root.fs b=swap:4000
tests/harness/runtest.py --hd sys.img,977,5,17,xtide \
    --type "login: " root --type "# " 'prog; echo "@ex""it 00"' --boot prog
```

### On a real machine

`tools/card.py` builds the system and writes it to the card of a SCSI
disk emulator, such as a ZuluSCSI:

```sh
python3 tools/card.py /Volumes/CARD/HD0_2.11BSD.hda
```

`card.py` backs up the card's image to `obj/card`, builds the system, and
makes a 128 MB image that holds the root, swap, and the sources on
`/usr/src`. The script carries over the machine's own files from the old
image. These are `/etc/rc.conf`, the accounts, and files the machine
changed or added, such as those under `/home`. Where the new build
changed the same file, the new build's copy goes beside the machine's as
`FILE.new`. Then the script writes the new image over the one on the
card, compares the two, and ejects the card. `obj/card/report.txt` lists
what was carried over.

The image on the card keeps its place and its size, so it must be at
least 128 MB. This matters because a disk emulator works best with an
image that is in one piece on the card. Deleting files from the card and
copying new ones to it leaves holes, and the next large file is then
written in pieces to fill them. To get an image in one piece, format the
card and copy the images to it first, before any other files.

With `--no-write`, `card.py` only makes the image, `obj/card/new.hda`.
With `--from IMAGE`, it takes the machine's files from another image,
such as a backup. The comment in the script gives the rules in full.

## Sending a change

Open a pull request against `main`. [CONTRIBUTING.md](../CONTRIBUTING.md)
has the rules.

GitHub then builds the system on Linux three times, with GCC 11, with
GCC 16, and with clang on a 64-bit ARM, and checks that all three made the
same files (`.github/workflows/linux.yml`). It also runs the suites that
need neither an emulator nor the cross compiler, which are `hostbuild`,
`docs`, `layouts`, `lock`, `ve` and `vt`. It can't run the suites that
boot the system, so run those yourself.
