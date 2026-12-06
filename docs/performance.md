# Performance

This page describes how the system's speed is measured, how to find where
its time goes, how much memory it needs, and what has been done about
what the measurements showed.

## What upstream has

Upstream has no benchmark. For watching a running system it has `time`,
`vmstat`, `iostat`, `pstat`, `netstat`, `ps`, `w` and the accounting
programs (`sa`, `lastcomm`). The system has all of them ([programs that read the
kernel](porting.md#programs-that-read-the-kernel)), and also:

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
small-model programs ([profiling](debugging.md#profiling)).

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
Meanwhile the harness (`tests/harness/runtest.py`) does two things:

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
the other tests that boot the system do ([tests](../tests/README.md#the-suites)).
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

Runs of the same tests agree to within a few milliseconds a test, except
`fork` and `shell`, which vary by 2 or 3%. The emulated machine does the
same thing on each run except for its clock chip, which has the host's
time of day, and that moves when `cron` and `update` do their work.
Compare only runs of the same set of tests: `exec`, `shell`, `creat` and
the file tests depend on where earlier tests left the disk's blocks and
the buffers, and `update`'s sync every 30 seconds falls in one test or
another.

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

A sample in the kernel also records where the function it fell in
returns to: the far address above the frame that BP points at.
`kprof.py -c FUNCTION` lists the functions that called FUNCTION, with
each one's share of the time. `pcopy`, `copyin` and `copyout` jump to
`copy` and keep their own frame, so `-c copy` names the function that
asked for each copy: `usave` and `uload` for a user structure going out
of its slot or into it, `uiomove` for a read or a write, and `copy` for
the C function of that name (`i286/machdep.c`), which copies a process's
memory for `fork`.

The machine is stopped while it is sampled, so sampling costs the system
no time and does not change what it does. A sample can fall anywhere,
including in an interrupt handler or where interrupts are disabled.
Profiling needs the emulator, 86Box with its automation socket; no part
of it runs on a real machine.

Its limits:

- A sample is assigned to the nearest symbol at or below its address, and
  the symbol tables hold only names that are not static. So a static
  function's time goes to the function before it. The kernel has some
  static functions, and one of them matters: `trap` in a report includes
  `userret`, which follows it in `sys/i286/trap.c`. `userret` is the path
  back to a process from every trap and system call; as a global, its far
  call would cost a system call 1%. The kernel's assembly code has symbols
  at its busiest places (`vec0`, `allsys`, `alltraps`, `allintr`, `raise`,
  `lower`, `runpend`, `copy`, `str`, `window`). `copy` in a report is the
  loop shared by `copyin`, `copyout` and `pcopy`, which copies between any
  two places in memory. `bench`'s functions are not static, for the same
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
memory the kernel leaves. A pipe that has been written to takes 8K
until it is closed. On a machine with memory to spare, more memory
shows as used than this, because the code of programs that have run is
kept until something else needs the memory.

These were measured in the emulator, with the kernel limited to the
memory each row gives (`extlimit`, `sys/i286/machdep.c`). No machine with
640K and no memory above 1M has been tried.

## On a real machine

The emulator's 286 has one wait state (`cpu_waitstates = 2` in
`tests/harness/86box.cfg`), as a real 10 MHz 286 whose memory takes
three clocks a bus cycle has. Without it, `bench` on a real machine of
the same model took 1.4 to 1.5 times as long as in the emulator, evenly
across tests; with it, most tests are within a tenth. These figures are
from 19 November, with the cross compiler's kernel, the real machine
running from a SCSI disk:

```
test        real machine     emulator        real to emulator
sieve         127075 us        124600        1.02
long              96 us           100        0.96
getpid           200 us           174        1.15
write            433 us           390        1.11
stat            1417 us          1333        1.06
pipe            3834 us          3700        1.04
pipeio           541 K/s          633        1.17
fork           17166 us         13443        1.28
exec           34500 us         31660        1.09
shell         343400 us        306600        1.12
creat          20660 us         24170        0.85
fswrite          307 K/s          298        0.97
fsread           349 K/s          351        1.01
pty               41 K/s           45        1.10
tcp              210 K/s          219        1.04
tcprr           7766 us          7200        1.08
telkey         14375 us         13359        1.08
telcmd        194175 us        199600        0.97
```

Where the two still differ:

- **`fork` and `pipeio`** are the two tests with most of their time in
  `copy`. The emulator seems not to charge `rep movsw` for the wait
  state, so a copy costs more on the real machine than a profile shows.
  The emulator's code has not been read to check.
- **`getpid` and `write`** are mostly the path into the kernel and out: a
  trap through a gate and its return, each a single instruction that does
  many bus cycles. The same may be true of those instructions.
- **`creat`, `fswrite` and `fsread`** ran on different disks. The
  emulator's is an IDE disk, where the processor moves every byte
  (`pinsw`). The real machine's is a SCSI disk, whose adapter moves the
  data itself.

The kernel allocates memory from the lowest address up, so all of this
ran in the lowest part of the machine's memory. Memory on an expansion
card may have more wait states than the machine's own, and nothing here
measured any.

## What was done, and why

The first profiles led to these changes, each a separate commit with its
own figures.

Terminals and the network:

- A writer to a terminal that finds no free character block waits for
  its own output to drain, and is woken when it has (`ttyclwait`,
  `sys/tty.c`). It used to sleep until the next second, and a
  pseudo-terminal carried 2 K/s.
- The character blocks are 1024, in a segment of their own (`NCLIST`,
  `sys/conf/param.c`; `CLSPACE`, `i286/machparam.h`), where there were 68
  in the kernel's data. That is enough for every terminal to have its
  output at its high-water mark and its typed input at once. With 68,
  busy users took every block, and input typed then is dropped without a
  message (`ttyinput`). No terminal's output may hold more than an
  eighth of the blocks (`cinit`).
- The checksum is assembly (`i286/mch_cksum.s`), with the C version kept
  beside it as the reference. It was two thirds of the `tcp` test.
- The NE2000 driver moves a packet to and from the card with `rep insw`
  and `rep outsw` (`insw` and `outsw`, `i286/mch_xxx.s`).
- `telnetd` sends what it has without asking `select` first, since
  neither side blocks. It sets the pseudo-terminal's modes before it
  starts `login`: setting them discards what is waiting to be read, which
  on a busy machine was the prompt ([the network](network.md)).
- `telnetd` copies a terminal's output to the network a run at a time:
  `memchr` finds the next IAC or carriage return, and the bytes before
  it go in one `memcpy`. Going through every byte was 17% of `telcmd`.
  `memchr` is now assembly (`libc/i286/gen/memchr.s`). With the system
  built by its own compiler, `telcmd` went from 194600 to 170825 µs.
  Some of that is in `bench` itself, which plays the users' machines and
  uses `memchr` too.
- The network has 256 mbufs and 20 clusters, where the PDP-11 has 170
  and 12. Six users over the loopback interface ran out.

System calls:

- `syscall` makes three fewer far calls on each call (`i286/trap.c`): the
  copy of the argument registers, `setpri`, and an `spl0` that usually
  had nothing to do.
- The spl routines are in line (`machparam.h`), in the network code too.
  As calls they were 12% of `tcprr` and 9% of `pipe`.
- `namei`'s loop over a path name component, a quarter of `stat`, and
  `scanc`, which `ttwrite` passes a terminal's output through, are
  assembly (`mch_xxx.s`).
- The compiler's routine for dividing longs handles a divisor wider than
  16 bits with one hardware divide and a correction
  (`libc/i286/crt/i4d.s`).

Files and the disk:

- A pipe keeps what is written to it in 8K of memory of its own
  (`sys_pipe.c`), not in the file system's blocks, which cost `rwip`,
  `bmap` and the buffer routines for each piece of each read and write.
  `pipe` went from 3800 to 2700 µs, and `pipeio` from 574 to 1058 K/s.
  The pipe gets the memory at a write to it while it is empty, and frees
  it when it is closed. When no memory is free, the pipe goes through the
  file system, as upstream's does, until it is next empty.
- A write to a pipe in the file system at the start of a block gets a
  buffer without reading the block from the disk first (`rwip`).
- A block written whole is not cleared first when it is reached through
  an indirect block (`bmap`). The clearing was 12% of writing a file.
- A sixteenth of memory is buffers, from 64 with 1 MB to 256 with 4 MB or
  more, and as many aged buffers are kept as there are buffers beyond 64
  (`agekeep`, `getnewbuf`), so a file read again comes from the buffers.
  256 is as many as there can be while each buffer's header is in the
  kernel's data segment.
- The SCSI driver sends one command for contiguous transfers queued
  together ([disks](disks.md)), and a file read sequentially from a SCSI
  disk is read ahead 16 blocks at a time. On IDE, where the processor
  moves every byte, reading 16 ahead gained nothing, so it reads one
  block ahead. `breada` first checks whether the last block ahead is
  already in the buffers, and a pipe is not read ahead.

Programs and the C library, for `shell`, of which `ls` was a third. With
the system built by its own compiler, `shell` went from 283400 to 230000
µs:

- `qsort` first checks whether the records are already in order, at a
  comparison each, and leaves them as they are if so. `mkfs` writes each
  directory in order, so `ls` of one of the system's own directories
  sorts in one pass. Records of a whole number of words are exchanged a
  word at a time (`gen/qsort.c`). The sort was 6% of `shell`, and is now
  under 2%.
- `realloc` copies with `memcpy`, where a loop in C took about 90 clocks
  a word (`gen/malloc.c`). The loop was 3% of `shell`.
- `fputs` puts a string that fits into the buffer itself, where it went
  through `__sfvwrite` (`stdio/fputs.c`). `printf` puts what fits into
  the buffer with one `memcpy`, and a `%s` with no flags, width or
  precision goes out without the padding (`stdio/vfprintf.c`).
- `ls` without `-i`, `-s` or `-l` no longer `sprintf`s three empty
  strings for each name (`bin/ls/ls.c`). That was 9% of `shell`.

Tried with no effect: compiling the kernel for speed (`-ot`) changed
every test by less than 2%.

## The system's own compiler

These figures compare the kernel and the programs built by the system's
own compiler ([the compiler](toolchain.md)) with those built by the cross
compiler, all with the emulator's wait state:

- `cross`: the cross compiler's kernel and programs;
- `own kernel`: the system's compiler's kernel with the cross compiler's
  programs (`TOOLS_KERNEL=native`);
- `and programs`: the system's compiler's kernel and programs
  (`TOOLS_PROGRAMS=native` as well).

Beside each figure is its ratio to the first column; above 1 means
slower:

```
test         cross          own kernel     and programs
sieve       124175 us     124600  1.00     132075  1.06
long           100 us        100  1.00         82  0.82
getpid         174 us        182  1.05        185  1.06
write          388 us        415  1.07        418  1.08
stat          1325 us       1383  1.04       1383  1.04
pipe          3600 us       3768  1.05       3768  1.05
pipeio         643 K/s       627  1.03        627  1.03
fork         12890 us      13886  1.08      13890  1.08
exec         32160 us      33000  1.03      33330  1.04
shell       321700 us     320000  0.99     343300  1.07
creat        26330 us      24670  0.94      24660  0.94
fswrite        315 K/s       307  1.03        307  1.03
fsread         353 K/s       326  1.08        326  1.08
pty             43 K/s        41  1.05         38  1.13
tcp            219 K/s       210  1.04        207  1.06
tcprr         7200 us       7566  1.05       7600  1.06
telkey       13464 us      14243  1.06      14296  1.06
telcmd      183750 us     187075  1.02     188350  1.03
```

The system's compiler's kernel was at first up to a fifth slower, most of
it in the spl routines and the byte swaps, which were function calls, and
in `setldt`. These brought it to the figures above:

- **In line.** The system's compiler expands a function declared
  `__inline`, whose body is assembly, at each place it is called ([the
  compiler](toolchain.md#in-line-functions)). The spl routines and the
  byte swaps are such functions.
- **`setldt`** computes a slot's position in the two tables once
  (`i286/machdep.c`). Neither this compiler nor upstream's eliminates
  common subexpressions.
- **The code generator.** A long multiplied or divided by a power of two
  is shifted, and its unsigned remainder masked. The long product of two
  words is one IMUL or MUL. A long is shifted a byte at a time and then a
  bit at a time. A signed word divided by a power of two is a shift.
- **`c2`** tracks what ES was loaded with, and removes a load of a value
  ES already holds, which costs 17 clocks in protected mode. A store
  through a far pointer, when the value to store is already at hand,
  loads ES:BX from DX:AX instead of going through the stack. It also
  removes a CBW whose AH nothing reads.
- A static function whose address is never taken returns near ([the
  compiler](toolchain.md#models)), saving 14 clocks per call.

What is left is a few percent in each test, not in any one place. One
fix was tried on 2 December and not kept: giving undeclared variables
SI, DI and CX won back 4% of `sieve` and 1% or less elsewhere.

`c2` keeps a value from the stack frame in a register across a store
through a pointer, when the function takes no address in its frame.
That removes under 1% of the instructions of the kernel and most
programs. zlib's deflate, in the large model, reaches nearly everything
through a far pointer to its state, which `c2` had loaded again after
each store through it: a third of those loads go, and `gzip` takes 2½%
less time.

A character compared with a constant that a character can hold, or with
another character of its kind, is compared as a byte, and is not made
an int first. That removes 0.7% of the instructions over the tree, and
a quarter of the instructions that make a character an int. `grep`
takes 4% less time with `e.*t;` and about the same with a plain word:
the loop that looks for a word's first letter compares each character
with an int.

### On the real machine

The real machine's figures of 19 November ([above](#on-a-real-machine))
are of the cross compiler's kernel and programs. Those of 27 November
are of the system's own, kernel and programs. Beside them are the same
two builds in the emulator on 2 December, from a SCSI disk, with 4 MB:

```
              real machine               emulator
test        cross     own   ratio     cross     own   ratio
sieve      127075  139175   1.10     124600  132500   1.06
long           96      85   0.89        100      83   0.83
getpid        200     213   1.07        175     187   1.07
write         433     471   1.09        391     420   1.07
stat         1417    1591   1.12       1342    1417   1.06
pipe         3834    4200   1.10       3868    3800   0.98
fork        17166   17886   1.04      13166   13886   1.05
exec        34500   37000   1.07      33000   33830   1.03
tcprr        7766    8366   1.08       7232    7634   1.06
```

The card image of 19 November, booted in the same emulator, gives the
cross build's figures of 2 December, within 1% or better, in each test
above except `pipe`. `pipe` varies by 5% from one run to the next: in
one boot, the cross kernel gave 3868 µs with one build of `bench` and
3666 µs with the other, and `pipe` spends almost no time in the program.
So nothing but the compiler made the real machine slower that week. `long` is quicker with the system's
compiler, which multiplies two words with one instruction.

The real machine is slowed more than the emulator. `sieve` takes 1.02
times as long there as in the emulator with the cross compiler's code,
and 1.05 times as long with the system's own.

## What is left

In the order the profile ranks them:

- **Far calls.** A call and return between two kernel functions costs
  about 50 clocks before any work is done. A 1 ms profile of `write` or
  of TCP shows no single hot spot: the time is spread over every function
  along the path. Short routines called from everywhere are the ones to
  make inline, as the spl routines were.
- **`fork` and `exec`** are still mostly the copying and clearing of
  memory: `copy` is half of `fork`, and it already uses `rep movsw`.
  They are most of `shell`, which is now 69% the kernel. `ls`'s own code
  is 17%, spread over reading the directory, `malloc` and the string
  routines.
- **A context switch** goes through the swapper, as upstream's does.
  Switching is a fifth of `pipe` but 4 to 5% of `telkey` and `telcmd`, of
  which going straight to the next process would save perhaps half.
  Copying the user structures of processes that share a slot is under
  2% of either telnet test (`kprof.py -c copy`).
