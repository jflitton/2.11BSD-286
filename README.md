# 2.11BSD for the 80286

The 286 deserves a high-quality open-source UNIX complete with TCP/IP,
and now it has one.

This is 2.11BSD, at its current patch level, ported to the 286 in
protected mode. It boots from a hard disk to multi-user mode. Users can
log in on the local consoles (4 in all), on a serial terminal, or over
the network with `telnet` or `rlogin`. Shells include `sh`, `csh` and
`tcsh`. Most programs have been ported (over 400 so far), among them
`vi`, mail, the manual and a C compiler. It runs in 86Box and on real
machines.

## Lineage

2.11BSD is the last of Berkeley's releases for the PDP-11. It brought
parts of 4.3BSD, which ran on the 32-bit VAX, to a 16-bit machine:
TCP/IP, the C shell, `vi` and `sendmail`. It first came out in 1991 and
is still maintained. This port starts from patch level 500, from 2026.

The PDP-11 and the 286 are similar enough that the source tree carries
over:

- Both are 16-bit machines whose programs address 64K at a time.
- Both map those 64K spaces into a larger physical memory, under a
  kernel that user programs cannot touch. The PDP-11 maps them into as
  much as 4 MB. The 286 maps them into 16 MB, through a table of
  descriptors for each process.
- Neither has paging. 2.11BSD swaps whole processes.
- Where the PDP-11 runs out of space, the 286 can go further. On the
  PDP-11, a program with more than 64K of code needed overlays. On the
  286 its code is in several segments, with far calls between them. A
  process can also have more than one data segment, which the PDP-11
  could not provide.

## Hardware

- An AT-compatible 286 with a 287.
- 1 MB of memory required; 2 MB or more for several users at once
  ([how much memory](docs/performance.md#how-much-memory)).
- A hard disk: IDE on an AT controller, or SCSI on an Adaptec
  AHA-1540/1542.
- SCSI tape drives on the same Adaptec: QIC, DAT or any other kind
  (optional). `mt`, `tar` and `dump` use them
  ([tapes](docs/disks.md#scsi-tapes-sysi286atstc)).
- VGA and keyboard, a terminal on a serial port, or both.
- NE1000 and NE2000 compatible network cards (optional).

## Status

- Programs are small or medium model, except `window`, the first
  large-model program. A large-model program can have as much data as
  the system gives a process. A program of any model can ask for more
  data segments (`segalloc(2)`). The editor `ve` keeps the text it is
  editing in them ([memory model](docs/memory-model.md)).
- `cc` is on the system, with its own assembler and linker
  ([the compiler](docs/toolchain.md)). On the 286 they can build every
  program and library, themselves included, and the kernel
  ([the system makes itself](docs/self-hosting.md)). On the host they
  build the whole system, kernel included
  ([the kernel](docs/toolchain.md#the-kernel)). `adb` debugs programs,
  their core files, the running kernel and the dumps a panic leaves
  ([adb](docs/userland.md#adb)).
- Everything in upstream's tree is built except programs specific to
  the PDP-11
  ([what main leaves out](docs/upstream.md#what-main-leaves-out)).
- Upstream's programs are kept as 2.11BSD has them. They are changed
  only to fix bugs, to suit the compiler, and for each machine's
  settings. Newer behaviour goes in the port's own programs, in
  `/usr/local`, where 2.11BSD puts a site's own programs. So far these
  are `adduser`, `bench` and `ve`, an editor in the style of `vim`.

## Building

The system is built on Linux or macOS with its own compiler, assembler
and linker. The host's C compiler builds those first. The repository
must be on a case-sensitive file system, because the tree has file
names that differ only in case.

```sh
make -C usr/src/sys/PC                # the kernel
make -C usr/src/sys/i286stand         # the boot sectors and /boot
make -C usr/src root                  # the rest, by its Makefiles, and the
                                      # root file system
python3 tools/mkdisk.py -p -b obj/nstand/hdboot.bin -m obj/nstand/mbr.bin \
    disk.img a=obj/root/root.fs b=swap:4000
```

A cross compiler, Open Watcom v2 with NASM, can build it as well: give
`TOOLS=cross` to each `make`
([building](docs/development.md#building)). Some of the tests use the
cross compiler.

The last command makes a bootable image of a 20 MB IDE disk. [Building
and testing](docs/development.md) covers the rest: SCSI disks, the
tools, and the tests, which boot the system in 86Box and check what it
does.

## Documentation

- [Building and testing](docs/development.md): the layout, the
  toolchain, the tools and the tests.
- [The system makes itself](docs/self-hosting.md): building it on the
  286, from `/usr/src`.
- [The upstream branch](docs/upstream.md): 2.11BSD as distributed, so
  that `git diff upstream main` shows the port, and what the port
  leaves out.
- The design: [memory model](docs/memory-model.md), [calling convention
  and kernel interface](docs/abi.md), [executable
  format](docs/executable-format.md), [the compiler, the assembler and
  the linker](docs/toolchain.md), [booting](docs/boot.md),
  [processes](docs/processes.md), [disks](docs/disks.md).
- The system: [the console](docs/console.md), [the
  network](docs/network.md), [the C library and programs](docs/userland.md),
  [performance](docs/performance.md).

## License

The port's own work is under the BSD 3-clause license in
[LICENSE](LICENSE). The 2.11BSD tree keeps its own terms, file by file.
[COPYRIGHT](COPYRIGHT) says who owns each part.
