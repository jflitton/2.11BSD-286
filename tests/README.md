# The tests

This page says what each test suite checks, and how the harness and the
emulator run the suites. [Building and
testing](../docs/building-and-testing.md#testing) explains how to run
them, and which ones a change needs.

## The harness

The tests run real 286 code in an emulator. The script that drives the
emulator is the harness, `tests/harness/runtest.py`. It puts a program on
a diskette image after the boot sector
(`usr/src/sys/i286stand/fdboot.s`) and boots it. It prints what the
program wrote to the serial port, and takes the `@exit` line that the
program ends with as the result. The harness can also:

- give the machine a hard disk, and a second one on the same controller;
- boot from the first hard disk with no diskette;
- type at the serial port, and at a second one;
- type on the keyboard once the screen shows a prompt;
- let the system restart the machine;
- give the machine an NE1000, NE2000, 3C503, 3C509B or 3C529 on a
  network inside the emulator, so that the host, the computer that runs
  the tests, can telnet to the machine as a terminal of a given type and
  window size.

## The suites

Each suite is a script. Run it with `tests/run.sh`, as in
`sh tests/run.sh programs`. You can also run the script itself, from the
top of the tree, after `. tools/env.sh`.

These suites run on the host, with no emulator:

| Script | What it checks |
|---|---|
| `tests/make/run.sh` | Upstream's Makefiles, run on the host, make the right root. It must have each file, directory and device that `tests/make/list` has, with its mode, owner and group, and no more |
| `tests/as/run.sh` | The system's assembler and NASM turn the same files into the same objects, including the kernel's assembly and the boot blocks |
| `tests/preflight/run.sh` | `tools/preflight.py` finds each kind of problem it looks for, in two files that have one of each |
| `tests/layouts/run.sh` | The host tools that write the system's structures in files, such as `mkfs.py`, lay each structure out as both compilers do |
| `tests/docs/run.sh` | Each script that the documentation names is there, and each command that starts one by its own name can: the script has its execute bit and a `#!` line. The suite doesn't run the commands |
| `tests/hostbuild/run.sh` | The commands of the host build do the same through its Python server as on their own, and a changed header has the right directories built again. The build's commands come out the same with any host's C compiler and `make`. With `FULL=1`, the suite also builds the whole system three times and compares the results |
| `tests/lock/run.sh` | `tools/card.py` and `tools/release.py` wait for a build or a test run in the same checkout, and take no notice of one in another checkout |
| `tests/card/run.sh` | `tools/card.py` writes a new image over the old one on the card, in the same place, and leaves no other files there. It refuses an image that is longer than the card's, and leaves the card as it was |
| `tests/pkg/run.sh` | `pkg`, built for the host, works against repositories that the tools make and the host serves. The suite runs every command, and checks the formats, the signatures, and servers that misbehave. Then it installs the system's packages, which must give back the build's root and the sources, and upgrades them |
| `tests/vt/run.sh` | The console's terminal emulator works |
| `tests/ve/run.sh` | The editor `ve` makes the right changes to a file and draws the right screen |

These suites check the compilers, the kernel and the C library in the
emulator:

| Script | What it checks |
|---|---|
| `tests/crt/run.sh` | The compiler's helper routines |
| `tests/pm/run.sh` | The kernel's start-up and trap entry |
| `tests/user/run.sh` | A process in ring 3 |
| `tests/kernel/run.sh` | The kernel, with a test program as `init`, booted from a RAM disk and then from five hard disks |
| `tests/libc/run.sh` | The C library in each model, with a test program as `init` |
| `tests/ccom/run.sh` | The system's own C compiler, both on the host and on the system |
| `tests/memtest/run.sh` | `memtest`, which `/boot` loads to test the memory. On the PS/2, from a diskette, the suite changes one word during the first of two passes, and `memtest` must list it. On an AT with 16 MB, `memtest` runs one pass |

These suites have the system build or install itself:

| Script | What it checks |
|---|---|
| `tests/ccom/self.sh` | The system can make its own compiler. It builds twelve programs from their sources on the 286, among them `cc`, `cpp`, the compiler's passes, `as` and `ld`. Then it builds them again with the programs it just made. Each must match the host build's copy |
| `tests/self/run.sh` | The system can make its own kernel and `/boot` from `/usr/src`. Each must match the host build's copy, and the system must start again after installing them ([building on the 286](../docs/building-on-the-286.md)) |
| `tests/self/progs.sh` | The system can make its compiler, libraries, programs, `share`'s files and manual with `make build` in `/usr/src`, which uses upstream's Makefiles. After it installs them, the root must be as it was before |
| `tests/self/split.sh` | The same as `tests/self/progs.sh`, a directory at a time, shared between two or three emulators at once |
| `tests/self/changed.sh` | Only the parts of `tests/self` and `tests/make` that a change calls for. It runs the Makefiles on the host with no emulator, then up to three emulators at once for whatever the changed files are part of |
| `tests/floppy/run.sh` | The system can format diskettes, and make 1.44 MB and 1.2 MB ones that start the machine. It also uses a 720K diskette for `tar` and for a file system, and a 360K one, which `mtools` then makes an MS-DOS diskette that `mount` must refuse |
| `tests/install/run.sh` | The system can make the install diskette. A machine with an empty hard disk boots that diskette, restores a dump of the root, and starts from its hard disk |
| `tests/netinstall/run.sh` | The same diskette can install the system's packages over the network, from a server on the host. The machine gets its address by DHCP, or has its addresses typed with `ADDRESS=typed`. The install is done from COM1, with `/boot`'s option `-h`, and the diskette must also give a `#` prompt on COM1 on a machine with no display. It takes the kernel from the server, or from the install diskette with `KERNEL_FROM=diskette`. It answers no to the C compiler and takes `nroff`, and must get the one and not the other. After the test adds the other packages, its root must match the build's, and it must start from its hard disk and get its address by DHCP again |
| `tests/flinstall/run.sh` | A machine with no network card can be installed from the install diskette and the base diskettes, on a disk that another system has part of. `install` is told to edit the partition table, and `fdisk` makes a partition for 2.11BSD in the free space and flags it bootable. `install` must refuse a wrong, missing or damaged diskette and ask again. It takes the C compiler, which is on the last diskette, and leaves `nroff` out. The other system's part of the disk must be left as it was. The machine must start from its hard disk, and take a package from an MS-DOS diskette. `SIZE=1.2` uses 1.2 MB diskettes instead of 1.44 MB ones and leaves the compiler out, so `install` must not ask for the last diskette. `NETCARD=ne2k8` gives the machine a card that `install` must be told not to use, and `DISKETTES=PREFIX` tests diskettes that are already made |
| `tests/disk/run.sh` | The system can set up a second hard disk the way upstream's documents do, with a label, a dump of the root restored, the boot block, and the sources. The second disk must hold what the first one has. It must start the system both by itself and from the first disk's `/boot` (`wd(1)`) |

These suites use the installed system, booted to multi-user:

| Script | What it checks |
|---|---|
| `tests/system/run.sh` | Everyday use, such as logging in, the shells, the editors, adding a user, `cron`, `telnet`, `sudo` and restarting |
| `tests/programs/run.sh` | The programs that work on text and files, the file system tools, the compiler and what goes with it, and the games. Programs that run with more rights than their user must also survive environment variables that are too long |
| `tests/network/run.sh` | The network's programs, over an emulated NE2000 |
| `tests/nfs/run.sh` | `unfsd`, the NFS server, and `portmap` |
| `tests/nfsclient/run.sh` | `mount_nfs`, the NFS client, on a directory of the system's own server |
| `tests/crash/run.sh` | Crash dumps, on an IDE disk and a SCSI disk, and that `/etc/rc` removes the lock a stopped `pkg` left |
| `tests/quota/run.sh` | Disk quotas |
| `tests/bigdisk/run.sh` | Disks of more than 2 GB, and disks shared with another system |
| `tests/fdisk/run.sh` | `fdisk`, the device for a whole disk, and what `install` asks about a disk's partition table |
| `tests/mx/run.sh` | `sendmail.MX` in place of `sendmail` |
| `tests/slip/run.sh` | SLIP on COM2 |
| `tests/serial/run.sh` | The kernel's messages and a terminal's output on the same serial port, and a serial port that no program has open |
| `tests/console/run.sh` | The console on COM1, on a machine with no display and with `/boot`'s option `-h`, and single-user mode with its option `-s` |
| `tests/lp/run.sh` | A printer on the parallel port |
| `tests/mouse/run.sh` | A PS/2 mouse and a serial mouse |
| `tests/video/run.sh` | The console's four screens on an MDA, a Hercules card, a CGA and an EGA, colour and monochrome |
| `tests/fpu/run.sh` | The 287, and the kernel's emulator of the 287 |
| `tests/tape/run.sh` | SCSI tapes, both QIC and DAT |
| `tests/uucp/run.sh` | UUCP |
| `tests/fortran/run.sh` | `f77`, `ratfor`, `struct` and `efl` |
| `tests/pascal/run.sh` | `pi`, `px`, `pix` and `pxp` |
| `tests/prof/run.sh` | `cc -p`, `f77 -p` and `prof` |
| `tests/qemu/run.sh` | The system starts in QEMU, on its machines `pc` and `isapc`, and its network, `telnet` and diskettes work there. Skipped if QEMU is not installed |
| `tests/bench/run.sh` | How fast the system is. It fails only if the measuring does |
| `tests/soak/run.sh` | The system under load for eight hours of its own time. Every check must give the right result each time, nothing in the kernel may leak, and the clock must keep time |

Some tests boot the system as a real machine would have it: `tests/system`,
`tests/network`, `tests/programs`, `tests/nfs`, `tests/nfsclient`,
`tests/crash`, `tests/quota`, `tests/bigdisk`, `tests/fdisk`, `tests/mx`,
`tests/slip`, `tests/serial`, `tests/console`, `tests/lp`, `tests/mouse`,
`tests/video`, `tests/fpu`, `tests/tape`,
`tests/uucp`, `tests/fortran`, `tests/pascal`, `tests/prof`, `tests/bench`,
`tests/soak`, `tests/libc`, `tests/disk`, `tests/floppy`, `tests/install`,
`tests/netinstall`, `tests/flinstall`, `tests/qemu`, `tests/self`, and
`tests/ccom` with `self.sh`. These can boot either of two builds of the
system (`tests/harness/system.sh`):

- `TOOLS=cross` boots the build made with the cross compiler.
- `TOOLS=native` boots the build made throughout by the system's own
  compiler, assembler and linker. They make the kernel, the libraries,
  every program on the disk and the boot programs.

Without `TOOLS`, the tests boot the default build, which is the one made
by the system's own tools. One line of `tests/harness/system.sh` sets that
default. To choose the tools for one part alone, set `TOOLS_KERNEL` for
the kernel, `TOOLS_PROGRAMS` for the programs and the libraries, or
`TOOLS_BOOT` for `/boot` and the boot blocks. Each is `native` or `cross`,
like the Makefiles' `TOOLS`.

Each case runs in its own directory in `obj/tests`, so that one case can be
compared with another, as `tests/bench`'s `BASE` does. The directory has the
suite's name for the cross compiler's build, with `-n` added for the build
made by the system's own tools. When the system's own tools build only some
of the parts, `-n` is followed by a letter for each part they build: `k` for
the kernel, `p` for the programs and `b` for the boot programs (`-nk`,
`-np`, `-nkp`).

The five suites that boot a program of their own take the same settings.
`tests/crt` and the process in `tests/user` count as programs, and
`tests/pm` and the other half of `tests/user` count as a kernel.
`tests/kernel` builds the kernel, its test programs and the boot programs,
each as the settings say. `tests/memtest` builds the boot programs and
memtest as `TOOLS_BOOT` says. Their directories are named the same way, so
`tests/crt` built by the system's own tools runs in `obj/tests/crt-n`.

## What each suite checks

This section describes most of the suites in more detail. The tables
above cover the rest.

- `tests/crt` checks the compiler's helper routines, with a small-model
  program (one segment of code and one of data) that runs in real mode.
  The program is built the normal way (`cc286`, `wlink`, `ne2aout.py`)
  and placed after the start-up code in `tests/harness/start.s`, or built
  by the system's own tools (`tools/ncc`, `as`, `ld -real`).
- `tests/ccom` checks the code that the tree's own C compiler generates.
  It is another small-model program in real mode, whose tests are compiled
  by that compiler, `usr/src/lib/ccom`, with the second pass for the 286,
  `usr/src/lib/ccom/i286`. Both passes are built for the host, and
  `tools/ncc` runs them on the host.

  The code that checks each value, `support.c`, is compiled the way the
  harness compiles a program, which is with the same compiler unless
  `TOOLS_PROGRAMS=cross` chooses the cross compiler. With the cross
  compiler, NASM assembles what the compiler under test wrote, and the
  cross tools link it, which tests the two compilers' calling conventions
  against each other. `REF=1` compiles the tests with the cross compiler
  too, which shows whether a test itself is right.

  `t_nd.c` is compiled with `-nd=ND`, so that its data segment (DS) is not
  its stack segment (SS), as in the kernel's network code. `nd.s` sets that
  DS when the file's code is entered, and gives the checks back their own
  DS. The tests run twice, once as the two passes leave the code, and once
  with `tools/ncc -O`, which has `c2` optimise the code
  (`usr/src/lib/c2/i286`). Everything else the compiler builds is built
  with `-O`.

  The suite ends by booting the kernel with programs that the system's own
  tools compiled, assembled and linked (`tools/cc -ccom`), with the C
  library they built. The root's `/etc/init` first runs one program built
  for the small model, again for the medium model (many segments of code
  and one of data) and again for the large model (many of both). Then it
  runs the tests above as one large-model program, with `support.c`
  compiled by the same compiler. Last, it runs the compiler as it compiled
  itself, giving the two passes a C file and `c2` an assembly file. Each of
  these must produce on the 286 exactly what it produced on the host.

  The library is in `obj/nlib`, where
  `make -C usr/src/lib/libc/i286 TOOLS=native` puts it and where
  `tools/cc -ccom` looks for it. By default the same tools build every
  program in the root, with the libraries that their Makefiles build
  (`make -C usr/src`).
- `tests/as` shows that the system's assembler makes the same objects as
  NASM. Both assemble one file with every instruction, the assembly code
  of the C library and of `ve`, the system call stubs for each model, and
  what the compiler writes in each model for the programs of `tests/ccom`.
  `tests/as/objcmp.py` reads the object files from NASM and from the
  assembler, and reports where they differ. Each assembler also makes an
  image of the boot blocks (`nasm -f bin`, `as -b`), and the two images
  must be identical to the byte. Last, the linker links two files that
  call each other far. The calls must become near calls when the files
  share a segment, and stay far when they do not.
- `tests/pm` checks the kernel's start-up and trap entry. It is a
  medium-model program that takes the place of the kernel's `main` and
  `trap`, linked with the kernel's own start-up (`usr/src/sys/i286`). It
  checks the descriptor tables, far calls between code segments, the far
  versions of the helper routines, memory above 1M, the clock interrupt
  and the 287. It also checks that each kind of protection fault arrives
  as the right exception and can be returned from.
- `tests/user` checks that a process in ring 3, the 286's least privileged
  level, can use the kernel but not harm it. It is two programs. A
  small-model program runs as the process. It makes system calls, passes
  the kernel addresses it has no right to, and tries everything a process
  must not do. A medium-model program is the kernel under it, with the
  kernel's own entry and copy routines and a stand-in for `trap` and
  `syscall`. The medium-model program carries the small-model one as data.
- `tests/kernel` builds the kernel and boots it with a root file system
  made by `tools/mkfs.py`, which the kernel loads as its RAM disk. Its
  `/etc/init` is a test program, which tests files, the break, `fork`,
  `execve`, `vfork`, `wait`, pipes, signals, faults and a 287 error. The
  test program runs twelve processes at once in five slots (a slot holds a
  process's kernel stack while the process runs). It also runs 24 processes
  that together need more memory than the kernel has available, so that some
  are swapped out and back in.

  The test program also asks for what the kernel must refuse: a signal
  trampoline or a `sigreturn` context with the kernel's own segments, the
  name of a socket that has none, a socket address of 2000 bytes, and
  program files whose headers give impossible segments. Each of these must
  end in an error or a signal, and the kernel must carry on. It then calls
  `recvfrom` with null pointers for the sender's address, which must work.

  The test program also makes files until the root file system runs out of
  inodes, and must then get the error "No space left on device". On the
  first boot, inode 1 is still free at that point. Unix never gives inode 1
  to a file, so the kernel must report the error then too.

  The next two boots add a hard disk that holds nothing the system uses,
  SCSI and then IDE. The test program writes to a partition of that disk,
  closes it and opens the drive again at once, while the blocks are still
  waiting in the driver. The blocks must reach their own partition and no
  other part of the disk ([disks](../docs/disks.md#tested-and-not)).

  The fourth boot runs the same test on a 486 with 64 MB (`CPU=486dx`),
  from a diskette that holds `/boot`, the kernel, and the root as
  `miniroot`, as the install diskette does. `/boot` must load the miniroot,
  and the kernel must use only the memory below 16 MB, which the test's
  processes then fill. `sysctl`'s `hw.model` must be 80486 on this boot, and
  80286 on the first. Only this boot has the segment registers FS and GS,
  which a 286 lacks. A process loads both with the selector of a segment
  and frees the segment, and must then get a fault when it uses either
  ([processes](../docs/processes.md#a-386-or-a-later-processor)).

  The test then boots eighteen more times with the root file system and
  the swap area on a hard disk: IDE, MFM, IDE on each of four 8-bit
  cards, SCSI, and IDE and SCSI on the PS/2 Model 50 (`CPU=m50`)
  ([disks](../docs/disks.md)). On these boots the test also reads and
  writes a partition directly and keeps files of 300K. It reads what it
  wrote through the device for the whole drive, where the partition's
  place is counted from the drive's first sector. Afterwards
  `tools/fsck.py` checks what the kernel left on the disk. On one boot
  every new process is made as when no memory at all is free for it, on
  the swap device ([processes](../docs/processes.md#swapping)). On
  another, a process forks 240 times while the swapper is short of
  memory, and each child must have its parent's memory as it was at the
  `fork`.

  Twelve of the eighteen boot from the hard disk itself, where the BIOS
  starts the boot block, which loads `/boot`, which loads `/unix`
  ([booting](../docs/boot.md)). Three others, loaded from a diskette, need
  cards that 86Box lacks, and are skipped unless the cards were added to
  86Box ([the emulator](#the-emulator)). On the IDE boot a second drive is
  the slave, and the IDE driver must find it.

  The next two boots stop once the network starts, and check that a device
  which answers wrongly cannot hold up the start. On the first of them, the
  IDE driver meets a second drive that shows ready but never takes the
  identify command, and must pass over it within 1 s by the emulator's
  clock. On the second, the Adaptec's probe first tries two parallel-port
  addresses, which do not read 0xFF as an empty port does, and the probe
  must pass over both within 2 s.

  The next two boots have an Ethernet card, and a kernel whose file was
  changed to say how to use the card, as `ne(4)` and `ec(4)` describe. The
  NE2000's driver must use the interrupt line it is given instead of
  looking for the card's own. The 3C503's driver must use the line it is
  given and the card's AUI connector. The last boot is on the Model 50
  with a 3C529, and the driver must read the card's port and interrupt
  line from the card's slot.

  `ONLY=ram,sd sh tests/run.sh kernel` runs only the boots named. The
  names are those of the cases in `tests/kernel/run.sh`.
- `tests/memtest` starts memtest as a user would, by typing its name at
  `/boot`. It starts memtest once from a diskette on the PS/2, with a
  `miniroot` beside it that `/boot` must not load, and once from a SCSI
  disk on the AT with 16 MB (`CPU=at`). memtest must report the memory each
  machine has. On the PS/2 memtest runs two passes, so that the second pass
  tests the memory that memtest's own code occupied during the first. While
  the first pass waits in its bit fade test, the harness changes a word
  through 86Box's automation socket (`runtest.py --poke`). memtest must list
  that word, with its address and the bit, and nothing else.
- `tests/libc` builds the C library and boots the kernel with a program as
  `/etc/init` that calls into each part of the library. The program is built
  for each of the three models. When the small-model program is done, it
  runs the medium-model program and then the large-model program. The
  large-model program has extra checks of its own, for `malloc` over many
  segments and for `__huge` pointers. With `TOOLS_PROGRAMS=native`, the test
  does the same with the library and the program compiled by the system's
  own compiler. That compiler has no `__huge`, so its large-model program
  uses `SEGADDR` to go through its block of more than 64K.
- `tests/system` checks the system as a person would use it. It builds the
  kernel, `/boot`, the library, the programs and the root file system as for
  a real machine, and boots them from an IDE disk. The root is not marked
  clean, so `/etc/rc` has `fsck` check it and then starts the system again.

  On the first serial port, the test waits for `login:`, types `root`, gives
  the shell and then the C shell some commands, edits a file with `ex` and
  `vi`, and uses `tcsh`'s line editor. Then it logs in with the keyboard on
  two of the console's screens, edits with `vi` on one, and checks what the
  screens showed. It checks that the display goes off when no key is
  pressed, that Shift turns it on again, and that `sysctl` cannot change the
  clock's rate (`kern.linehz`).

  Back on the serial port, the test adds a user with `adduser`, and makes,
  checks and mounts a file system. It runs `ps`, `vmstat` and `iostat`, and
  looks in the log for what the kernel and `logger` wrote there. It fills a
  small file system so that the kernel complains, and reads the accounting
  with `lastcomm` and `sa`. It does arithmetic with `expr`, `awk`, `bc` and
  `dc`, and uses `egrep` and `make`. It has the system's `yacc` and `lex`
  turn `awk`'s grammar and scanner into C, which must be the same C that the
  build's own `yacc` and `lex` made, and has `visudo` check `/etc/sudoers`.

  The test pings the loopback interface and logs in over it with `telnet` as
  the new user. That user pages through a file in `vi` with Page Down and
  Page Up, which only the `.exrc` that `adduser` gave the user maps. The
  user runs `ps`, `w` and `netstat`, and gives `cron` and `at` each a job
  that must run as that user. The user also runs commands as root and as
  `daemon` with `sudo`, edits a file in `/etc` with `sudoedit`, and changes
  the full name and the password. Root then finds each use of `sudo` in
  `/usr/adm/authlog`.

  Next the test sets up the Ethernet interface, an emulated NE2000 on the
  emulator's own network, and pings the gateway. The host logs in over that
  network with telnet, sends a file each way, and edits with `vi` in a
  window of 200 by 80. Then the test sets the date to 2031 and presses
  Ctrl-Alt-Del. The system must restart with its root clean, so that `fsck`
  does not check it, and `init`'s line about the reboot must be in the log.
  The restarted system must still have the date, which shows that `date` set
  the clock chip. A second boot, in an 86Box started again with the host's
  date, must find the chip years behind the root and take the root's time.
  Root logs in on the screen and halts the machine, and `tools/fsck.py`
  checks the disk ([porting a program](../docs/porting.md), [the
  console](../docs/console.md), [the network](../docs/network.md)).
- `tests/programs` boots the same system, with a file system of checks
  beside the root. Each check is a few lines for the shell and the output
  they must write, to the byte. The checks cover:
  - `sort`, `sed`, `diff`, `tar`, `patch`, `m4`, `compress` and the other
    programs that work on text and files;
  - `nroff`, which must format three of the manual's pages as the build did,
    and `man`;
  - `tbl`, `eqn`, `refer`, `spell` and the other programs that documents go
    through;
  - `zic` and `zdump`, and `/usr/adm`'s `daily`, `weekly` and `monthly`;
  - `cron`, which must notice a table that `crontab` installs in the same
    second in which `cron` reads the tables;
  - `disklabel`, `fsck` and the older checkers, `dump`, `restor`, `rdump`,
    `gcore`, `chflags` and `fstat`, with a second disk to write labels, file
    systems and dumps on;
  - `adb` on a program's core file, on the running program and on the
    kernel;
  - the games that can be played from a file.

  Then the test uses the programs that need a terminal: `more`, `man`,
  `script`, `lock` and `tset`; the games `battlestar`, `hack`, `backgammon`,
  `rogue`, `robots` and `hangman`; and `window`, `ve`, `less`, `jove`,
  `tip`, `qterm` and `tk`. `tip` connects to COM2 with each entry that
  `/etc/remote` has for that port, but without dialling, since there is no
  modem. The other end of COM2 must receive exactly the characters typed,
  and the test sends a line back. Last, the test stops the system with
  `shutdown`.
- `tests/network` boots the system with the Ethernet card, as in
  `tests/system`, and runs checks of the same kind as `tests/programs`. The
  card is the 8-bit NE2000 unless `NETCARD` names another. `dhclient` gets
  the machine's address again from the DHCP server of 86Box's network.
  `finger`, `rsh`, `rcp`, `tftp` and `ftp` are tested against their daemons
  on the loopback interface, as a normal user and as the anonymous user.
  Other checks test `tcpd`'s rules and a connection it refuses, and `nc`,
  `whois` and `traceroute`. On the Ethernet card, the test runs `rwhod`,
  `timed`, `ntpd` and `routed` with the programs that query them, and `hunt`
  looking for a game. An NTP server on the host (`tests/network/ntpd.py`)
  asks for a correction of an hour, which `ntp -s` must refuse and `ntp -sf`
  must make.

  For news, `inews` posts to a server on the host
  (`tests/network/nntpd.py`), and `newsetup` and `rn -c` find the articles
  there. `nntpd` serves news written by hand, with `nntpxmit` offering it
  articles and `nntpxfer` fetching articles from the host's server. `wget`
  fetches from a web server on the host (`tests/network/httpd.py`) and from
  `ftpd`, follows links, and fetches an `https` URL through a proxy on the
  host. `uweb` serves pages to `wget` and `nc`. It must refuse every request
  for a file outside its directory, and make clients wait when it has no
  files left to open for them. It must not send a file again to a client
  that has it, and it lists directories, one of them with names that HTML
  and addresses give a meaning to. `tinyirc` talks to an IRC server on the host
  (`tests/network/ircd.py`), which sends it lines that are too long, cut
  short or full of control characters, refuses a nick, and drops the
  connection. Mail is sent, read, received by SMTP and fetched by POP3.

  Then root reads the news with `rn`, and uses `rlogin` with and without a
  password. Root also uses `talk` to talk to a user whom the host has logged
  in with `telnet`, and whom `comsat` tells about a new letter ([the
  network](../docs/network.md#the-networks-programs)).

  The check `irq` pings the router eight times and then looks for the
  driver's message that the card's interrupt is not arriving. It shows a
  3C503 whose interrupt the driver left held back in the card's gate
  array, but only in an 86Box whose 3C503 obeys the gate array ([the
  emulator](#the-emulator)).
- `tests/nfs` tests the NFS server. The client is a program of its own on
  the host (`client.py`), because a real one sends only requests that are
  right. The harness forwards ports of the host to the machine
  (`runtest.py --forward`) and runs the client between two typed lines
  (`--host`). The client sends every request of NFS version 3, of the mount
  protocol and of `portmap`. It reads and writes files as users who may and
  who may not, makes, renames, links and removes them, and reads directories
  larger than one reply. It sends handles of files that are gone, handles
  with each byte changed, requests cut short, and noise, and it opens more
  connections than the server keeps. Then the server is stopped and started,
  and a handle from before must still work. Last, `/etc/exports` is changed
  to read-only. The client also prints how fast it could read and write.
  What the system printed and logged must match `expected`, and the file
  system is checked on the host. With `ONLY`, only the named checks of
  `client.py` run.
- `tests/nfsclient` tests the NFS client, with `unfsd` on the same machine
  as the server, so that a check can look at a file from both sides. A
  program (`files.c`) does about 200 things with files, once in a directory
  on the disk and once in a directory of the server, and must print the same
  both times. Then programs are copied there, run and compiled, and files
  are changed behind the client's back. The directory is mounted, unmounted
  and mounted read-only. The server is stopped, killed and started again
  while a file is copied, and `mount_nfs` is killed. While the server is
  stopped, two programs wait for the same directory, and commands that use
  other directories must still work. Two checks make `unfsd` say what no
  good server says: that a symbolic link is 2 GB long, and that an open file
  is now a device. Another check uses a small server on the host,
  `liar.py`, which answers with status codes that NFS does not have and has
  a file of 3 GB. The machine must shut
  down while the directory is mounted and its server is dead. When it starts
  again, `/etc/rc` must mount the directory from `/etc/fstab`.
- `tests/crash` checks that a panic leaves a crash dump that can be read. It
  boots the system from a hard disk whose swap area has room for a dump, with
  `/etc/crash` a link to `/usr/crash`. In its kernel, `tools/kpatch.py` has
  pointed a system call that no program makes at a function that is in no
  segment. A program that makes that call faults the kernel. The kernel
  panics, syncs the disks, writes its memory to the swap area and restarts,
  and `/etc/rc` has `savecore` save the dump and the kernel. Then
  `reboot -d` takes a dump without a panic.

  For each dump, the following must match `expected`, or `expected-cross` for
  the cross compiler's kernel, whose stack differs:
  - what `savecore` saved, and what it wrote in `/usr/adm/shutdownlog`;
  - the stack that `adb` finds in the dump, and the panic message;
  - the processes that `ps` finds there;
  - the table sizes that `pstat` finds.

  The test does this on an IDE disk and on a SCSI disk on the Adaptec, and
  each disk's driver writes its own dump
  ([disks](../docs/disks.md#crash-dumps),
  [debugging](../docs/debugging.md#crash-dumps)).
- `tests/quota` checks that the kernel enforces disk quotas. It boots the
  system with `/home` on a separate file system, marked `rq` in `/etc/fstab`,
  so that `/etc/rc` makes its quota file and turns its quotas on. A user,
  `quser`, has a home directory there. Root gives the user limits with
  `edquota`. The user writes past the soft limits, where the kernel warns, up
  to the hard limits, where the kernel refuses. The user then logs in three
  times, each login using up a warning, until the soft limits act as hard
  limits. Then the user removes files, which gives their space back. Root
  turns the quotas off, gives the user a file, has `quotacheck` count it, and
  restarts the system. What `quota`, `repquota` and the kernel print must
  match `expected` ([configuring](../docs/configuring.md#disk-quotas)).
- `tests/bigdisk` checks disks of more than 2 GB, and disks shared with
  another system. `partition` must limit the root to 2047 MB, and must warn
  before it takes over another system's partition. `newfs` and `mkfs` must
  refuse to make a file system of 2 GB.
- `tests/fdisk` checks `fdisk` on a second disk that another system has
  the first 100 MB of. `fdisk` must print the table in the geometry the
  BIOS has for the disk, add a 2.11BSD partition, move the bootable flag,
  and keep the other system's program in the first sector. A first sector
  with no partitions must get the program of `/mdec/mbr`. `install` must
  print the table and offer the 2.11BSD partition if there is one, and
  ask again if `fdisk` leaves none. `partition` must divide the 2.11BSD
  partition, and with `-w` the whole disk, after emptying the table, and
  must warn when that erases another system's partition. `fdisk` must
  make no partition past the end of the disk after its geometry is
  changed, and must keep the boot block of a disk that is all 2.11BSD's.
  On such a disk, IDE or SCSI, `fdisk` and `install` must say that
  2.11BSD uses the entire disk, and `fdisk` must write no partition
  there unless the answer to its question is `y`.
  While a partition of the disk is in use and the table gives 2.11BSD
  another part of the disk, `fdisk` must say to reboot, and `partition`
  and `install` must stop. The first sector must be right after each
  step, and what the programs print must match `expected`
  ([disks](../docs/disks.md#the-whole-drive)).
- `tests/mx` checks that `sendmail.MX` follows a domain's MX records, the
  entries in the name service that say which hosts take its mail. It boots
  the system with `sendmail.MX` installed as `/usr/sbin/sendmail`, as its
  Makefile would install it. (The build makes `sendmail.MX` but does not
  install it.) Root has it deliver a letter locally, one by an alias that
  `newaliases` has just rebuilt, and one with the configuration frozen. Then
  root has `named` serve a domain whose relay has three MX records. The two
  preferred records name hosts that do not exist. `sendmail` sends a letter
  by SMTP, through the host the third record names, to the system's own
  `sendmail` daemon, which was started while the machine had another name. A
  letter for a relay that is not a host comes back at once. What these
  programs print must match `expected`
  ([sendmail.MX](../usr/src/usr.sbin/sendmail.MX/README.286)). The test also
  has the Makefile compile `Version.c` when `version.c` is the newer file, as
  it can be in a clone, and when `Version.c` is missing and has to be made.
- `tests/slip` checks IP over a serial line. It boots the system with
  `/etc/rc.conf` assigning COM2 to `sl0`. The other end of the line is the
  harness (`runtest.py --slip`), which sends back each packet with its source
  and destination swapped, so that the system talks to itself across the
  line. Root pings the far end, with packets that fit in one frame and
  packets that IP fragments, copies `sh` there and back with `rcp`, and runs
  a command there with `rsh`. The output must match `expected`, and neither
  `sl0` nor IP may count an error ([the
  network](../docs/network.md#slip)).
- `tests/serial` checks the serial port driver where the kernel and a
  terminal share a port, and where a port is closed. Root is logged in on
  COM1, which is also where the kernel prints its messages. A program,
  `kmsg`, writes 150 lines of capital letters to its terminal, and before
  each line makes a system call that fails. It has set the kernel's
  `sctrace` ([debugging](../docs/debugging.md)), so the kernel prints a
  message for each of those calls while the terminal's output is going out
  of the same port. Every letter must arrive, in order, and every message
  whole. Then root writes a line to COM2, which opens the port and closes
  it. The harness types at COM2 while it is closed (`runtest.py --com2`,
  `--type2`), and root writes a second line there. COM2 must have sent the
  two lines and nothing else ([the serial
  ports](../docs/console.md#the-serial-ports)).
- `tests/lp` checks what a printer on the parallel port receives. It boots
  the system with 86Box's generic text printer there (`runtest.py --lpt`),
  which saves what it prints as text. Root prints more than a page directly
  to `/dev/lp0`, and a file that contains a tab, a carriage return, trailing
  spaces and a form feed. Then it prints three lines and that file with
  `lpr`. What the printer printed must match `printed`, and what `lpq` and
  `lpc` print must match `expected`
  ([the console](../docs/console.md#the-parallel-port)).
- `tests/mouse` boots the system twice, once with 86Box's PS/2 mouse and
  once with its Microsoft serial mouse on COM2 (`runtest.py --mouse`). Root
  logs in on the screen and starts `moused`, and the harness works the
  mouse there (`--point`), from the top left corner, where the pointer stops
  however far it moves. Three clicks copy a line, which the right button
  pastes at the prompt and the shell runs. Two clicks copy a word, and a
  drag along the row copies the row without its trailing blanks. The test
  pastes each of these to `read`. Then a program sets xterm's mode 1000 and
  reads the report of a click. What these write to COM1 must match
  `expected`, and the PS/2 run must find the mouse ([the
  console](../docs/console.md#the-mouse)).
- `tests/video` boots the system five times on the AT clone, with IBM's
  MDA, a Hercules card, IBM's CGA, and IBM's EGA with its colour monitor
  and with its monochrome one, in place of the clone's VGA (`VIDEO`,
  `runtest.py`). `tests/system` covers the VGA. Root logs in on the
  first, second and fourth screens and writes a line on each. The
  screens the harness saves must show that each screen has its own text
  and none of another's, and that the first screen is as it was when it
  is shown again. Then `awk` writes 4,000 lines on the first screen
  while the harness shows the second screen and the first again, eight
  times. An MDA has memory for one screen, so the console copies
  screens there, and a switch has to wait while a screen is being
  drawn. The second screen must keep every row, and the first must end
  with `awk`'s last lines in order. The mouse's pointer must be one cell
  on whichever screen is shown. Then the display must go off after two
  idle seconds and come on again when Shift is pressed. The harness
  judges that from the picture 86Box draws, because these adapters'
  registers cannot be read. 86Box's MDA draws its picture even when it
  is turned off, so the MDA's run leaves that check out. `ADAPTERS` in
  the environment names the adapters to test, if not all of them ([the
  console](../docs/console.md#the-screens)).
- `tests/fpu` shows that a program gets the same results from the kernel's
  emulated 287 as from a real one. It boots the system three times on the
  PS/2: once with 86Box's softfloat 287 (`FPU=softfloat`), which works out
  each result to the bit as a 287 does, and twice with no 287 (`FPU=none`),
  where the kernel emulates it. On the third boot the kernel's `fpslow` is
  set, which keeps the emulator from its fast path in assembly, so that
  its C code runs every instruction. Root compiles `fpcheck.c` and runs it.
  `fpcheck` tests arithmetic in `double` and `float`, conversions to and
  from integers and text, and the math library. It then repeats the
  arithmetic in each rounding and precision the control word sets, and
  prints each result as the bits of the double. It runs each arithmetic
  instruction in each of its forms on infinities and zeros, with affine
  infinity, which is the only kind 86Box's 287 has. And it tries a store
  through the null selector, which must be a segmentation violation. Then
  `awk` computes, and makes `/dev/fd` and the ptys as `MAKEDEV` does. Last,
  a program whose 64K of code is nothing but 287 instructions runs for
  three seconds, and the system must carry on meanwhile. What all of this
  prints must match `expected` on the three boots. The kernel must say that
  it found the 287 on the first and emulates it on the others, and
  `sysctl hw.floatingpoint` and `vmstat -s` must agree
  ([processes](../docs/processes.md#the-287)).
- `tests/tape` boots the system from a SCSI disk with two of 86Box's tape
  drives on the same Adaptec (`runtest.py --tape`). One is an Archive Viper
  150, a QIC drive with 512-byte blocks, with a blank tape. The other is an
  Archive Python, a DAT drive with variable-length records, with a tape that
  the harness wrote, which holds a tar archive and four records of different
  sizes. Root reads the DAT tape with `tcopy`, `tar` and `dd`. It writes two
  archives on the QIC tape, finds each again with `mt`, moves over blocks,
  and reads each file up to its file mark. It dumps a file system to the QIC
  tape and restores it onto another, with commands for the disk and the tape
  outstanding on the adapter at the same time. It writes the DAT tape with
  `ansitape` and reads it back, then does the same with `tar`. Last, it
  ejects the QIC tape. The output must match `expected`, and the host must
  find the archive written to the DAT tape
  ([tapes](../docs/disks.md#scsi-tapes-sysi286atstc)).
- `tests/uucp` has the system call itself with both of UUCP's protocols, `t`
  and `g`. `/etc/uucp/L.sys` lists the system twice. As `loop`, it is called
  by TCP, where `inetd` starts `uucpd`. As `ploop`, it is called over a
  direct line that is a pty, with a `uucico` at the other end. By TCP, root
  queues a file and a program to send, with a letter by `uux` to `rmail`. By
  the pty, it queues a program to send and a file to fetch. It runs `uucico`
  for each, and then `clean.daily`, as `daily` does. What arrived, and what
  `uuname`, `uusnap` and `uulog` print, must match `expected`
  ([UUCP](../usr/src/usr.bin/uucp/README.286)).
- `tests/fortran` boots the system with Fortran programs in `/root`, which
  root compiles with `f77` and runs. They test control flow, arithmetic,
  subprograms in two files, characters and files. One is in Ratfor, and one
  is compiled both as written and as `struct` rewrites it. `efl` translates
  upstream's tests. What they print must match `expected`, which was worked
  out from the programs, because there is no other Fortran compiler to
  compare with. Also, what `f77 -O -S` makes of `libU77`'s `ioinit.f` must
  be `tools/build/ioinit.s`, which the host build uses in its place. When
  the two differ, the test puts the system's version in
  `obj/tests/fortran` for `tools/build` ([the
  toolchain](../docs/toolchain.md#fortran)).
- `tests/pascal` boots the system with Pascal programs in `/root`, which
  root translates with `pi` and runs. `px` runs the programs that test
  control flow, and arithmetic including how numbers are written out. `pix`
  runs the programs that test sets, arrays, records and pointers. Other
  programs test files, the input as an object that runs itself, Berkeley
  Pascal's own built-in routines, and each error that `px` finds, with the
  calls it occurred in. `pxp` pretty-prints a program, both plain and with
  how often each part ran. What they print must match `expected`, which was
  worked out from the programs and from how `px` prints
  ([Pascal](../usr/src/ucb/pascal/README.286)).
- `tests/prof` boots the system with a C program and a Fortran program in
  `/root`. Root compiles them with `cc -p` and `f77 -p`, runs them, and
  reads what they leave in `mon.out` with `prof`. The number of calls to
  each of some functions must match `expected`. The times are not compared,
  and the test only checks that the function that takes the most time had
  some ([profiling](../docs/debugging.md#profiling)).
- `tests/bench` boots the system and runs `bench`, this port's benchmark.
  The harness times each test by the marks `bench` writes, and samples where
  the processor is executing. The suite prints how long each test took and
  leaves `tools/kprof.py`'s report of where the time went. It is run for
  those results, and to compare one build with another. It fails if `bench`,
  the timing or the profile does not work. It also tries `top`, `tracebuf`
  and `sysctl` along the way, and fails if any of them does not work
  ([performance](../docs/performance.md)).
- `tests/soak` boots the system with an Ethernet card and loads it for
  eight hours of the emulated machine's time, which take 50 minutes
  (`HOURS`). The load comes in cycles of about 52 minutes. In each cycle
  two shells run the checks in `tests/soak/checks`, one in the opposite
  order to the other. The checks compile a program in both models, copy
  a tree and compare it, sort, edit, compress, format manual pages, do
  arithmetic, make hundreds of processes, start a program hundreds of
  times and check the arguments it gets, and fetch files over the
  network. Each must write exactly what its entry says, every time. Four
  more processes take three quarters of the free memory meanwhile and
  check that it holds what they wrote, so the system swaps all through
  the cycle. When a cycle ends, `fsck` checks the file system the checks
  worked in, and the system prints its counters with nothing running:
  how full the kernel's tables are, the swap space and memory in use,
  the network's buffers, and the size of every process.
  `tests/soak/report.py` makes a table of the counters, one line a
  cycle, and fails the run if a counter keeps rising, which is what a
  leak looks like. It also fails the run if the kernel printed a
  complaint, if a slot of the process table is on none of the kernel's
  lists, or if the system's clock and the emulated machine's differ. The
  table is in `report.txt` in the run's directory. You can make it while
  the run is still going, with `python3 tests/soak/report.py` and that
  directory. `MINUTES=1` runs a single cycle, to try a change to the
  suite itself.
- `tests/vt` checks the console's terminal emulator, which touches no
  hardware, so it is built with the host's C compiler and runs on the host.
  The test checks what each sequence leaves on the screen, where it leaves
  the cursor and what the terminal answers, against what a VT102 would do.
- `tests/ve` tests the editor `ve`, built for the host in the same way,
  from the same sources as the system's `ve`. It uses the system's termcap
  library. `tests/ve/host` stands in for what `ve` gets from the 286:
  segments, which come from `malloc` here, copying between segments, and the
  terminal, of which there is none. The file that `ve`'s blocks go to can be
  made to fill up (`VEFULL`). Each check in `tests/ve/checks` types keys at
  `ve` and gives what it must leave in a file or on the screen. `check.py`
  works out the screen from what `ve` wrote, as a terminal would. The
  checks run twice. The first time `ve` gets the keys one at a time, as
  when they are typed, and draws the screen after each. The second time
  it gets them together (`VEAHEAD`), as when text is pasted, and does not
  draw the screen between them. Both must end with the same file and the
  same screen. These checks do not show that `ve` runs on the system,
  which `tests/programs` does.

## Not done, or not tested

- The only large-model programs are `window`, `make`, `gzip`, `wget`,
  `pkg`, `sudo`, `visudo` and `c2l`, the large-model build of `c2`. A
  program moved to the large model needs checking first
  (`tools/lmlint.py`), and so does each library it uses except the C
  library, which has been checked. A program that
  reads kernel structures with pointers in them, as `top`, `ps` and `w`
  do, cannot be moved, because the kernel's pointers are two bytes.
- `csh`'s file name completion, and `tcsh` as a login shell, have not
  been tried.
- `kermit` has sent and received files across a pty, but not yet across
  a serial line. `rn` and `inews` have had no news server except
  `tests/network`'s.
- `ex` saving the file it was editing when its terminal hangs up has not
  been tried. Only its `preserve` command has, which runs the same
  `expreserve`.
- For the network programs, `tests/network` has only the machine itself
  to talk to, and the emulator's gateway for one hop of `traceroute`.
  Nothing has been tried against another system's `ftpd`, `rlogind` or
  `rwhod`, and no name has been looked up with another machine's name
  server. In the test, `rwhod`, `timed` and `routed` hear only their own
  broadcasts, and `ntpd` has a peer that never answers. `rexecd` is
  given its request by `nc`, because there is no client for it except
  the library's `rexec`. `ftp`'s macros, its `.netrc` and its transfers
  between two other machines have not been tried. Neither has `tftpd`
  writing anywhere except to a file prepared for it, nor `talk` with
  another machine. No letter has been sent to another machine, because
  `sendmail.cf` sends such letters to a relay, which has to be named for
  the network, and none has arrived from any machine but this one.
- `tests/programs` gives each program that works on text and files one
  check or a few, not one for every option. `su` is tried only from
  root, which is not asked for a password. `lock` is tried only with a
  key typed for it, not with the user's password, and `shutdown` only to
  halt at once. `more` is not asked to search or to start `vi`.
- `lex -r`, for Ratfor, has not been tried, and neither has `awk` saving
  and restoring itself (`-S` and `-R`). `make` has not been tried with
  archives, with its built-in rules, or with anything but the simplest
  description file.
- The games that can be played from a file are given a move or two, and
  six are started at a terminal and left, so none is played to the end.
  `hunt` has not had a player, `sail` has not had two ships, and `monop`
  has not had a game saved and restored.
- `/usr/adm/daily`, `weekly` and `monthly` have been run by hand, not by
  `cron` at their times. `zic -l` and `TZ` have been tried only with
  zone names. `acctd` stops when the file system is nearly full, but
  `syslogd` does not, and the logs are trimmed only as often as the
  scripts run.
- `iostat`'s seek times (`msps`) are 0. An IDE or SCSI drive seeks by
  itself, so its driver counts no seeks, as upstream's MSCP driver
  counts none. Upstream's drivers count seeks where they give the drive
  a seek to do.
- `newfs -i 65536`, which its manual allows, passes `-i 0` to `mkfs`,
  because 65536 does not fit in a 16-bit `unsigned int`. `mkfs` prints
  its usage message and makes nothing. This bug is upstream's, and has
  not been fixed.
- A program whose data segment reaches nearly to 64K overflows its
  stack into its heap without a fault ([processes](../docs/processes.md)).
  `tools/stackuse.py` estimates each program's deepest calls from its
  code, but not how deep its recursion goes, which its input decides.
- The tests run only in the emulator. [Hardware](../docs/hardware.md)
  lists what people have used in real machines.

## The system building itself

`tests/self/run.sh` shows that the system can build its own kernel and
start from it. The script boots the system from a hard disk that holds the
sources in `/usr/src`, and has the system build `/boot`, run `config`
and build the kernel. The test compares each object file, the kernel,
`/boot`, and what `config` writes with what the same sources produce on
the host. Last, the system builds the kernel again so that its version
line says it was built on the system, and installs that kernel with
`/boot`, and the machine restarts. The machine must come up on the new
kernel, and root must log in. `PARTS=stand` builds only `/boot`, and
`PARTS=kernel` only the kernel.

`tests/self/progs.sh` has the system build the compiler, the
libraries, the programs, the files that are not programs, and the
manual. It runs `make build` and `make installsrc` in `/usr/src`, or
`make` and `make install` in each directory it is given
(`sh tests/self/progs.sh lib/libc bin/sed usr.bin/yacc man`). `make`
must also not report that a command failed, since a Makefile that runs
`make` in its subdirectories carries on after a failure. The root the
machine started with is the one the same Makefiles built on the host.
After the build, the root must be as it was before, name for name:

- each file, with its contents, mode, owner, group and other names;
- each directory, with its mode, owner and group;
- each device and symbolic link.

A library contains the date it was built and the owners of its
members, so the test compares the library member by member. It checks each
member's name and contents, in order, including the table of contents.
Nothing may be missing and nothing may be new, except:

- what a running system writes (`tests/self/running`);
- the `NAME.old` files that `tcsh`'s and `init`'s Makefiles keep of
  what they install over;
- the compiler's `oc0`, `oc1`, `oc2` and `oc2l`.

Every program in the root whose sources are in those directories must
have been installed. So must every library in `/lib` and `/usr/lib`,
and every manual page whose source is in one of those directories. A
page has the date it was formatted at its foot, and is compared
without it. The files in `tests/self/differs`, below, are not compared.

All of this takes half a day of the 286's time, so it is run for a
release, not for each change. For a change, run
`sh tests/self/changed.sh`, which checks it first on the host and then in
emulators.

The host builds the root with the same Makefiles, without booting ([the
host build](../docs/build-internals.md#the-host-build)).
`sh tests/make/run.sh` builds the root and compares it with
`tests/make/list`, which gives each file, directory, device and link,
with its mode, owner and group. The build and comparison take five
minutes the first time, one or two after a change, and seconds when
nothing the root is built from has changed (`build.sh` keeps the root it
built). `HOST=1 sh tests/self/run.sh` builds `/boot` and the kernel with
their Makefiles the same way, and compares the output, object by object
(`tests/self/host.sh`). The host's builds show that the Makefiles name
the right files, flags and order, and install each file where the system
has it. They do not show that the system's `make` reads the Makefiles
the same way, or that the tools do the same on the 286 as on the host.

`tests/self/differs` lists what the system does not build the same way,
which `tests/self/progs.sh` does not compare. The Makefiles of
`backgammon` and `pi` write the date or time into them, and `strfile -r`
shuffles `fortune`'s table by the time. The list also has `adventure`'s
game and `phantasia`'s `void`. `tests/programs` and `tests/network` can
boot the root that `tests/make` built, given as `ROOTFS`.

`changed.sh` then boots emulators, at most three at once, to build only
what the changed files are part of (`tests/self/parts.py`). The compiler
and the kernel go to one machine, and the directories are shared out among
the others by how many files each has. Each machine boots the root that
`tests/make` built. It runs `make` in the directory whose Makefile builds
a changed file, in the directories of the programs whose sources include
that file, and for the kernel or the boot programs. Two kinds of change
have the system build more:

- After a change to the build tools, or to a header in `/usr/include` or
  `sys/h`, the system builds its compiler (`tests/ccom/self.sh`), the
  kernel, and one program of each model: `sed`, `csh` and `make`.
- After a change to the host build, or to what writes `/usr/src` for the
  system, the system builds the five programs that the host check does not
  cover, because their Makefiles build and run helper programs: `awk`,
  `tcsh`, `ex`, `battlestar` and `hack`.

`changed.sh -n` says what it would build, and why, and runs nothing.

`tests/self/progs.sh` and `tests/self/changed.sh` boot the machine with
a faster processor unless `CPU=286` is in the environment. In place of its
286, the machine then has IBM's 486SLC3 at 100 MHz, an upgrade for this
same machine (`tests/harness/86box-486.cfg`). What the system builds on
the 486SLC3 is identical byte for byte, in less than half the time. A
build on it shows nothing about whether a 286 runs the system. `run.sh`
and the other suites, which run on the 286, show that.

`sh tests/self/split.sh` runs all of `tests/self/progs.sh`, one
directory at a time, on two or three emulators at once, each with a
fixed share. Three is the most, since each emulator keeps one host
processor busy for as long as it runs. With the faster processor,
`split.sh` takes a quarter of an hour. `make build` takes longer than
building the directories one at a time, because it builds the C library
twice, and the compiler twice as well. With the faster processor,
`make build` and `make installsrc` took 4 hours 37 minutes, which was
42 minutes of the host's time.

## The emulator

The emulator is [86Box](https://github.com/86Box/86Box), set up as an
AT-compatible 286 with a 287 and one wait state (`tests/harness/86box.cfg`).
It emulates a real 286, which faults on anything a 286 lacks.

`EMU=qemu` uses `qemu-system-i386` instead, which proves less, because it
runs 386 instructions and does not enforce segment limits or the write
protection of code segments. A program that goes past the end of a
segment gets a fault on a 286. In QEMU the program reads or changes
whatever memory is there, and carries on. `tests/pm` checks all three, so
it refuses to run under QEMU, and the suites that boot the system need
86Box too.

`tests/qemu` is the exception. It checks that the system runs in QEMU, as
[Installing](../docs/install.md#in-qemu) says it does. It types at the
serial port, so it does not check QEMU's screen or keyboard. In QEMU the
harness takes only some of its options, which `runtest.py` lists under
`EMU`. The system's disk has to be on the first IDE channel, where
`-drive file=disk.img,format=raw` puts it. A disk added with
`-device ide-hd` and no `bus=ide.0` goes on the second channel, which the
system does not use ([the AT disk
controller](../docs/disks.md#the-at-disk-controller-sysi286atwdc)).

Variables in the environment change the machine that the harness sets up.
With `CPU=486`, the same machine has IBM's 486SLC3 at 100 MHz in place of
the 286 (`tests/harness/86box-486.cfg`), which does the same work in less
than half the time. It is for the tests of what the system
builds from itself (`tests/self/changed.sh`, `split.sh`), which compare
bytes. It is not for any test that is meant to show that a 286 runs the
system.

With `CPU=fast`, the same machine has a 286 at 25 MHz, the fastest 286
86Box has, with no wait states and 86Box's fast timer chip
(`tests/harness/86box-fast.cfg`). 86Box sets no speed limit for the
PS/2, so the PS/2 keeps the 25 MHz the configuration gives it. The
processor is still a 286, which faults on anything a 286 lacks, so
`CPU=fast` is for any test except those that time the system
(`tests/bench`, [performance](../docs/performance.md)). A suite that waits
on the machine more than on typed steps gains the most, and `tests/system`
took 46 seconds instead of 73.

With the automation socket, the harness runs 86Box as fast as the host
can, whichever processor the machine has. The processor's speed
sets how much emulated time the work takes. That in turn sets how much
of the host's time goes on what 86Box does each emulated second for the
clock, the devices and the screen. 86Box's exact timer chip, its default
for a 286, steps through each of its 1.19 million counts a second, and
took more of the host's time than the emulated 286 did.

With `CPU=at`, the machine is the one a release ships. It is a GW-286CT
GEAR, an AT clone with the C&T SCAT chipset, at 25 MHz with a 287 and 16 MB
(`tests/harness/86box-at.cfg`, [releases](../docs/release.md)). Each machine's
CMOS memory is the file in `tests/harness` named for it, here
`gw286ct.nvr`.

With `CPU=486dx`, the machine is an AMI 486 board with the C&T CS4031
chipset and AMI's BIOS of 11/11/92, with a 486DX2 at 66 MHz and 64 MB
(`tests/harness/86box-486dx.cfg`, `cs4031.nvr`). It has more memory than
a 286 can address, and its BIOS reports 64512K above 1M. `tests/kernel`
boots the system there.

With `CPU=m50`, the machine is an IBM PS/2 Model 50 with a 10 MHz 286, a
287 and 2 MB (`tests/harness/86box-m50.cfg`, `ibmps2_m50z.nvr`). Its slots
are Micro Channel ones, so its IDE disk is on a McIDE, its SCSI adapter
is an AHA-1640, and its Ethernet card is a 3C529. `--net 3c529`, which
`NETCARD=3c529` gives, chooses this machine by itself. `runtest.py`
writes the cards' settings to the CMOS memory, as the machine's Reference
Diskette would.

`runtest.py` changes the PS/2's CMOS memory to match the diskettes
given with `--fda` and `--fdb`. The other machines' CMOS memory has a
1.44 MB drive A and no drive B, so they take only `--fda`, with a 1.44
MB diskette. A `--diskette` step changes the diskette in drive A while the
machine runs, as someone at the machine would.

With `MEM` in the environment, in K, the PS/2 has that much memory in
place of 4 MB. Its CMOS memory says so too, because otherwise the BIOS
stops at error 164. `MEM=1024` is the least the system runs in. With
`MEM=1024`, `tests/system` expects the second read of a file to read the
disk, since 64 buffers keep no file data, and `tests/programs` passes with
`TIMEOUT=4800`, since swapping makes it slower. Two of `tests/programs`'
checks exist for 1 MB, and pass without swapping when the machine has
more. `compress-many` runs the largest program, the
16-bit `compress`, while 18 other processes wait, and `toobig` asks for
memory until it is refused. `tests/netinstall` and `tests/flinstall` pass
with `MEM=2048`, but cannot work with 1 MB, because the install diskette's
root takes 800K of memory above 1M, and a 1 MB machine has only 384K
there.

With `FPU=none` in the environment, the PS/2 has no 287, and the kernel
emulates one (`tests/fpu`). The CMOS memory says that there is no 287,
because otherwise the BIOS stops at error 162. With `FPU=softfloat`, 86Box's
287 works out each result to the bit, as a real 287 does. By default 86Box
uses the host's doubles, which can differ in the last bit of a long double.

`runtest.py` works with a released 86Box, which opens a window and runs in
real time. It works better with an 86Box built with the automation socket, a
build option in 86Box's source that no release has turned on at the time of
writing. With such a build there is no window, and the helper-routine tests
take 3 seconds instead of 23. When a test gives no result, `runtest.py` also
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

86Box's XT-IDE card is a rev 1. `tests/harness/86box-xtide.patch` adds a
setting to it that makes it a rev 2, an XT-CF or a Lo-tech 8-bit IDE
adapter instead, for `runtest.py --hd IMAGE,...,card:TYPE`. The patch was
made against 86Box's master of November 2026. Apply it to 86Box's source
with `git apply` before building. `tests/kernel` boots from each card that
the 86Box it runs has (`runtest.py --cards`), and skips the rest.

86Box's 3C503 requests its interrupt whether or not the card's gate
array is told to hold it back, so a driver that never lets it through
still works there. `tests/harness/86box-3c503.patch` makes the card obey
the gate array. It is applied and built in the same way.
`tests/network`'s check `irq` with `NETCARD=3c503` needs it to prove
anything, and passes without it.

86Box's Adaptec adapter never sets its flag that says the SCSI bus was
reset, so a driver that takes the flag for a fault still works there.
`tests/harness/86box-aha.patch` makes the adapter set the flag after a
driver resets the bus. It is applied and built in the same way.
`tests/kernel`'s boot `sdlost` and the SCSI dumps of `tests/crash` need
it to prove that the driver accepts the flag, and pass without it.
