# Performance

This page describes how the system's speed is measured, how to find where
its time goes, what the first measurements were, and what has been done
about what they showed.

## What upstream has

Upstream has no benchmark. For watching a running system it has `time`,
`vmstat`, `iostat`, `pstat`, `netstat`, `ps`, `w` and the accounting
programs (`sa`, `lastcomm`). These were already built ([the C library and
programs](userland.md)). Three more are now built too:

- `top` shows the processes that are using the processor, with totals
  above them.
- `tracebuf` prints the kernel's counts of how much disk work its buffers
  saved: blocks found in the buffers and not found, blocks written, and
  blocks read ahead.
- `sysctl` prints and sets the kernel values that the `sysctl` system
  call offers.

The kernel has an option to profile itself, `PROFILE` in
`sys/conf/GENERIC`. It is specific to the PDP-11. It needs a second,
programmable clock (the KW11-P) that interrupts at a higher priority than
everything else, and it keeps its counts in the supervisor address space.
Upstream's own comment says it does not work and will not be fixed, and
the tree has no program that reads the counts out. The port has none of
it.

The kernel's counters are included: the kernel is built with `UCB_METER`,
which provides the counts that `vmstat`, `iostat`, `top` and `tracebuf`
read.

Profiling a program works. The kernel has `profil`, and the C library
has `mcrt0`, `monitor` and `mcount`, so `cc -p` and `prof` work for
small-model programs ([profiling](userland.md#profiling)).

## bench

`bench` is a program written for this port (`usr/src/local/bench`,
installed as `/usr/local/bench`). Each test does a fixed amount of one
kind of work and prints:

- how long it took by the system's clock;
- how much of that was processor time in the program and its children,
  and how much was in the kernel on their behalf;
- how many units of work it did;
- the result for one unit.

| test | the work | counted in |
|---|---|---|
| `sieve` | the primes below 16384, using the sieve that BYTE published in 1981: processor time in the program's own code | µs per pass |
| `long` | a 32-bit multiply, divide and remainder, done by the compiler's library routines | µs per round |
| `getpid` | the system call that does the least: entering the kernel and leaving it | µs |
| `write` | a byte written to `/dev/null`: a system call that goes through a file | µs |
| `stat` | `stat` of `/usr/libexec/telnetd`: a name looked up three directories deep | µs |
| `pipe` | a byte sent to another process through one pipe and back through another: two context switches | µs per round |
| `pipeio` | data sent through a pipe to another process, 4K at a time | K/s |
| `fork` | `fork`, `exit` and `wait` | µs |
| `exec` | `fork`, then `exec` of a program that does nothing, `exit` and `wait` | µs |
| `shell` | `sh -c "ls /bin \| wc -l"`: a command like one a user types | µs |
| `creat` | a file created in `/tmp` and removed | µs |
| `fswrite` | a file written 4K at a time, until it is on the disk | K/s |
| `fsread` | a file read from start to end, just after it was written | K/s |
| `pty` | lines written to a pseudo-terminal and read from its other side, as the telnet server reads what a user's program writes | K/s |
| `tcp` | data sent over TCP to a process on the same machine | K/s |
| `tcprr` | a byte sent over TCP to a process on the same machine and one sent back: like a keystroke and its echo | µs per round |
| `telkey` | 4 users logged in by telnet at once, each typing lines one key at a time and waiting for each echo; the path is TCP, `telnetd`, the pseudo-terminal, and back | µs per key |
| `telcmd` | the same 4 users each running `cat` on a screenful of 24 lines of 80 characters: the shell, a program, and its output through the terminal, `telnetd` and TCP | µs per command |

`bench` with no arguments runs every test, and `bench stat pipe` runs
only the tests named. `-s N` does N times the work, for a machine too fast
for a clock that ticks 60 times a second. The work is the same on every
run, so two runs differ only when the system or the machine behaves
differently. On a real machine, `bench` needs nothing but itself.

The last two tests act as users on the network. Each user is a `bench`
process that connects to the machine's own telnet server, logs in, and
types as fast as the system answers. So:

- `inetd` must be running;
- the machine also does the work that the users' own machines would
  have done;
- nothing goes through a network interface.

`-u N` sets the number of users to N, from 1 to 8; the default is 4.
`-l NAME` logs them in as NAME; the default is root. The account must
have no password, and its shell must be `sh`.

`-m` is for a test harness. Each test writes `@@` when its work begins and
again when it ends. It first waits until the terminal has sent everything
written earlier, so that each mark leaves the machine as soon as it is
written.

## tests/bench

```sh
. tools/env.sh
tests/bench/run.sh                      # everything
tests/bench/run.sh pipe pty             # those tests
MS=1 tests/bench/run.sh tcp             # with a sample every millisecond
BASE=before.txt tests/bench/run.sh      # compared with an earlier run
TOOLS=cross tests/bench/run.sh             # the cross compiler's system
TOOLS=cross TOOLS_KERNEL=native tests/bench/run.sh  # with the system's own
                                        # compiler's kernel
```

`tests/bench/run.sh` builds the system, boots it in the emulator to
multi-user mode, logs in as root on the serial port and runs `bench -m`.
Meanwhile the harness (`tests/harness/runtest.py`) does two things, both
new:

- `--mark TEXT` records the emulated time, to the millisecond, each time
  the machine writes TEXT. So each test is timed twice, once by the
  system's clock and once by the emulator's. `tests/bench/report.py`
  fails the run if the two times differ by more than a twentieth plus
  50 ms. This catches a kernel that kept interrupts disabled long enough
  to lose clock ticks, which would make every test look faster than it
  is.
- `--profile KERNEL[:MS]` samples where the processor is, every MS
  milliseconds on average (see below).

By default the test boots the system built by the system's own tools, as
the other tests that boot the system do ([tests](development.md#tests)).
`TOOLS=cross` selects the system built by the cross compiler instead. The
figures below are for the cross compiler's system unless they say
otherwise. Other settings:

- `TOOLS_KERNEL=native` boots the kernel that the system's own compiler,
  assembler and linker build (`obj/nPC/unix`).
- `TOOLS_PROGRAMS=native` boots a root of the programs and libraries that
  they build (`obj/nbuild`).
- `TOOLS=native` uses both, and the boot programs they build too.

The profile is read against that kernel and those programs.

The output goes in `obj/tests/bench`, or in `bench-nk`, `bench-np`,
`bench-nkp` or `bench-n` for the other cases:

- `results.txt`: the table of results, which is also printed;
- `kprof.txt`: where each test's time went;
- `profile.txt` and `marks.txt`: the samples and the times of the marks.
  `tools/kprof.py` can make other reports from them.

To measure a change, copy `results.txt` somewhere else before making the
change, and pass the copy as `BASE` afterwards. The table then also shows
each test's earlier result and the change in percent, positive for
faster.

A run takes about three minutes of host time. It also tries `tracebuf`,
`sysctl` and `top`, and runs `bench` with named tests and the work
doubled. It fails if any of these does not do what it should. It does
not fail because a test is slow.

## Where the time goes: kprof

Every few milliseconds of emulated time, the harness stops the machine,
asks the emulator for the processor's registers, and reads the name of
the running program from the kernel's memory (`u.u_comm`). The only
support the kernel has for this is a variable, `ucomm`, that says where
that field is in a user structure. `tools/kprof.py` looks up each sampled
address. If the processor was in ring 0, it uses the kernel's symbol
table. If the processor was in a process, it uses the program's symbol
table, taken from the build (`obj/build/syms`, or `obj/nbuild/syms` for
the system's own tools). The report shows how the time divides between
processes, the kernel and the idle loop, and lists the functions that
took most of it:

```
tcp: 435 samples in 2.128 s
  system 100.0%
  bench            user   0.0%  system  99.5%
  (no process)     user   0.0%  system   0.5%
   68.5%    298  kernel: in_cksum
    5.1%     22  kernel: tcp_input
    4.8%     21  kernel: copy
    4.1%     18  kernel: tcp_output
```

The machine is stopped while it is sampled, so sampling costs the system
no time and does not change what it does. A sample can fall anywhere,
including in an interrupt handler or where interrupts are disabled.
Profiling needs the emulator, 86Box with its automation socket; no part
of it runs on a real machine.

Its limits:

- A sample is assigned to the nearest symbol at or below its address,
  and the symbol tables hold only names that are not static. So a static
  function's time goes to the function before it. The kernel has some
  static functions, and one of them matters: `trap` in a report includes
  `userret`, which follows it in `sys/i286/trap.c`. `userret` is the path
  back to a process from every trap and system call. Making `userret`
  global was tried and undone: a system call took 1% longer, which is
  what a far call costs instead of a near one. The kernel's assembly code
  had labels with no symbol at the busiest places: where traps and
  interrupts enter, and the loop shared by `copyin`, `copyout` and
  `pcopy` (which copies between any two places in memory). Those places
  now have symbols (`vec0`, `allsys`, `alltraps`, `allintr`, `raise`,
  `lower`, `runpend`, `copy`, `str`, `window`), so `copy` in a report is
  that shared loop. `bench`'s functions are not static, for the same
  reason. Kernels and programs built by the system's own tools also have
  the static names in their symbol tables, and the assembly labels except
  those that start with a dot, so a profile of them names more places.
- A request to the emulator takes over a millisecond of host time, and a
  sample takes three requests. With 5 ms between samples, a run goes at
  about the speed of the real machine; with 1 ms, it is four times
  slower.
- A sample can only be taken a whole number of milliseconds after the
  machine started, and the clock interrupts every 16.6665 ms. So a sample
  falls at one of 50 offsets from the last tick, a third of a millisecond
  apart, and the offsets shift by a whole third only every half minute.
  Work that the system does at every tick and that takes less than a
  third of a millisecond, above all the clock's own interrupt handler, is
  seen too often or too seldom in any part of a run shorter than half a
  minute. Samples at even intervals were far worse: 5 ms apart, they fell
  at one of only 10 offsets, and an idle system showed 10% of its time in
  the clock interrupt. So samples are taken at uneven intervals, 1 to
  2 MS - 1 milliseconds apart, chosen by a random number generator that
  starts the same way on each run.
- A program is identified by its name, so two programs with the same name
  count as one.

## The first numbers

Measured on 86Box's IBM PS/2 Model 30 286: a 10 MHz 286 with a 287, 4 MB
of memory and an IDE disk. The system was in multi-user mode with its
daemons running, and nobody else was logged in. `outside` is the
emulator's clock, in seconds.

```
test        real    user     sys   count      each      outside
sieve       3.46    3.46    0.00      40     86675 us     3.466
long        3.00    3.00    0.00   20000       150 us     3.005
getpid      3.10    0.26    2.85   20000       155 us     3.109
write       3.08    0.23    2.85   10000       308 us     3.086
stat        2.21    0.05    2.16    2000      1108 us     2.217
pipe        3.76    0.03    1.81     500      7534 us     3.763
pipeio      2.81    0.01    2.78    2048       727 K/s    2.807
fork        3.50    0.00    3.26     300     11666 us     3.489
exec        2.71    0.05    2.55     100     27160 us     2.713
shell       2.50    1.23    1.11      10    250000 us     2.489
creat       2.25    0.03    0.93     100     22500 us     2.253
fswrite     3.16    0.00    2.98    1024       323 K/s    3.166
fsread      2.71    0.01    2.68    1024       377 K/s    2.718
pty         7.95    0.10    0.03      16         2 K/s    7.945
tcp         2.13    0.00    2.13     256       120 K/s    2.128
tcprr       3.28    0.03    1.48     500      6566 us     3.272
```

These figures are for the emulator's model of a 286, and are for
comparing one build of the system with another. As absolute figures they
were too good: `bench` on a real machine took 1.4 to 1.5 times as long,
because the emulator lacked a wait state that it now has ([on a real
machine](#on-a-real-machine), below). Every figure between here and that
section was taken without the wait state.

Over three runs, each test's time agreed to within 10 ms, and most to
within 2, except `fork` and `shell`, which varied by 2 and 3%, and `pty`,
which varied by half a percent. The emulated machine does the same thing
on each run except for its clock chip, which has the host's time of day.
That changes when `cron` and `update` do their work.

## What the first profile shows

What the samples show, test by test. Where a cause is given, it comes
from reading the code, and none has been tested yet by changing
anything.

- **`pty`: 2 K/s, with the machine idle 94% of the time.** A
  pseudo-terminal's output queue may hold 2000 characters before the
  writer has to wait (`tthiwat`, at a pseudo-terminal's speed). The
  kernel has 68 blocks of 30 characters, 2040 in all, shared by every
  terminal's queues (`NCLIST`, `sys/conf/param.c`). So the writer runs
  out of blocks before it reaches the high-water mark, and `ttwrite` then
  sleeps until the next second begins (`tty.c`, on `lbolt`). The reader
  empties the queue at once, and nothing wakes the writer. 2 K/s is one
  fill of all the blocks per second. A user on telnet gets this rate from
  any program that writes more than 2K at once.
- **`tcp`: 68% of the time is the checksum**, `in_cksum`, which is plain
  C here (`sys/i286/in_cksum.c`). Upstream's comment on it asks for a
  version written for each processor.
- **`getpid`: 155 µs for a system call that does nothing**: 1550
  processor clocks, of which the trap into the kernel and the return take
  133 ([memory model](memory-model.md)). `syscall` itself has 33% of the
  samples, `userret` (the path back to the process, reported under
  `trap`'s name) 16%, and `setpri` 6%.
- **`pipe`: 7.5 ms per round, 21% of it reading the disk** (`pinsw`, the
  disk driver's read of a sector). A pipe is a file here, as in 2.11BSD,
  but a byte written and read back should not leave the buffers. The
  same test run alone, after the others, took 3.1 ms per round and read
  almost nothing.
- **`fork`: 11.7 ms, half of it in `copy`**, which copies the parent's
  segments. `exec` takes 27 ms, with 25% in `copy` and 20% in `pclear`,
  which zeroes memory.
- **`stat`: 1.1 ms, half of it in `namei`.**
- **`shell`**: `ls` uses more processor time than the shell and the
  kernel's work for it put together, and most of that is in `printf`
  (`svfprintf`) and `qsort`.
- `long`: 61% in the library's signed division (`I4D`).

## What was done about it

Each of these changes is a separate commit, with its own figures. `was`
is the figure from the table above; the work each test does is
unchanged.

```
test        each         was     change
sieve      86650 us    86675
long          83 us      150     +81%
getpid       130 us      155     +19%
write        283 us      308      +9%
stat         975 us     1108     +14%
pipe        2766 us     7500    +171%
pipeio       792 K/s     727      +9%
fork       11276 us    11390      +1%
exec       26170 us    27160      +4%
shell     245000 us   243400      -1%
creat      21660 us    22500      +4%
fswrite      341 K/s     321      +6%
fsread       415 K/s     379      +9%
pty           56 K/s       2     28 times
tcp          301 K/s     120    +151%
tcprr       5300 us     6566     +24%
```

- **`pty`.** A writer that finds no free character blocks now waits for
  its own terminal's output to drain, and is woken when it has. Before,
  it slept until the next second (`ttyclwait`, `sys/tty.c`). Also, no
  terminal's output may hold more than a quarter of the blocks (`cinit`).
  With the high-water mark a pseudo-terminal had, one program writing to
  a pseudo-terminal took all the blocks. A second program's output
  waited until the first had finished, and there were none left for
  anything anyone typed. Two programs writing at once now get 29 and
  27 K/s. The lower mark costs a single writer a tenth of the 60 K/s it
  would get alone, because the writer and its reader take turns four
  times as often. (There are now enough blocks for the mark a
  pseudo-terminal had, and one writer gets 59 K/s: see the users on
  telnet, below.)
- **`tcp`.** The checksum is now assembly (`i286/mch_cksum.s`), with the
  C version kept beside it as the reference. The two were run side by
  side on every packet of the network tests.
- **`pipe`.** A write to a pipe at the start of a block now gets a buffer
  without first reading the block from the disk (`rwip`).
- **System calls.** Three of the far calls that `syscall` made on every
  system call are gone (`i286/trap.c`): the copy of the argument
  registers, `setpri`, and an `spl0` that usually had nothing to do.
- **The spl routines** are now inline (`machparam.h`), in the network
  code as well as in the kernel. They took 12% of `tcprr` and 9% of
  `pipe`: a far call and return around four instructions, at 334 places
  in the kernel's code.
- **`stat`.** Two routines are now assembly (`mch_xxx.s`): `namei`'s loop
  over the characters of a path name component, which was a quarter of
  the test, and `scanc`, which `ttwrite` passes a terminal's output
  through.
- **`long`.** The compiler's routine for dividing longs now handles a
  divisor wider than 16 bits with one hardware divide and a correction
  (`libc/i286/crt/i4d.s`).

The measuring also found a bug that was not about speed. Removing a file
with a double indirect block left everything under that block allocated,
when the scratch buffer the kernel used for it was the first in the
buffers' segment (`indirtrunc`: a far pointer was compared with the entry
before the first). `tools/fsck.py`, run on the disk after every `bench`,
reported it.

Tried with no effect: compiling the kernel for speed instead of size
(`-ot`) changed every test by less than 2%, and most not at all. The
compiler's `-ox`, which `cc286 -Ot` passes, does not include `-ot`.

Compare only runs of the same set of tests. `exec`, `shell`, `creat` and
the file tests depend on where earlier tests left the disk's blocks and
the buffers, and `update`'s sync every 30 seconds falls in one test or
another. In a run of four of the tests, `exec` took 32 ms, against 27 in
the whole table.

## How much memory

The minimum is 1 MB: 640K, plus 384K above 1M, which is the least memory
such a machine was sold with. 2 MB is the amount to have, so that a few
users at once do not cause swapping. The kernel, its buffers and the
network take 422K of 1 MB. Of any more memory, a sixteenth is buffers, up
to 256K with 4 MB. The buffers beyond the first 64K keep file data, so a
file read again does not come from the disk again. The rest of the
memory is for more users and larger programs:

| memory | buffers | left for programs | free after booting, logged in | four users on telnet |
|---|---|---|---|---|
| 1 MB | 64K | 600K | 130 to 165K | within 4% of the speed with 4 MB; 100K swapped out |
| 2 MB | 128K | 1.5 MB | 895K | nothing swapped |
| 4 MB | 256K | 3.4 MB | 2.7 MB | nothing swapped |

These figures are for the system in multi-user mode with its daemons,
including `inetd`: a dozen processes, 470K. The largest program is
`tcsh`, with 150K of code and data, and a process may have 2 MB. A
process is swapped out whole, so a machine short of memory waits for its
disk but does not fail, unless a single program is larger than the
memory the kernel leaves. On a machine with memory to spare, more memory
shows as used than this, because the code of programs that have run is
kept until something else needs the memory.

These were measured in the emulator, with the kernel limited to the
memory each row gives (`extlimit`, `sys/i286/machdep.c`). No machine with
640K and no memory above 1M has been tried.

## Users on telnet

`telkey` and `telcmd` were added after the other tests, to measure what
several users at once cost. The first numbers:

| | 1 user | 4 users |
|---|---|---|
| `telkey`, a keystroke and its echo | 10.9 ms | 11.5 ms |
| `telcmd`, `cat` of a screenful | 198 ms | 165 ms |

A keystroke costs the same however many users are typing: the slots
that processes share (`NSLOT`) make no visible difference. `telnetd`
takes 65% of a keystroke's time, nearly all of it in the kernel on its
behalf. `bench`'s simulated user takes 24%, which a real user's own
machine would carry. `telnetd`'s loop checks for input from one side
only when it has nothing waiting to go out the other side. So, going by
its code, a keystroke and its echo take four calls of `select` that find
something to do and one that waits, and `selscan` is the top function in
the profile, at 7%. `telnetd` now sends what it has without asking
`select` first, since neither side blocks. That reduces it to two calls
and one that waits: with four users, a keystroke takes 9.8 ms and a
command 154 ms, 17% and 7% faster. A command is faster with four users
than with one, because one user's waiting time is another user's turn.
Of a command's time, `telnetd` takes 37% (15% in its own loop over each
byte), the shell 26% and `cat` 17%.

The tests also found two bugs that are not about speed. When four users
logged in at the same moment, one of them often got no `login:` prompt
and waited for ever. `telnetd` set the pseudo-terminal's modes after it
had started `login`. Setting the modes on that side of a pseudo-terminal
discards whatever is waiting to be read, and on a busy machine that was
the prompt. `telnetd` now sets the modes before it starts `login`
([network](network.md)). Second, six users over the loopback interface
ran the network out of memory: none of its 170 mbufs were left, 48
requests were refused, and connections were dropped. In this test each
connection has both its ends on the same machine, so six connections
count as twelve. The pool was the size the PDP-11 had room for, in a
segment that here was 39K of 64K. It is now 256 mbufs and 20 clusters.
Six users' commands now have no requests refused, and the four-user tests
and the TCP tests perform as they did before.

With enough memory, six users still failed, in three runs out of three:
one user typed a command that never reached its shell. Input typed when
no character block is free is lost without any message (`ttyinput`).
With each terminal's output limited to a quarter of the 68 blocks, six
users running `cat` held all of them. With an eighth, six users passed in
three runs out of three, and eight users passed once. The eighth costs
speed again, as the quarter did: one writer to a pseudo-terminal gets 47
to 50 K/s where it got 53, and a command with four users takes 164 ms
where it took 154. Eight terminals at an eighth each can still hold every
block, so this change made the failure rare but did not end it.

More blocks did end it. The kernel's data segment had 1.8K to spare, so
the blocks are now in a segment of their own, 1024 of them where there
were 68 (`NCLIST`, `sys/conf/param.c`). That is enough for every
pseudo-terminal, screen and serial line to have its output at its
high-water mark and as much typed input as it may hold, all at once. So
no terminal can take blocks that another needs, and the one-eighth limit
is never reached. The PDP-11 kernel could do the same (`UCB_CLIST`),
mapping the blocks in for each routine that touches them
(`sys/tty_subr.c`). Here a pointer to a block, or to a character in one,
is an offset in that segment (`CLSPACE`, `i286/machparam.h`), and the
compiler loads ES once in each routine. With the 68 blocks moved and
nothing else changed, no test changed: a keystroke and a command with
four users were each 0.3% slower, which is less than the difference
between two runs. With 1024:

| | 68, an eighth each | 1024 |
|---|---|---|
| `pty`, one writer | 47 K/s | 59 K/s |
| `telkey`, four users | 9.8 ms | 9.7 ms |
| `telcmd`, four users | 164 ms | 135 ms |
| `telcmd`, six users | 167 ms | 136 ms |
| `telcmd`, eight users | | 143 ms |

A command is now faster than it was with a quarter each (154 ms). The
screenful is 1920 characters, under a pseudo-terminal's high-water mark
of 2000, so `cat` writes it all and exits. Before, it waited for
`telnetd` to take each part. The new blocks cost 32K of memory, and give
back the 2.2K of the kernel's data that the 68 blocks used.

## On a real machine

`bench` on a real machine of the same model as the emulated one, with the
kernel from the last table, in multi-user mode from a SCSI disk with
nobody else logged in. Beside it are the emulator's figures as they had
been until then, and as they are now, with one wait state:

```
test        real machine    emulator    with one wait state    real to that
sieve        127075 us       86650          124600                1.02
long             96 us          84             100                0.96
getpid          200 us         130             174                1.15
write           433 us         283             390                1.11
stat           1417 us         975            1333                1.06
pipe           3834 us        2734            3700                1.04
pipeio          541 K/s        797             633                1.17
fork          17166 us       11443           13443                1.28
exec          34500 us       26840           31660                1.09
shell        343400 us      246600          306600                1.12
creat         20660 us       21670           24170                0.85
fswrite         307 K/s        345             298                0.97
fsread          349 K/s        415             351                1.01
pty              41 K/s         59              45                1.10
tcp             210 K/s        301             219                1.04
tcprr          7766 us        5266            7200                1.08
telkey        14375 us        9739           13359                1.08
telcmd       194175 us      134600          199600                0.97
```

Work done by the processor took the real machine 1.4 to 1.5 times as long
as the emulator reported, and evenly across tests: the sieve, a system
call, TCP, a keystroke on telnet. Only `long` was close, at 1.14, and it
is multiplying and dividing, which wait for memory least. That points to
a wait state. 86Box's 10 MHz 286 takes two clocks for a bus cycle, and
this machine's memory takes three. `cpu_waitstates = 2` in
`tests/harness/86box.cfg` gives the emulated machine the same, and with
it twelve of the eighteen tests are within a tenth of the real machine.
The harness uses this setting from here on, and every suite passes with
it.

Where the emulator and the real machine still differ:

- **`fork`, 1.28, and `pipeio`, 1.17**, are the two tests with most of
  their time in `copy`: 45% and 30%. In the emulator the wait state added
  a sixth to `fork`, where a copy that is nothing but bus cycles should
  take half as long again. So the emulator seems not to charge
  `rep movsw` for the wait state, and a copy costs more on the real
  machine than a profile shows. The emulator's code has not been read to
  check.
- **`getpid`, 1.15, and `write`, 1.11**, are mostly the path into the
  kernel and out: a trap through a gate and its return, each a single
  instruction that does many bus cycles. The same may be true of those
  instructions.
- **`creat`, `fswrite` and `fsread`** ran on different disks. The
  emulator's is an IDE disk, where the processor moves every byte
  (`pinsw`). The real machine's is a SCSI disk, whose adapter moves the
  data itself. Creating and removing a file is faster on the real machine
  than in the emulator.

The kernel allocates memory from the lowest address up, so all of this
ran in the lowest part of the machine's memory. Memory on an expansion
card may have more wait states than the machine's own, and nothing here
measured any.

How to read the rest of this page: the figures above this section are
valid relative to each other, but as times on a real machine they are
about 1.4 times too small. To compare a change with, use the column with
one wait state in the table here.

### A week later

The same machine, unchanged, on 27 November. It ran the system as of the
SCSI tape commit (`065460d`) from its SCSI disk, with `bench` run from a
telnet login and nobody else logged in. For K/s figures, more is better:

```
test        19 November    27 November    the 27th to the 19th
sieve        127075 us      139175          1.10
long             96 us          85          0.89
getpid          200 us         213          1.06
write           433 us         471          1.09
stat           1417 us        1591          1.12
pipe           3834 us        4200          1.10
pipeio          541 K/s        520          0.96
fork          17166 us       17886          1.04
exec          34500 us       37000          1.07
shell        343400 us      295000          0.86
creat         20660 us       21500          1.04
fswrite         307 K/s        337          1.10
fsread          349 K/s        420          1.20
pty              41 K/s         40          0.98
tcp             210 K/s        204          0.97
tcprr          7766 us        8366          1.08
telkey        14375 us       15754          1.10
telcmd       194175 us      208750          1.08
```

The file tests and the shell were faster, and most of the rest about a
tenth slower. That includes `sieve`, which is processor work in the
program with no system calls. The cause was not the `bench` program. The
`bench` from the system previously on the card, built with the libraries
of 24 November, gave the same results as this one on the same boot:
`sieve` 139175 and 139600 µs, against this one's 138750 and 140400. So
something in that week's kernels slowed the machine evenly, as memory
placed differently or with longer waits would. Nobody has looked for
which change it was.

## Files and the disk

Reading or writing one 1K block of a file cost about 2 ms of processor
time on either disk. On the SCSI disk each block also took a command of
its own, which costs the processor and the disk as much for 1K as for
16K. The profile was flat: the buffers took a third, the driver a
quarter, the file system a sixth, and the copy a tenth. Three changes
followed, each a separate commit. K/s is for a megabyte written to a file
and read back. The SCSI figures come from the root of `tests/bench` put
on an emulated disk on an Adaptec 1542CF, which no suite does:

```
                 SCSI               IDE
            write    read      write    read
before       406      487       298      351
now          448      573       323      353
```

- **A block written whole was cleared first** if it was reached through
  an indirect block, which is every block of a file past its first 4K.
  `bmap` asked for every such block to be cleared, whereas for a direct
  block it asks only if the write covers part of the block. The clearing
  was 12% of writing a file, and without it the SCSI disk's 406 became
  462.
- **The buffers were 64 whatever the machine had**, and a file's data was
  not kept in them at all. A block read or written up to its end goes on
  the queue of aged buffers, which was always the first to be reused. So
  a file read twice came from the disk twice, and everything else
  (directories, inodes and indirect blocks) had nearly every buffer. Now
  a sixteenth of the memory is buffers, from 64 with 1 MB to 256 with
  4 MB or more. Of the aged buffers, as many are kept as there are
  buffers beyond 64 (`agekeep`, `getnewbuf`), and the oldest are reused
  first. A machine with 1 MB behaves as before. With 4 MB, a 146K file
  read a second time came at 912 K/s, where the first time, and both
  times before the change, it came at 332; the four users of `telcmd`
  gained 5%. 256 is the most buffers there can be while each buffer's
  header, 28 bytes, is in the kernel's data segment: with those headers
  and a hash table of 128 chains to find them, 1.7K of that segment is
  left. With 64 chains, four buffers to a chain, a file was read 3%
  slower than with 64 buffers.
- **The SCSI driver sends one command for several transfers** when they
  are in its queue together and are contiguous on the disk
  (docs/disks.md). A file read sequentially on such a disk is read ahead
  16 blocks at a time, starting eight blocks early, and the driver is
  held back until all of them are queued. Without holding the driver
  back, nothing was gained in the emulator, whose disk answers before the
  second transfer can be queued; a real disk takes 2 ms. Writes are
  merged only when the disk is slower than the program writing, which the
  emulator's disk never is. So in the emulator, the driver's search for
  more transfers to merge and the longer buffer table are a cost with no
  gain: 448, where the first change alone gave 462. The IDE driver does
  not merge transfers, and reading 16 blocks ahead there cost 6% and
  gained nothing, so it reads one block ahead as before. On IDE the
  processor moves every byte (`pinsw`, 30% of a read).

A file block read sequentially from the SCSI disk now costs the processor
1.75 ms, of which `bmap` is 14%, the copy to the program 11%, and the
buffers three tenths.

Read-ahead adds cost to reads that are found in the buffers, and the
first version added more than it needed to. `breada` looked for the
block, then for each block ahead, and only then read. Also, a file's
first block, which had not counted as a sequential read, now did.
Running a program again and using a pipe both take this path all the
time, with nothing to fetch. On the SCSI disk, running a program was 4.7%
slower (31.8 ms to 33.3) and a pipe carried 4% less (646 K/s to 620).
`tests/bench`, on the IDE disk, did not show this. Now `breada` first
checks whether the last of the blocks ahead is already in the buffers,
and if it is, it only does the read. A pipe is not read ahead at all,
since its blocks are either in the buffers or written from them one at a
time. A pipe carries 657 K/s, and a byte through one and back takes
3632 us where it took 3732. Running a program takes 32.5 ms; the 2% left
is the cost of the check on the first block. The file figures above did
not change.

On a real machine, the first run of these changes filled the file
system. The cause was a bug in merging transfers that the emulator's
disk, which is never behind, could not show (docs/disks.md); a slow disk
in `tests/kernel` shows it now. With that bug fixed, and before `breada`
checked first, the real machine wrote a megabyte to a file at 359 K/s
where it had been 307, and read it at 455 where it had been 349. A 146K
file was read a second time at 730 K/s, from the buffers. The shell
test's command took 312 ms, against 343. Running a program (36.0 ms
against 34.5) and the pipe (520 K/s against 541) showed the slowdown
described in the previous paragraph. With `breada` checking first, they
are 34.8 ms and 548 K/s, and the file figures are as they were, at 357
and 455.

## The system's own compiler

These figures compare the kernel and the programs built by the system's
own compiler ([the compiler](toolchain.md)) with those built by the cross
compiler, all with the emulator's wait state. The three configurations
are:

- the cross compiler's kernel and programs;
- the system's compiler's kernel with the cross compiler's programs
  (`TOOLS_KERNEL=native`);
- the system's compiler's kernel and programs (`TOOLS_PROGRAMS=native`
  as well).

Beside each figure is its ratio to the first column; above 1 means
slower:

```
test          cross        own kernel        and programs
sieve      124175 us     125000   1.01     132075   1.06
long          100 us        100   1.00        101   1.01
getpid        174 us        184   1.06        185   1.06
write         388 us        416   1.07        418   1.08
stat         1325 us       1400   1.06       1408   1.06
pipe         3600 us       4166   1.16       4200   1.17
pipeio        643 K/s       566   1.14        563   1.14
fork        12890 us      14613   1.13      14556   1.13
exec        32160 us      35330   1.10      35500   1.10
shell      321700 us     330000   1.03     355000   1.10
creat       26330 us      25830   0.98      25840   0.98
fswrite       315 K/s       283   1.11        284   1.11
fsread        353 K/s       298   1.18        299   1.18
pty            43 K/s        40   1.08         36   1.19
tcp           219 K/s       191   1.15        194   1.13
tcprr        7200 us       8600   1.19       8566   1.19
telkey      13464 us      15573   1.16      15806   1.17
telcmd     183750 us     199600   1.09     207900   1.13
```

Where the kernel's extra time went, according to the profile, with each
function's time compared with the cross compiler's kernel. The system's
compiler's static functions are counted under the function before them,
as the cross compiler's symbol tables count them:

- **The spl routines**, which were function calls (`raise`, `lower`,
  `splx`, `splbio`): 646 ms of `telkey`'s 1351 ms extra, 315 of
  `tcprr`'s 709, 271 of `pipeio`'s 436, 232 of `fswrite`'s 382, and 184
  of `pipe`'s 274.
- **The byte swaps**, `ntohs` and `ntohl`, also function calls: 152 ms
  more in `telkey`, 63 in `tcprr`.
- **`setldt`**, which builds a process's descriptor for one of its 32
  slots and is called for each slot in `fork` and `exec`: 168 ms more in
  `fork`, 251 in `exec`. It computed the slot's position in the two
  tables twice, with a division each time, where the cross compiler does
  it once.
- The rest is spread thinly: a few clocks in each function along the
  path, for the stack frame every function has, the far return of a
  static function, and the single register, BX, that the compiler uses
  to address memory.

`tests/system` boots the system and runs its checks in 484 seconds of
emulated time with the cross compiler's kernel, and in 504 with the
system's compiler's kernel: 4% more, which was over its limit of 500. Two
fifths of the difference is `yacc` and `lex` building awk's parser and
scanner, 133 seconds against 141, with `yacc` spending 40% of its time in
the kernel, reading and writing its files. The rest is a second here and
there.

What has been done about it follows, each change a separate commit. The
table compares the system's compiler's kernel with the cross compiler's,
and the last column uses the system's compiler's programs too:

```
test          cross       in line         now           and programs
sieve      124175 us    124600  1.00   124600  1.00   132075  1.06
long          100 us       100  1.00      100  1.00       82  0.82
getpid        174 us       184  1.06      182  1.05      185  1.06
write         388 us       418  1.08      415  1.07      418  1.08
stat         1325 us      1408  1.06     1383  1.04     1383  1.04
pipe         3600 us      3934  1.09     3768  1.05     3768  1.05
pipeio        643 K/s      605  1.06      627  1.03      627  1.03
fork        12890 us     14443  1.12    13886  1.08    13890  1.08
exec        32160 us     34670  1.08    33000  1.03    33330  1.04
shell      321700 us    333300  1.04   320000  0.99   343300  1.07
creat       26330 us     25000  0.95    24670  0.94    24660  0.94
fswrite       315 K/s      299  1.05      307  1.03      307  1.03
fsread        353 K/s      318  1.11      326  1.08      326  1.08
pty            43 K/s       41  1.05       41  1.05       38  1.13
tcp           219 K/s      207  1.06      210  1.04      207  1.06
tcprr        7200 us      8266  1.15     7566  1.05     7600  1.06
telkey      13464 us     14321  1.06    14243  1.06    14296  1.06
telcmd     183750 us    193750  1.05   187075  1.02   188350  1.03
```

- **In line.** The system's compiler expands a function declared
  `__inline`, whose body is assembly, at each place it is called ([the
  compiler](toolchain.md#in-line-functions)). The spl routines and the
  byte swaps are such functions. More than half of the extra time in
  `telkey`, `tcp`, `pipeio` and `fswrite` is gone, and so are two fifths
  of `pipe`'s and a quarter of `tcprr`'s.
- **The code generator and `c2`**, for the rest of the profile that the
  compiler caused:
  - `setldt` now computes the slot's position once (`i286/machdep.c`), as
    the cross compiler did for it. Neither this compiler nor upstream's
    eliminates common subexpressions.
  - A long multiplied or divided by a power of two is now shifted, and
    its unsigned remainder masked. The long product of two words is one
    IMUL or MUL. Before, the library's routines were called for these:
    `namei` divided and multiplied by 512, and the buffer code by 1024.
    A long is shifted a byte at a time and then a bit at a time, instead
    of a bit at a time in a loop: `ctob`'s 9-bit shift takes about 36
    clocks where it took 110. A signed word divided by a power of two is
    a shift, where it was IDIV, as in `userret` on every system call.
    The difference between a pointer and an array's address is a
    subtraction and a borrow.
  - `c2` tracks what ES was loaded with, and removes a load of a value ES
    already holds, which costs 17 clocks in protected mode. The character
    list routines loaded ES again and again. A store through a far
    pointer, when the value to store is already at hand, loads ES:BX from
    DX:AX instead of going through the stack.
  - A static function whose address is never taken returns near ([the
    compiler](toolchain.md#models)), saving 14 clocks per call. `c2` also
    removes a CBW whose AH nothing reads, as when a char is copied.

  `fork`, `exec`, `pipe` and `tcprr` gained most. `tcprr` was the test
  furthest behind, at 1.15, but run alone on that kernel it took 7666 us
  against the cross compiler's 7200, with the same number of packets
  each way (`netstat -s`). The rest of its gap came from whatever else
  fell in its part of the full run. The cross compiler's kernel, with
  `setldt` as it is now and the same code for it, measured as before
  except for `fork`, 7% slower, and `creat`, 8% faster: `update`'s sync
  fell during `fork` that time. Differences of that size in those tests,
  and in `shell`, come from the run, not from the kernel.

What is left is small, a few percent in each test, and is not in any one
place. A profile of `getpid`, `write` or `telkey` compared with the cross
compiler's puts a few more clocks in each function along the path. This
follows from how the code generator is designed. It has one register,
BX, to address memory through, and two, SI and DI, for variables,
whereas the cross compiler keeps a function's values in any free
register. So a third variable, or a loop's bound, lives in the stack
frame, and the same pointer is loaded into BX again after BX was needed
for another pointer. A far pointer is kept in the frame and loaded again
with LES after anything is stored through it, since the store may have
changed the pointer itself. `setldt` and `segfree`, which use far
pointers into the slot tables, are still the functions with the most
extra time in `fork` and `exec`, about 4% of each. Every function has a
stack frame. `tests/system` now takes 483 seconds of emulated time on the
cross compiler's kernel and 489 on the system's compiler's kernel, where
it took 504. `yacc` and `lex` take 134 seconds of that, against 133.

The programs' own code is slowed more than the kernel's, for the same
reasons:

- The sieve is 6% slower: its inner loop adds a variable from the stack
  frame, because there is no third register for it.
- `ls` spends 70% longer in `qsort` and a quarter longer in `printf`,
  which makes `shell` 7% slower.
- `pty`'s 13% is in `bench`'s own loop, which writes the lines and reads
  them.

Most of that would come back with a code generator that allocated
registers (CX and DX, and BX when it is not addressing memory) for
variables and for loop-invariant values. That would mean writing the
code generator again.

## What is left

In the order the profile ranks them. The times are from profiles taken
before the wait state was added.

- **Far calls.** A call and return between two kernel functions costs
  about 50 clocks before any work is done. A 1 ms profile of `write` or
  of TCP shows no single hot spot: the time is spread over every function
  along the path. Short routines called from everywhere are the ones to
  make inline, as the spl routines were.
- **Shifts of longs.** The compiler shifts a long right by a constant
  with a loop, one bit at a time: about 130 clocks for the 10-bit shift
  of `lblkno`, which `rwip`, `bmap`, `namei` and the disk drivers use. An
  inline routine that moves whole bytes first would take a fifth of that,
  which is what the system's own compiler now does (above).
- **A pipe is a file.** A byte through a pipe goes through `rwip`, `bmap`
  and a buffer each way, and that is most of `pipe`'s 2.8 ms now.
- **`fork` and `exec`** are still mostly the copying and clearing of
  memory: `copy` is half of `fork`, and it already uses `rep movsw`.
- **`ls`** is still most of `shell`: `printf` and `qsort` in the C
  library, which nobody here has looked into.
- **A context switch** goes through the swapper, as upstream's does, and
  the samples in `pipe` put it at about 250 us.
