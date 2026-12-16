# 2.11BSD for the 80286

Because the 286 deserves to join the BSD party!

Features:
- Several users at once: four screens on one monitor (Alt-F1 to
  Alt-F4), terminals on the serial ports, and `telnet` over Ethernet.
- Runs in protected mode so programs can't overwrite each other or the kernel
- Can use up to 16MB of RAM (the maximum for a 286)
- Over 450 programs, among them `vi`, mail, the manual, and C, Fortran
  and Pascal compilers.
- Self-hosting (compiles itself): the whole system, kernel included, builds on a
  286.
- Room for bigger programs: through the 286's protected-mode segments, a
  program's code and data can span many 64K segments, up to 2MB per process.
  That's how `gzip`, `wget` and `sudo` fit.
- Runs in 86Box and on real hardware.

2.11BSD (1991) was Berkeley's last UNIX for the PDP-11, a 16-bit
minicomputer, and is still maintained; this port starts from its patch
level 500, from 2026. The PDP-11 has some similarities to the 286: both
are 16-bit and see 64K of RAM at a time, as there is no paging. That 
makes 2.11BSD a natural fit.

Upstream's programs are kept as-is, changed only to fix bugs and to
suit the compiler. New programs, such as `pkg` (a package manager),
`ve` (a vim-like editor), `gzip`, `wget` and `sudo`, go in `/usr/local`,
the directory for programs added beyond the base system. A handful of
programs that only make sense on a PDP-11 are left out.

## What you need

- An AT-compatible 286 (386 or 486 should work fine as well)
- An EGA or VGA display and keyboard, a terminal on a serial port, or both.
- 1 MB of memory; 2 MB or more for several users at once.
- A 20MB or larger hard disk: IDE, also on an XT-IDE or XT-CF card;
  MFM or RLL; or SCSI on an Adaptec AHA-1540/1542.
- Optional: a network card (an NE1000/NE2000 or compatible, a 3Com
  3C503 or a 3Com 3C509), a SCSI tape drive, a PS/2 or serial mouse
  (copy and paste on the screens), and 287 math coprocessor.

## Getting it

Download a [release](../../releases): Releases include an 86Box machine
configuration, a disk image for a SCSI disk, and a diskette that installs
over the network. See [Installing](docs/install.md) for more information.

## Building it

On Linux or macOS, on a case-sensitive file system (some file names in
the tree differ only in case):

```sh
make -C usr/src/sys/PC                # the kernel
make -C usr/src/sys/i286stand         # the boot sectors and /boot
make -C usr/src root                  # the rest, and the root file system
python3 tools/mkdisk.py -p -g 977,5,17 -b obj/nstand/hdboot.bin \
    -m obj/nstand/mbr.bin disk.img a=obj/root/root.fs b=swap:4000
```

The system is built by its own compiler, which the host's C compiler
builds first. The last command makes `disk.img`, a bootable 40 MB IDE
disk. [Building and testing](docs/building-and-testing.md) covers the rest,
including a build with Open Watcom and NASM, and the tests, which boot
the system in 86Box.

## Documentation

Using it:

- [Installing](docs/install.md)
- [Configuring the system](docs/configuring.md)
- [Installing software with pkg](docs/pkg.md)

Changing it:

- [Building and testing](docs/building-and-testing.md)
- [Building the system on the 286](docs/building-on-the-286.md)
- [Porting a program](docs/porting.md)
- [Debugging](docs/debugging.md)
- [Making a release](docs/release.md)
- [The upstream branch](docs/upstream.md): 2.11BSD as distributed, and
  what the port leaves out

How it works: [memory models](docs/memory-model.md), [calling convention
and system calls](docs/abi.md), [executable
format](docs/executable-format.md), [compiler, assembler and
linker](docs/toolchain.md), [booting](docs/boot.md),
[processes](docs/processes.md), [disks](docs/disks.md), [the
console](docs/console.md), [the package manager](docs/pkg-internals.md),
[the build](docs/build-internals.md), [the network](docs/network.md),
[performance](docs/performance.md).

## Contributing

Pull requests are welcome. [CONTRIBUTING.md](CONTRIBUTING.md) has the
rules.

## License

The port's own work is under the BSD 3-clause license in
[LICENSE](LICENSE). The 2.11BSD tree keeps its own terms, file by file.
[COPYRIGHT](COPYRIGHT) says who owns each part.
