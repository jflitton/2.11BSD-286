# The tests

What each suite checks, and how the harness and the emulator run
them. How to run them, and which one a change needs:
[Building and testing](../docs/building-and-testing.md#testing).

## The harness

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
- give the machine an NE1000, NE2000, 3C503 or 3C509B on a network inside
  the emulator, so that the host can telnet to the machine as a terminal of
  a given type and window size.

## The suites

```sh
. tools/env.sh
tests/crt/run.sh        # the compiler's helper routines
tests/pm/run.sh         # the kernel's start-up and trap entry
tests/user/run.sh       # a process in ring 3
tests/kernel/run.sh     # the kernel, with a test program as init, booted
                        # from a RAM disk and then from five hard disks
tests/libc/run.sh       # the C library, with a test program as init, in
                        # each model
tests/ccom/run.sh       # the system's own C compiler, run on the host:
                        # the code it generates, as it is and again as
                        # c2 improves it, and a program it compiled in
                        # each model, assembled and linked by the
                        # system's as and ld; the same checks in the
                        # large model, run on the system; and the
                        # compiler's two passes and c2 as the compiler
                        # compiled them, run on the system too
tests/ccom/self.sh      # the system making its compiler: cc, cpp, the
                        # passes, as, ld and the rest, twelve programs
                        # from their sources on the 286, twice, the
                        # second time with the programs it had just
                        # made; each must match the host build's copy
tests/self/run.sh       # the system making itself: the kernel and
                        # /boot, from /usr/src on the 286, each matching
                        # the host build's copy; installed, and started
                        # again (docs/building-on-the-286.md)
tests/self/progs.sh     # the system making its compiler, libraries,
                        # programs, share's files and manual with
                        # upstream's Makefiles, make build in /usr/src,
                        # and installing them: the root afterwards must
                        # be as it was before
tests/make/run.sh       # upstream's Makefiles run on the host, with no
                        # emulator: the root they make must have each
                        # file, directory and device tests/make/list
                        # has, with its mode, owner and group, and no
                        # more
tests/self/changed.sh   # only the parts of tests/self and tests/make
                        # that a change calls for: the Makefiles run on
                        # the host with no emulator, then up to three
                        # emulators at once for what the changed files
                        # are part of
tests/self/split.sh     # all of tests/self/progs.sh, a directory at a
                        # time, shared between two or three emulators
                        # at once
tests/floppy/run.sh     # the system formatting diskettes and making
                        # ones that start it, of 1.44 MB and 1.2 MB,
                        # and the machine started from each; one of
                        # 720K for tar and for a file system
tests/install/run.sh    # the system making the install diskette; a
                        # machine with an empty hard disk boots that
                        # diskette, restores a dump of the root, and
                        # starts from its hard disk
tests/netinstall/run.sh # the same install diskette, and the machine
                        # installing the system's packages over the
                        # network from a server on the host, with its
                        # address by DHCP (ADDRESS=typed: with the
                        # addresses typed): its root must match the
                        # build's, and it must start from its hard
                        # disk and get its address by DHCP again
tests/disk/run.sh       # the system setting up a second hard disk, the
                        # way upstream's docs do: a label, a dump of the
                        # root restored, the boot block, and the
                        # sources; the second disk must hold what the
                        # first has, and must start the system both by
                        # itself and from the first disk's /boot (wd(1))
tests/memtest/run.sh    # memtest, which /boot loads to test the
                        # memory: from a diskette on the PS/2, two
                        # passes, with one word changed during the
                        # first pass, which memtest must list; and one
                        # pass on an AT with 16 MB
tests/as/run.sh         # the system's assembler against NASM: files
                        # that both assemblers must turn into the same
                        # object, the kernel's assembly and the boot
                        # blocks among them (no emulator)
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
                        # who gives cron and at something to run and
                        # uses sudo, and
                        # from the host over an emulated NE2000, as an
                        # xterm in a big window; reboots with
                        # Ctrl-Alt-Del and comes up with its root clean
                        # and the date it was given; boots again with
                        # the clock chip years behind the root
tests/crash/run.sh      # crash dumps: the kernel made to panic, and
                        # reboot -d, on an IDE disk and a SCSI one, each
                        # dump saved by savecore and read with adb, ps
                        # and pstat
tests/quota/run.sh      # disk quotas: limits given with edquota, filled
                        # past the soft ones to the hard ones, the
                        # warnings at login used up, counted again with
                        # quotacheck and kept as the system starts again
tests/mx/run.sh         # sendmail.MX in place of sendmail: letters
                        # delivered locally, and sent by SMTP to the
                        # exchanger an MX record names
tests/slip/run.sh       # SLIP on COM2, whose far end sends each packet
                        # back as its own: pings, and a program sent
                        # and fetched with rcp
tests/lp/run.sh         # a printer on the parallel port: printing to
                        # /dev/lp0 and by lpr, and what came out
tests/mouse/run.sh      # a PS/2 mouse and a serial one: moused copying
                        # and pasting on the screen, and a click
                        # reported to a program
tests/fpu/run.sh        # the 287 and the kernel's emulator of it: a
                        # program compiled and run, and awk making /dev,
                        # on a PS/2 with a 287 and on one without, the
                        # same to the bit on both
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
tests/vt/run.sh         # the console's terminal emulator, built and run
                        # on the host
tests/ve/run.sh         # the editor ve, also built and run on the host:
                        # what it makes of a file and the screen it
                        # draws (no emulator)
```

Some tests boot the system as a real machine would have it: `tests/system`,
`tests/network`, `tests/programs`, `tests/crash`, `tests/quota`, `tests/mx`,
`tests/slip`, `tests/lp`, `tests/mouse`, `tests/fpu`, `tests/tape`, `tests/uucp`, `tests/fortran`,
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

The five suites that boot a program of their own take the same settings.
`tests/crt` and the process in `tests/user` count as programs; `tests/pm`
and the other half of `tests/user` count as a kernel. `tests/kernel` builds
the kernel, its test programs and the boot programs, each as the settings
say. `tests/memtest` builds the boot programs and memtest as
`TOOLS_BOOT` says. Their directories are named the same way (`tests/crt` in
`obj/tests/crt-n`, and so on).

## What each suite checks

- `tests/crt` is a small-model program that runs in real mode. It is built
  the normal way (`cc286`, `wlink`, `ne2aout.py`) and placed after the
  start-up code in `tests/harness/start.s`, or built by the system's own
  tools (`tools/ncc`, `as`, `ld -real`).
- `tests/ccom` is another such program. Its tests are compiled by the
  tree's own compiler, `usr/src/lib/ccom`, with the second pass for the 286,
  `usr/src/lib/ccom/i286`. Both passes are built for the host, and
  `tools/ncc` runs them on the host. The code that checks each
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
  library they built. The root's `/etc/init` first runs one program built
  for the small model, again for the medium model and again for the large. Then it
  runs the tests above as one large-model program, with `support.c` compiled
  by the same compiler. Last, it runs the compiler as it compiled itself:
  the two passes on a C file, and `c2` on an assembly file. Each of these
  must produce on the 286 exactly what it produced on the host. The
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
  byte. Last, the linker links two files that call each other far, and
  the calls must be near when the files share a segment and far when
  they do not.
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
  `/etc/init` is a test program. The test program tests files, the
  break, `fork`, `execve`, `vfork`, `wait`, pipes, signals, faults and a
  287 error. It runs twelve processes at once in five slots, and 24 processes that together need more
  memory than the kernel has available, so that some are swapped out and
  back in. The second boot runs the same test on a 486 with 64 MB
  (`CPU=486dx`), from a diskette that holds `/boot`, the kernel, and the
  root as `miniroot`, as the install diskette does. `/boot` must load the
  miniroot, and the kernel must use only the memory below 16 MB, which
  the test's processes then fill. The test then boots thirteen more times with the root file
  system and the swap area on a hard disk: IDE, MFM, IDE on each of four
  8-bit cards, and SCSI ([disks](../docs/disks.md)). On these boots the test
  also reads and writes a partition directly and keeps files of 300K, and
  afterwards `tools/fsck.py` checks what the kernel left on the disk. On
  one boot every new process is made as when no memory at all is free
  for it, on the swap device ([processes](../docs/processes.md#swapping)).
  Seven of the thirteen boot from the hard disk itself: the BIOS starts the
  boot block, which loads `/boot`, which loads `/unix`
  ([booting](../docs/boot.md)). Three others, loaded from a diskette, need
  cards that 86Box lacks, and are skipped unless the cards were added to
  86Box ([the emulator](#the-emulator)). On the IDE boot a second drive
  is the slave, and the IDE driver must find it. The last two boots stop
  once the network starts. On the first of them, the IDE driver meets a
  second drive that shows ready but never takes the identify command,
  and must pass over it within 1 s by the emulator's clock. On the
  second, the Adaptec's probe first tries two parallel-port addresses,
  which do not read 0xFF as an empty port does, and the probe must pass
  over both within 2 s.
- `tests/memtest` starts memtest as a user would, by typing its name at
  `/boot`: from a diskette on the PS/2, with a `miniroot` beside it that
  `/boot` must not load, and from a SCSI disk on the AT with 16 MB
  (`CPU=at`). memtest must report the memory each machine has. On the PS/2
  memtest runs two passes, so that the second pass tests the memory that
  memtest's own code occupied during the first. While the first pass waits
  in its bit fade test, the harness changes a word through 86Box's
  automation socket (`runtest.py --poke`). memtest must list that word,
  with its address and the bit, and nothing else.
- `tests/libc` builds the C library and boots the kernel with a program as
  `/etc/init` that calls into each part of the library. The program is built
  for each of the three models. When the small-model program is done, it
  runs the medium-model program and then the large-model program. The
  large-model program has extra checks of its own: `malloc` over many segments, and `__huge`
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
  with `vi` on one, and checks what the screens showed. It checks that the
  display goes off when no key is pressed, that Shift turns it on again,
  and that `sysctl` cannot change the clock's rate (`kern.linehz`). Back
  on the serial port, it adds a user with `adduser`, and makes, checks and
  mounts a file system. It runs `ps`, `vmstat` and `iostat`, and looks in the log for what
  the kernel and `logger` wrote there. It fills a small file system so that
  the kernel complains, and reads the accounting with `lastcomm` and `sa`.
  It does arithmetic with `expr`, `awk`, `bc` and `dc`, and uses `egrep` and
  `make`. It has the system's `yacc` and `lex` turn `awk`'s grammar and
  scanner into C, which must be the same C that the build's own `yacc` and
  `lex` made, and has `visudo` check `/etc/sudoers`. It pings the loopback
  interface and logs in over it with `telnet` as the new user. That user
  pages through a file in `vi` with Page Down and Page Up, which only the
  `.exrc` that `adduser` gave the user maps. That user runs `ps`, `w` and
  `netstat`, gives `cron` and `at` each a job that must run as that user,
  runs commands as root and as `daemon` with `sudo` and edits a file in
  `/etc` with `sudoedit`, and changes the full name and the password.
  Root then finds each use of `sudo` in `/usr/adm/authlog`. The test then
  sets up the Ethernet interface, an emulated NE2000 on the emulator's own
  network, and pings the gateway.
  The host logs in over that network with telnet, sends a file each way, and
  edits with `vi` in a window of 200 by 80. Then the test presses
  Ctrl-Alt-Del. The system must restart with its root clean, so that `fsck`
  does not check it, and `init`'s line about the reboot must be in the log.
  Before the keys, the test sets the date to 2031, and the restarted system
  must still have it: `date` set the clock chip. A second boot, in an 86Box
  started again with the host's date, must find the chip years behind the
  root and take the root's time.
  Root logs in on the screen and halts the machine, and `tools/fsck.py`
  checks the disk ([porting a
  program](../docs/porting.md), [the console](../docs/console.md), [the
  network](../docs/network.md)).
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
  and `tk`. Last, it stops the system with `shutdown`.
- `tests/network` boots the system with the Ethernet card, the 8-bit
  NE2000 unless `NETCARD` names another, as in `tests/system`, and runs
  checks of the same kind. `dhclient` gets the machine's address again
  from the DHCP server of 86Box's network. `finger`, `rsh`, `rcp`,
  `tftp` and `ftp` are
  tested against their daemons on the loopback interface, as a normal user
  and as the anonymous user. Other checks test `tcpd`'s rules and a
  connection it refuses; `nc`, `whois` and `traceroute`; and `rwhod`,
  `timed`, `ntpd` and `routed` on the Ethernet card, with the programs that
  query them, and `hunt` looking for a game there. `ntp -s` must refuse,
  and `ntp -sf` make, the hour's correction that an NTP server on the host
  (`tests/network/ntpd.py`) asks for. For news, `inews` posts
  to a server on the host (`tests/network/nntpd.py`), and `newsetup` and
  `rn -c` find the articles there. `wget` fetches from a web server on the
  host (`tests/network/httpd.py`) and from `ftpd`, follows links, and
  fetches an `https` URL through a proxy there. `nntpd` serves news
  written by hand, with `nntpxmit` offering it articles and `nntpxfer`
  fetching articles from the host's server. Mail is sent, read, received
  by SMTP and fetched by POP3.
  Then root reads the news with `rn`, and uses `rlogin` with and without a
  password. Root also uses `talk` to talk to a user whom the host has logged
  in with `telnet`, and whom `comsat` tells about a new letter ([the
  network](../docs/network.md#the-networks-programs)).
- `tests/crash` boots the system from a hard disk whose swap area has
  room for a dump, with `/etc/crash` a link to `/usr/crash`. In its
  kernel, `tools/kpatch.py` has pointed a system call that no program
  makes at a function that is in no segment. A program that makes that
  call faults the kernel. The kernel panics, syncs the disks, writes its
  memory to the swap area and restarts, and `/etc/rc` has `savecore`
  save the dump and the kernel. Then `reboot -d` takes a dump without a
  panic. For each dump, the following must match `expected`, or
  `expected-cross` for the cross compiler's kernel, whose stack differs:
  what `savecore` saved and wrote in `/usr/adm/shutdownlog`; the stack
  that `adb` finds in the dump, and the panic message; the processes
  that `ps` finds there; and the table sizes that `pstat` finds. The
  test does this on an IDE disk and on a SCSI disk on the Adaptec, and
  each disk's driver writes its own dump
  ([disks](../docs/disks.md#crash-dumps),
  [debugging](../docs/debugging.md#crash-dumps)).
- `tests/quota` boots the system with `/home` on a separate file system,
  marked `rq` in `/etc/fstab`, so that `/etc/rc` makes its quota file and
  turns its quotas on. A user, `quser`, has a home directory there. Root
  gives the user limits with `edquota`. The user writes past the soft
  limits, where the kernel warns, up to the hard limits, where the kernel
  refuses. The user then logs in three times, each login using up a warning,
  until the soft limits act as hard limits. Then the user removes files,
  which gives their space back. Root turns the quotas off, gives the user a
  file, has `quotacheck` count it, and restarts the system. What `quota`,
  `repquota` and the kernel print must match `expected`
  ([configuring](../docs/configuring.md#disk-quotas)).
- `tests/mx` boots the system with `sendmail.MX` installed as
  `/usr/sbin/sendmail`, as its Makefile would install it. (The build makes
  `sendmail.MX` but does not install it.) Root has it deliver a letter
  locally, one by an alias that `newaliases` has just rebuilt, and one with
  the configuration frozen. Then root has `named` serve a domain whose relay
  has three MX records. The two preferred records name hosts that do not
  exist. `sendmail` sends a letter by SMTP, through the host the third
  record names, to the system's own `sendmail` daemon, which was started
  while the machine had another name. A letter for
  a relay that is not a host comes back at once. What these programs print
  must match `expected`
  ([sendmail.MX](../usr/src/usr.sbin/sendmail.MX/README.286)).
- `tests/slip` boots the system with `/etc/rc.conf` assigning COM2 to
  `sl0`. The other end of the line is the harness (`runtest.py --slip`). The
  harness sends back each packet with its source and destination swapped, so
  that the system talks to itself across the line. Root pings the far end,
  with packets that fit in one frame and packets that IP fragments, copies
  `sh` there and back with `rcp`, and runs a command there with `rsh`. The
  output must match `expected`, and neither `sl0` nor IP may count an error
  ([the network](../docs/network.md#slip)).
- `tests/lp` boots the system with 86Box's generic text printer on the
  parallel port (`runtest.py --lpt`), which saves what it prints as text.
  Root prints more than a page directly to `/dev/lp0`, and a file that
  contains a tab, a carriage return, trailing spaces and a form feed. Then
  it prints three lines and that file with `lpr`. What the printer printed
  must match `printed`, and what `lpq` and `lpc` print must match `expected`
  ([the console](../docs/console.md#the-parallel-port)).
- `tests/mouse` boots the system twice, once with 86Box's PS/2 mouse and
  once with its Microsoft serial mouse on COM2 (`runtest.py --mouse`). Root
  logs in on the screen and starts `moused`, and the harness works the
  mouse there (`--point`), from the top left corner, where the pointer stops
  however far it moves. Three clicks copy a line, which the right button
  pastes at the prompt and the shell runs. Two clicks copy a word, and a
  drag along the row copies it without its trailing blanks; each is pasted
  to `read`. Then a program sets xterm's mode 1000 and reads the report of
  a click. What these write to COM1 must match `expected`, and the PS/2 run
  must find the mouse ([the console](../docs/console.md#the-mouse)).
- `tests/fpu` boots the system twice on the PS/2: with 86Box's softfloat
  287 (`FPU=softfloat`), which works out each result to the bit as a 287
  does, and with no 287 (`FPU=none`), where the kernel emulates it. Root
  compiles `fpcheck.c` and runs it: arithmetic in `double` and `float`,
  conversions to and from integers and text, the math library, and the
  arithmetic again in each rounding and precision the control word sets,
  each result printed as the bits of the double. Then `awk` computes, and
  makes `/dev/fd` and the ptys as `MAKEDEV` does. What they print must
  match `expected` on both machines. The kernel must say that it found the
  287 on the first and emulates it on the second, and `sysctl
  hw.floatingpoint` and `vmstat -s` must agree
  ([processes](../docs/processes.md#the-287)).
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
  ([tapes](../docs/disks.md#scsi-tapes-sysi286atstc)).
- `tests/uucp` boots the system with `/etc/uucp/L.sys` listing it twice. As
  `loop`, it is called by TCP, where `inetd` starts `uucpd`. As `ploop`, it
  is called over a direct line that is a pty, with a `uucico` at the other
  end. So the system calls itself with both of UUCP's protocols, `t` and
  `g`. By TCP, root queues a file and a program to send, with a letter by
  `uux` to `rmail`. By the pty, it queues a program to send and a file to
  fetch. It runs `uucico` for each, and then `clean.daily`, as `daily` does.
  What arrived, and what `uuname`, `uusnap` and `uulog` print, must match
  `expected` ([UUCP](../usr/src/usr.bin/uucp/README.286)).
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
  programs test files, and the input as an object that runs itself; Berkeley
  Pascal's own built-in routines; and each error that `px` finds, with the
  calls it occurred in. `pxp` pretty-prints a program, both plain and with
  how often each part ran. What they print must match `expected`, which was
  worked out from the programs and from how `px` prints
  ([Pascal](../usr/src/ucb/pascal/README.286)).
- `tests/prof` boots the system with a C program and a Fortran program in
  `/root`. Root compiles them with `cc -p` and `f77 -p`, runs them, and
  reads what they leave in `mon.out` with `prof`. The number of calls to
  each of some functions must match `expected`. The times are not compared;
  the test only checks that the function that takes the most time had some
  ([profiling](../docs/debugging.md#profiling)).
- `tests/bench` boots the system and runs `bench`, this port's benchmark.
  The harness times each test by the marks `bench` writes, and samples where
  the processor is executing. The suite prints how long each test took and
  leaves `tools/kprof.py`'s report of where the time went. It is run for
  those results, and to compare one build with another. It fails if `bench`,
  the timing or the profile does not work. It also tries `top`, `tracebuf`
  and `sysctl` along the way, and fails if any of them does not work
  ([performance](../docs/performance.md)).
- `tests/vt` tests the console's terminal emulator, which touches no
  hardware. The terminal emulator is built with the host's C compiler and
  runs on the host. The test checks what each sequence
  leaves on the screen, where it leaves the cursor and what the terminal
  answers, against what a VT102 would do.
- `tests/ve` tests the editor `ve`, built for the host in the same way,
  from the same sources as the system's `ve`. It uses the system's
  termcap library, and `tests/ve/host` for what `ve` gets from the 286:
  segments, which come from `malloc`; copying between segments; and the
  terminal, of which there is none. The file that `ve`'s blocks go to can be
  made to fill up (`VEFULL`). Each check in `tests/ve/checks` types keys at
  `ve` and gives what it must leave in a file or on the screen. `check.py`
  works out the screen from what `ve` wrote, as a terminal would. Whether
  `ve` runs on the system is for `tests/programs` to show.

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
  the library's `rexec`. These have not been tried: `ftp`'s macros, its
  `.netrc` and its transfers between two other machines; `tftpd` writing
  anywhere except to a file prepared for it; and `talk` with another
  machine. No letter has been sent to another machine (`sendmail.cf`
  sends such letters to a relay, which has to be named for the network),
  and none has arrived from any machine but this one.
- `tests/programs` gives each program that works on text and files one
  check or a few, not one for every option. `su` is tried only from
  root, which is not asked for a password; `lock` only with a key typed
  for it, not with the user's password; and `shutdown` only to halt at
  once. `more` is not asked to search or to start `vi`.
- These have not been tried: `lex -r`, for Ratfor; `awk` saving and
  restoring itself (`-S` and `-R`); and `make` with archives, with its
  built-in rules, or with anything but the simplest description file.
- The games that can be played from a file are given a move or two, and
  six are started at a terminal and left; none is played to the end.
  `hunt` has not had a player, `sail` has not had two ships, and `monop`
  has not had a game saved and restored.
- `/usr/adm/daily`, `weekly` and `monthly` have been run by hand, not by
  `cron` at their times. `zic -l` and `TZ` have been tried only with
  zone names. `acctd` stops when the file system is nearly full;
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
- With every call printed (`sctrace=2`), the kernel's printing can stall
  the serial port's interrupt-driven output, and the terminal stops.
- Most of this has run only in the emulator. The system has also booted
  on a real machine, been logged in to over the network, and made
  diskettes there (`flformat`, `newfs`, `fsck`).

## The system building itself

`tests/self/run.sh` boots the system from a hard disk that holds the
sources in `/usr/src`, and has the system build `/boot`, run `config`
and build the kernel. The test compares each object file, the kernel,
`/boot`, and what `config` writes with what the same sources produce on
the host. Last, the system builds the kernel again so that its version
line says it was built on the system, and installs that kernel with
`/boot`, and the machine restarts. The machine must come up on the new
kernel, and root must log in. `PARTS=stand` or `PARTS=kernel` builds
only one of the two.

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

All of this takes half a day of the 286's time, which is for a
release, not for each change. `sh tests/self/changed.sh` checks a
change in two ways:

- Without booting. The host builds the root with the same Makefiles
  ([the host build](../docs/build-internals.md#the-host-build)).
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

  `tests/self/differs` lists what the system does not build the same
  way, which `tests/self/progs.sh` does not compare: `backgammon` and
  `pi`, whose Makefiles write the date or time into them; `adventure`'s
  game; `fortune`'s table, which `strfile -r` shuffles by the time; and
  `phantasia`'s `void`. `tests/programs` and `tests/network` can boot
  the root that `tests/make` built, given as `ROOTFS`.
- With emulators. Emulators are then booted, at most three at once, to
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
  build, or to what writes `/usr/src` for the system, has the system
  build the five programs that the host check does not cover, because
  their Makefiles build and run helper programs: `awk`, `tcsh`, `ex`,
  `battlestar` and `hack`.
  `changed.sh -n` says which, and why, and runs nothing.

`tests/self/progs.sh` and `tests/self/changed.sh` boot the machine with
a faster processor unless `CPU=286` is in the environment: IBM's
486SLC3 at 100 MHz, an upgrade for this same machine, in place of its
286 (`tests/harness/86box-486.cfg`). What the system builds on it is
identical byte for byte, in less than half the time. This shows
nothing about whether a 286 runs the system; that is for `run.sh` and
the other suites, on the 286.

`sh tests/self/split.sh` runs all of `tests/self/progs.sh`, one
directory at a time, on two or three emulators at once, each with a
fixed share. Three is the most, since each emulator keeps one host
processor busy for as long as it runs. With the faster processor,
`split.sh` takes a quarter of an hour.

That quarter of an hour is for building the directories one at a time.
`make build` builds the C library twice, and the compiler twice as
well. With the faster processor (above),
`make build` and `make installsrc` took 4 hours 37 minutes, which was
42 minutes of the host's time.

## The emulator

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
(`tests/harness/86box-fast.cfg`). 86Box sets no speed limit for the
PS/2, so the PS/2 keeps the 25 MHz the configuration gives it. The
processor is still a 286, which faults on anything a 286 lacks, so
`CPU=fast` is for any test except those that time the system
(`tests/bench`, [performance](../docs/performance.md)). Where a suite waits on
the machine more than it waits on typed steps it gains most: `tests/system`
took 46 seconds instead of 73. The harness runs 86Box unpaced either way:
the speed sets how much emulated time the work takes, and so how much of
the host's time goes on what 86Box does each emulated second, the clock,
the devices and the screen. 86Box's exact timer chip, its default for a
286, steps through each of its 1.19 million counts a second, and took
more of the host's time than the emulated 286 did.

With `CPU=at`, the machine is the one a release ships: a GW-286CT GEAR,
an AT clone with the C&T SCAT chipset, at 25 MHz with a 287 and 16 MB
(`tests/harness/86box-at.cfg`, [releases](../docs/release.md)). Each machine's
CMOS memory is the file in `tests/harness` named for it, here
`gw286ct.nvr`.

With `CPU=486dx`, the machine is an AMI 486 board with the C&T CS4031
chipset and AMI's BIOS of 11/11/92, with a 486DX2 at 66 MHz and 64 MB
(`tests/harness/86box-486dx.cfg`, `cs4031.nvr`). It has more memory than
a 286 addresses: its BIOS reports 64512K above 1M. `tests/kernel` boots
the system there.

`runtest.py` changes the PS/2's CMOS memory to match the diskettes
given with `--fda` and `--fdb`. The other machines' CMOS memory has a
1.44 MB drive A and no drive B, so they take only `--fda`, with a 1.44
MB diskette.

With `MEM` in the environment, in K, the PS/2 has that much memory in
place of 4 MB, and its CMOS memory says so, or the BIOS stops at error
164. `MEM=1024` is the least the system runs in: there `tests/system`
expects the second read of a file to read the disk, since 64 buffers
keep no file data. `tests/programs` passes there with `TIMEOUT=4800`,
since swapping makes it slower than 2400 seconds allow. Two of
`tests/programs`' checks exist for 1 MB, and pass without swapping when
the machine has more: `compress-many` runs the largest program, the
16-bit `compress`, while 18 other processes wait, and `toobig` asks for
memory until it is refused. `tests/netinstall` passes with `MEM=2048`.
With 1 MB, `tests/netinstall` cannot work: the install diskette's root
takes 800K of memory above 1M, and a 1 MB machine has only 384K
there.

With `FPU=none` in the environment, the PS/2 has no 287, and its CMOS
memory says so, or the BIOS stops at error 162. The kernel then
emulates the 287 (`tests/fpu`). With `FPU=softfloat`, 86Box's 287 works
out each result to the bit, as a real 287 does; by default 86Box uses
the host's doubles, which can differ in the last bit of a long double.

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

86Box's XT-IDE card is a rev 1. `tests/harness/86box-xtide.patch` adds a
setting to it that makes it a rev 2, an XT-CF or a Lo-tech 8-bit IDE
adapter instead, for `runtest.py --hd IMAGE,...,card:TYPE`. Apply it to
86Box's source before building (`git apply`). It was made against
86Box's master of November 2026. `tests/kernel` boots from each card
that the 86Box it runs has (`runtest.py --cards`), and skips the rest.
