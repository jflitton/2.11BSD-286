# 2.11BSD for the 80286

Because the 286 deserves to join the BSD party!

This is a port of 2.11BSD to PCs with an 80286 processor. It turns a 286
into a complete multi-user UNIX system.

2.11BSD (1991) was Berkeley's last UNIX for the PDP-11, a 16-bit
minicomputer, and people still maintain it. This port starts from patch
level 500, which came out in 2026. The PDP-11 has some similarities to
the 286: both are 16-bit, so a program sees 64K of RAM at a time, and
neither has demand paging. That makes 2.11BSD a natural fit.

Features:
- Supports several users at once. One monitor has four screens (Alt-F1 to
  Alt-F4 switch between them), and other people can log in from terminals
  on the serial ports or with `telnet` over Ethernet.
- Runs in protected mode so programs can't overwrite each other or the kernel
- Can use up to 16MB of RAM (the maximum for a 286)
- Includes over 450 programs, among them `vi`, mail, the manual, and C,
  Fortran and Pascal compilers.
- Compiles itself. You can build the whole system on a 286, including the
  kernel.
- Has room for bigger programs. The 286's protected mode lets a program's
  code and data span many 64K segments, up to 2MB per process, which is
  how `gzip`, `wget` and `sudo` fit.
- Runs on real hardware, and in 86Box and QEMU, which are PC emulators.

The programs that come with 2.11BSD are kept as-is, changed only to fix
bugs and to suit the compiler. New programs, such as `pkg` (a package
manager) and `ve` (a vim-like editor), go in `/usr/local`, the directory
for programs added beyond the base system. A handful of programs that
only make sense on a PDP-11 are left out.

## What you need

- An AT-compatible 286 (386 or 486 should work fine as well)
- An MDA, Hercules, CGA, EGA or VGA display and keyboard, a terminal on a
  serial port, or both.
- 1MB of memory, or at least 2MB if several people will use it at once.
- A 20MB or larger hard disk. It can be an IDE, MFM or RLL disk, a disk
  on an XT-IDE or XT-CF card, or a SCSI disk on an Adaptec AHA-1540/1542.

You can also use a network card (an NE1000/NE2000 or compatible, a 3Com
3C503 or a 3Com 3C509), a SCSI tape drive, a PS/2 or serial mouse for
copying and pasting text, and a 287 math coprocessor. You don't need a
network card to install the system, because it also comes on diskettes.

[Hardware](docs/hardware.md) lists the cards and machines that people
have used, and the ones that have run only in an emulator.

## Getting it

Download a [release](../../releases). Releases include an 86Box machine
configuration, a disk image for a SCSI disk, and diskettes that install
the system over the network or with no network at all.
[Installing](docs/install.md) explains how to use each one, in 86Box, in
QEMU and on a real PC.

## Building it

You can build the system on Linux or macOS with a C compiler (GCC 11 or
later, or clang), GNU make and Python 3.9 or later. Keep the source on a
case-sensitive file system, because some file names in the tree differ
only in case. Then run:

```sh
make -C usr/src/sys/PC                # the kernel
make -C usr/src/sys/i286stand         # the boot sectors and /boot
make -C usr/src root                  # the rest, and the root file system
python3 tools/mkdisk.py -p -g 977,5,17 -b obj/nstand/hdboot.bin \
    -m obj/nstand/mbr.bin disk.img a=obj/root/root.fs b=swap:4000
```

Your C compiler first builds the system's own compiler, which then builds
everything else. The last command makes `disk.img`, a bootable 40MB disk.
To try it, choose a machine in 86Box that can boot from an IDE disk, and
add `disk.img` to it with 977 cylinders, 5 heads and 17 sectors. Start
the machine and log in as `root`, which has no password yet. In QEMU, run:

```sh
qemu-system-i386 -m 16 -drive file=disk.img,format=raw -nic user,model=ne2k_isa
```

[Building and testing](docs/building-and-testing.md) explains how to run
the tests, which boot the system in 86Box, and how to build with Open
Watcom and NASM instead.

## Documentation

If you want to use the system:

- [Installing](docs/install.md)
- [Configuring the system](docs/configuring.md)
- [Installing software with pkg](docs/pkg.md)
- [Reporting a problem](docs/reporting.md)

If you want to change it:

- [Building and testing](docs/building-and-testing.md)
- [Building the system on the 286](docs/building-on-the-286.md)
- [Porting a program](docs/porting.md)
- [Debugging](docs/debugging.md)
- [Making a release](docs/release.md)
- [The upstream branch](docs/upstream.md), which holds 2.11BSD as
  distributed. The page also lists what the port leaves out.

Other documents explain how each part works: the [memory
models](docs/memory-model.md), the [calling convention and system
calls](docs/abi.md), the [executable format](docs/executable-format.md),
the [compiler, assembler and linker](docs/toolchain.md),
[booting](docs/boot.md), [processes](docs/processes.md),
[disks](docs/disks.md), the [console](docs/console.md), the
[package manager](docs/pkg-internals.md), the
[build](docs/build-internals.md), the [network](docs/network.md) and
[performance](docs/performance.md).

## Reporting a problem

If something doesn't work, or if the system runs on your real machine,
please [fill in a form](../../issues/new/choose) on GitHub. The form asks
which machine and cards you have, and what the system printed as it
started. [Reporting a problem](docs/reporting.md) explains how to get
that text, even from a machine that doesn't start.

## Contributing

Pull requests are welcome. [CONTRIBUTING.md](CONTRIBUTING.md) has the
rules.

## License

The port's own work is under the BSD 3-clause license in
[LICENSE](LICENSE). The 2.11BSD tree keeps its own terms, file by file.
[COPYRIGHT](COPYRIGHT) says who owns each part.
