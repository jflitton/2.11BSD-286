# Performance

This page explains how the system's speed is measured, where its time
goes, how much memory it needs, and what was changed because of the
measurements. It is for anyone measuring the system or making it faster.

## What upstream has

Upstream, 2.11BSD as distributed, has no benchmark. For watching a
running system it has `time`, `vmstat`, `iostat`, `pstat`, `netstat`,
`ps`, `w` and the accounting programs (`sa`, `lastcomm`). This system
has all of them ([programs that read the
kernel](porting.md#programs-that-read-the-kernel)), and also:

- `top` shows the processes that are using the processor, with totals
  above them.
- `tracebuf` prints the kernel's counts of how much disk work its
  buffers saved. It counts the blocks found in the buffers and not
  found, the blocks written, and the blocks read ahead.
- `sysctl` prints and sets the kernel values that the `sysctl` system
  call offers.

The kernel keeps upstream's counters (`UCB_METER`,
[processes](processes.md#counting)), which `vmstat`, `iostat`, `top` and
`tracebuf` read. Upstream's kernel profiling (`PROFILE`) needs a PDP-11
clock board and, by upstream's own comment, does not work. The port
leaves it out and samples the processor from the emulator instead
([kprof](#where-the-time-goes-kprof)).

Profiling a program works. The kernel has `profil`, and the C library
has `mcrt0`, `monitor` and `mcount`, so `cc -p` and `prof` work for
small-model programs ([profiling](debugging.md#profiling)).

## bench

`bench` (`/usr/local/bench`) is this port's benchmark. Its 18 tests
each time a fixed amount of one kind of work, from the cheapest system
call to four users typing over telnet
([the tests](../usr/src/local/bench/README.286)). The work is the same
on every run, so two runs differ only when the system or the machine
behaves differently.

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

`TOOLS`, `TOOLS_KERNEL` and `TOOLS_PROGRAMS` choose which build
`tests/bench` boots, as for the other suites
([tests](../tests/README.md#the-suites)), and the profile is read
against that build. The figures below are for the cross compiler's
system unless they say otherwise. The output goes in `obj/tests/bench`,
or in `bench-n` and the like for the other builds:

- `results.txt` is the table of results, which is also printed.
- `kprof.txt` says where each test's time went.
- `profile.txt` and `marks.txt` hold the samples and the times of the
  marks. `tools/kprof.py` can make other reports from them.

To measure a change, copy `results.txt` somewhere else before making the
change, and pass the copy as `BASE` afterwards. The table then also shows
each test's earlier result and the change in percent, positive for
faster.

A run takes about three minutes of host time. A run also tries
`tracebuf`, `sysctl` and `top`, and runs `bench` with named tests and
the work doubled. `tests/bench` fails if any of these does not do what
it should. `tests/bench` does not fail because a test is slow.

Runs of the same tests agree to within a few milliseconds a test, except
`fork` and `shell`, which vary by 2 or 3%. The emulated machine does the
same thing on each run except for its clock chip, which has the host's
time of day, and the time of day shifts when `cron` and `update` do
their work. Compare only runs of the same set of tests. `exec`, `shell`,
`creat` and the file tests depend on where earlier tests left the disk's
blocks and the buffers, and `update`'s sync every 30 seconds falls in
one test or another.

## Where the time goes: kprof

Every few milliseconds of emulated time, the harness stops the machine,
asks the emulator for the processor's registers, and reads the name of
the running program from the kernel's memory (`u.u_comm`). The only
support the kernel has for this is a variable, `ucomm`, that says where
that field is in a user structure. `tools/kprof.py` looks up each
sampled address. If the processor was in ring 0, `kprof.py` uses the
kernel's symbol table. If the processor was in a process, `kprof.py`
uses the program's symbol table, taken from the build (`obj/build/syms`,
or `obj/nbuild/syms` for the system's own tools). The report shows how
the time divides between processes, the kernel and the idle loop, and
lists the functions that took most of the time:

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
returns to, which is the far address above the frame that BP points at.
`kprof.py -c FUNCTION` lists the functions that called FUNCTION, with
each one's share of the time. `pcopy`, `copyin` and `copyout` jump to
`copy` and keep their own frame, so `-c copy` names the function that
asked for each copy. That function is `usave` or `uload` for a user
structure going out of its slot or into it, and `uiomove` for a read or
a write. It is `copy`, the C function of that name (`i286/machdep.c`),
for a process's memory copied by `fork`.

The machine is stopped while it is sampled, so sampling costs the system
no time and does not change what it does. A sample can fall anywhere,
including in an interrupt handler or where interrupts are disabled.
Profiling needs 86Box with its automation socket, so it cannot be done
on a real machine.

The profiler has these limits:

- A sample is assigned to the nearest symbol at or below its address,
  and the symbol tables hold only names that are not static. So a static
  function's time goes to the function before it. The kernel has some
  static functions, and one of them matters: `trap` in a report includes
  `userret`, which follows it in `sys/i286/trap.c`. `userret` is the
  path back to a process from every trap and system call. If it were
  global, the far call to it would cost a system call 1%. The kernel's
  assembly code has symbols at its busiest places (`vec0`, `allsys`,
  `alltraps`, `allintr`, `raise`, `lower`, `runpend`, `copy`, `str`,
  `window`). `copy` in a report is the loop shared by `copyin`,
  `copyout` and `pcopy`, which copies between any two places in memory.
  `bench`'s functions are not static, so that they can be told apart
  too. Kernels and programs built by the system's own tools also have
  the static names in their symbol tables, and the assembly labels
  except those that start with a dot, so a profile of them names more
  places.
- A request to the emulator takes over a millisecond of host time, and a
  sample takes three requests. With 5 ms between samples, a run goes at
  about the speed of the real machine. With 1 ms, a run is four times
  slower.
- A sample can only be taken a whole number of milliseconds after the
  machine started, and the clock interrupts every 16.6665 ms. So a
  sample falls at one of 50 offsets from the last tick, a third of a
  millisecond apart, and the offsets shift by a whole third only every
  half minute. Some work is done at every tick and takes less than a
  third of a millisecond, above all the clock's own interrupt handler.
  That work is seen too often or too seldom in any part of a run shorter
  than half a minute. Samples at even intervals were far worse, so they
  are taken at uneven ones (`tests/harness/runtest.py`).
- A program is identified by its name, so two programs with the same name
  count as one.

## How much memory

The minimum is 1 MB (640K, plus 384K above 1M), which is the least
memory such a machine was sold with. Have 2 MB if you can, so that a few
users at once do not cause swapping. The kernel and the network take
405K, and with 1 MB the buffers take 64K more. With more memory, a
sixteenth of it is buffers, up to 256K with 4 MB. The buffers beyond the
first 64K keep file data, so a file read again does not come from the
disk again. The rest of the memory is for more users and larger
programs:

| memory | buffers | left for programs | free after booting, logged in | four users on telnet |
|---|---|---|---|---|
| 1 MB | 64K | 553K | 130 to 165K | within 4% of the speed with 4 MB; 100K swapped out |
| 2 MB | 128K | 1.5 MB | 895K | nothing swapped |
| 4 MB | 256K | 3.4 MB | 2.7 MB | nothing swapped |

These figures are for the system in multi-user mode with its daemons,
including `inetd`, which are a dozen processes and take 470K. The
largest program is `tcsh`, with 150K of code and data. A process may
have 2 MB, or all the memory the kernel leaves if that is less. The
kernel prints the limit as `user mem` when it starts.

A process is swapped out whole, its user structure with it, so a machine
short of memory waits for its disk but does not fail. A program that is
larger than the memory the kernel leaves is refused, which means that
`exec`, or the program's request for more memory, fails
([swapping](processes.md#swapping)). A pipe that has been written to
takes 8K until it is closed. On a machine with memory to spare, more
memory shows as used than this, because the code of programs that have
run is kept until something else needs the memory.

These were measured in the emulator, with the kernel limited to the
memory each row gives (`extlimit`, `sys/i286/machdep.c`). No machine with
640K and no memory above 1M has been tried.

## On a real machine

The emulator's 286 has one wait state (`cpu_waitstates = 2` in
`tests/harness/86box.cfg`), as a real 10 MHz 286 whose memory takes
three clocks a bus cycle has. Without the wait state, `bench` on a real
machine of the same model took 1.4 to 1.5 times as long as in the
emulator, evenly across tests. With the wait state, most tests are
within a tenth. These figures are from 19 November, with the cross
compiler's kernel, the real machine running from a SCSI disk:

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

The two still differ in these tests:

- `fork` and `pipeio` are the two tests that spend most of their time in
  `copy`. The emulator seems not to charge `rep movsw` for the wait
  state, so a copy costs more on the real machine than a profile shows.
  The emulator's code has not been read to check.
- `getpid` and `write` spend most of their time on the path into the
  kernel and out. That is a trap through a gate and its return, each a
  single instruction that does many bus cycles. The emulator may not
  charge those instructions for the wait state either.
- `creat`, `fswrite` and `fsread` ran on different disks. The emulator's
  is an IDE disk, where the processor moves every byte (`pinsw`). The
  real machine's is a SCSI disk, whose adapter moves the data itself.

The kernel allocates memory from the lowest address up, so all of this
ran in the lowest part of the machine's memory. Memory on an expansion
card may have more wait states than the machine's own, and none of
these measurements used such memory.

## What was done, and why

The first profiles led to these changes. Each is a separate commit with
its own figures.

These changes are to the terminals and the network:

- A writer to a terminal that finds no free character block waits for
  its own output to drain, and is woken when the output has drained
  (`ttyclwait`, `sys/tty.c`). The writer used to sleep until the next
  second, and a pseudo-terminal carried 2 K/s.
- There are 1024 character blocks, which hold the terminals' input and
  output, in a segment of their own (`NCLIST`, `sys/conf/param.c`;
  `CLSPACE`, `i286/machparam.h`). There were 68, in the kernel's data.
  1024 blocks are enough for every terminal to have its output at its
  high-water mark and its typed input at once. With 68, busy users took
  every block, and input typed when none is free is dropped without a
  message (`ttyinput`). No terminal's output may hold more than an
  eighth of the blocks (`cinit`).
- The checksum is assembly (`i286/mch_cksum.s`), with the C version kept
  beside it as the reference. The C checksum was two thirds of the `tcp`
  test.
- The NE2000 driver moves a packet to and from the card with `rep insw`
  and `rep outsw` (`insw` and `outsw`, `i286/mch_xxx.s`).
- `telnetd` sends what it has without asking `select` first, since
  neither side blocks. `telnetd` also sets the pseudo-terminal's modes
  before it starts `login`, because setting them discards what is
  waiting to be read, which on a busy machine was the prompt ([the
  network](network.md)).
- `telnetd` copies a terminal's output to the network a run at a time.
  `memchr` finds the next IAC (the byte that starts a telnet command) or
  carriage return, and the bytes before it go in one `memcpy`. Going
  through every byte was 17% of `telcmd`. `memchr` is now assembly
  (`libc/i286/gen/memchr.s`). With the system built by its own compiler,
  `telcmd` went from 194600 to 170825 µs. Some of that is in `bench`
  itself, which plays the users' machines and uses `memchr` too.
- The network has 256 mbufs and 20 clusters, where the PDP-11 has 170
  and 12. Six users over the loopback interface ran out.

These changes are to system calls:

- `syscall` makes three fewer far calls on each system call
  (`i286/trap.c`). They were the copy of the argument registers,
  `setpri`, and an `spl0` that usually had nothing to do.
- The spl routines, which set the interrupt priority level, are expanded
  in line (`machparam.h`), in the network code too. As calls they were
  12% of `tcprr` and 9% of `pipe`.
- `namei`'s loop over a path name component, a quarter of `stat`, and
  `scanc`, which `ttwrite` passes a terminal's output through, are
  assembly (`mch_xxx.s`).
- The compiler's routine for dividing longs handles a divisor wider than
  16 bits with one hardware divide and a correction
  (`libc/i286/crt/i4d.s`).

One change is to processes:

- `fork`, `exec` and `exit` go through a process's 32 segment slots in
  one loop (`setldts`, `i286/machdep.c`; `segfreeall`, `sys/vm_proc.c`).
  They used to call `setldt` or `segfree` for every slot, and a
  small-model program uses two slots. Those calls were 17% of `fork` and
  15% of `exec`. `fork` went from 13780 to 12150 µs, `exec` from 33940
  to 30830, and `shell` from 226100 to 218300.

These changes are to files and the disk:

- A pipe keeps what is written to it in 8K of memory of its own
  (`sys_pipe.c`), not in the file system's blocks, which cost `rwip`,
  `bmap` and the buffer routines for each piece of each read and write.
  `pipe` went from 3800 to 2700 µs, and `pipeio` from 574 to 1058 K/s.
  The pipe gets its 8K at a write while the pipe is empty, and frees the
  8K when the pipe is closed. When no memory is free, the pipe goes
  through the file system, as upstream's does, until the pipe is next
  empty.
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
  moves every byte, reading 16 ahead gained nothing, so on IDE the
  system reads one block ahead. `breada` first checks whether the last
  block ahead is already in the buffers, and a pipe is not read ahead.

These changes are to programs and the C library. They are for the
`shell` test, of which `ls` was a third. With the system built by its
own compiler, `shell` went from 283400 to 230000 µs:

- `qsort` first checks whether the records are already in order, which
  takes one comparison for each record, and leaves them as they are if
  so. `mkfs` writes each directory in order, so `ls` of one of the
  system's own directories sorts in one pass. Records of a whole number
  of words are exchanged a word at a time (`gen/qsort.c`). The sort was
  6% of `shell`, and is now under 2%.
- `realloc` copies with `memcpy`, where a loop in C took about 90 clocks
  a word (`gen/malloc.c`). The loop was 3% of `shell`.
- `fputs` copies a string that fits into the buffer by itself, where
  `fputs` used to go through `__sfvwrite` (`stdio/fputs.c`). `printf`
  puts what fits into the buffer with one `memcpy`, and a `%s` with no
  flags, width or precision goes out without the padding
  (`stdio/vfprintf.c`).
- `ls` without `-i`, `-s` or `-l` no longer `sprintf`s three empty
  strings for each name (`bin/ls/ls.c`). That was 9% of `shell`.

Compiling the kernel for speed (`-ot`) was tried too. It changed every
test by less than 2%.

## The system's own compiler

This section compares the kernel and the programs built by the system's
own compiler ([the compiler](toolchain.md)) with those built by the
cross compiler. The figures come from three builds, all with the
emulator's wait state:

- the cross compiler's kernel and programs
- the system's compiler's kernel, with the cross compiler's programs
  (`TOOLS_KERNEL=native`)
- the system's compiler's kernel and programs (`TOOLS_PROGRAMS=native`
  as well)

With the kernel from the system's own compiler, most tests take 2 to 8%
longer than with the cross compiler's kernel, and `creat` takes 6% less.
Programs from the system's own compiler add little more, except to
`sieve` (6%), `shell` (7%) and `pty` (13% in all). `long` takes 18%
less, since the system's compiler multiplies two words with one
instruction.

The kernel from the system's own compiler was at first up to a fifth
slower. Most of the difference was in the spl routines and the byte
swaps, which were function calls, and in `setldt`. These changes brought
the kernel to the figures above:

- The system's compiler expands a function declared `__inline`, whose
  body is assembly, at each place it is called ([the
  compiler](toolchain.md#in-line-functions)). The spl routines and the
  byte swaps are such functions.
- `setldt` computes a slot's position in the two tables once
  (`i286/machdep.c`), because neither the system's compiler nor
  upstream's eliminates common subexpressions.
- The code generator uses cheaper instructions for some arithmetic. A
  long multiplied or divided by a power of two is shifted, and its
  unsigned remainder masked. The long product of two words is one IMUL
  or MUL. A long is shifted a byte at a time and then a bit at a time. A
  signed word divided by a power of two is a shift.
- `c2`, the compiler's optimizer, tracks what ES was loaded with. It
  removes a load of a value ES already holds, which costs 17 clocks in
  protected mode. A store through a far pointer, when the value to store
  is already at hand, loads ES:BX from DX:AX instead of going through
  the stack. `c2` also removes a CBW whose AH nothing reads.
- A static function whose address is never taken returns near ([the
  compiler](toolchain.md#models)), saving 14 clocks per call.
- The linker turns a far call to a function in the caller's own segment
  into `push cs` and a near call ([the
  linker](toolchain.md#the-linker)), which take 10 clocks where the far
  call takes 26. 1777 of the kernel's 3323 far calls are of that kind.
  `getpid`, `write`, `pipe`, `tcprr`, `fswrite` and `fsread` take 1½ to
  2% less time and `pty` 3% less. `stat`, `creat`, `exec` and `shell`
  are as they were.

The difference that is left is a few percent in each test, not in any
one place. One fix was tried on 2 December and not kept. Giving
undeclared variables SI, DI and CX won back 4% of `sieve` and 1% or less
elsewhere.

`c2` keeps a value from the stack frame in a register across a store
through a pointer, when the function takes no address in its frame. That
removes under 1% of the instructions of the kernel and most programs. It
does more for zlib's deflate, in the large model, which reaches nearly
everything through a far pointer to its state. `c2` used to load that
pointer again after each store through it. A third of those loads are
gone, and `gzip` takes 2½% less time.

A character compared with a constant that a character can hold, or with
another character of its kind, is compared as a byte, and is not made an
int first. That removes 0.7% of the instructions over the tree, and a
quarter of the instructions that make a character an int. `grep` takes
4% less time with `e.*t;` and about the same with a plain word, because
the loop that looks for a word's first letter compares each character
with an int.

### On the real machine

On the real machine on 27 November, the system's own build took 4 to 12%
longer than the cross build of 19 November in each test but `long`,
against at most 7% in the emulator. Nothing but the compiler had
changed: the disk image of 19 November, booted in the emulator, gives
the cross build's figures of 2 December within 1%, except for `pipe`,
which varies 5% from run to run. The system's own code slows the real
machine more than the emulator. `sieve` takes 1.02 times as long on the
real machine with the cross compiler's code, and 1.05 times with the
system's own.

## What is left

These are the largest costs that are left, in the order the profile
ranks them:

- Far calls cost the most. A call and return between two kernel
  functions costs about 50 clocks before any work is done, or 35 when
  the two are in one segment. A 1 ms profile of `write` or of TCP shows
  no single hot spot, because the time is spread over every function
  along the path. Short routines called from everywhere are the ones to
  make inline, as the spl routines were.
- `fork` and `exec` are still mostly the copying and clearing of memory.
  `copy` is half of `fork`, and `copy` already uses `rep movsw`. `fork`
  and `exec` are most of `shell`, which is now 69% the kernel. `ls`'s
  own code is 17%, spread over reading the directory, `malloc` and the
  string routines.
- A context switch goes through the swapper, as upstream's does.
  Switching is a fifth of `pipe` but 4 to 5% of `telkey` and `telcmd`,
  of which going straight to the next process would save perhaps half.
  Copying the user structures of processes that share a slot is under 2%
  of either telnet test (`kprof.py -c copy`).
