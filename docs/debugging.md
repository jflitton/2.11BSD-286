# Debugging

For finding out why a program or the kernel failed: tracing system
calls, `adb`, crash dumps and profiling.

## Following a program

The kernel's `sctrace`, set with `tools/kpatch.py obj/PC/unix sctrace=1`,
prints on the console each system call that fails, each call that this
kernel does not have, each program executed, each exit and each fault,
in the form `login[7]: call 149: error 22`. Set to 2, `sctrace` prints
every call.

The Bourne shell faults on purpose. As in the Seventh Edition, it
catches the segmentation violation it gets when it runs past its break,
moves the break up and carries on (`bin/sh/fault.c`). So each shell
shows a fault or two, such as `sh[2]: trap 13 at F:12D`, and these are
among the last exceptions the harness lists when a test fails.

## adb

`adb` is upstream's, with its PDP-11 parts rewritten for the 286:

- the disassembler (`opset.c`). It prints the 286's and the 287's
  instructions in `as`'s syntax, which is NASM's.
- the registers, from the trap frame at the top of the process's user
  structure (`machine/frame.h`), and the 287's registers, which `$f`
  prints.
- breakpoints: an INT 3 in place of an instruction's first byte.
- the stack. `$c` follows the stack by BP, the frame pointer that every
  function compiled by the system's compiler keeps, with far returns in
  the medium and large models. It follows the cross compiler's frames
  too, whose functions may save SI and DI before BP, and whose static
  functions are called near and have no symbols. A frame is found by the
  address a call returns to, which `adb` recognises by the instruction
  before that address. When the code of the frame's function does not
  show how many words it saved, the code of the function the call went
  to does.
- the maps of a program, a core file and the kernel, which are maps of
  segments.

Overlays, and `$a`, the ALGOL 68 backtrace, went with the PDP-11.

An address is written as a far pointer is: the selector in the high
word and the offset in the low word. An address whose selector is 0 is
in its command's default segment: the code segment for `?` and the data
segment for `/`. So in a small-model program a 16-bit address means
what it did on the PDP-11 with separate I and D space. A symbol's value
includes its segment. Numbers are read and printed in hexadecimal,
where upstream's were octal: `$o` and `$d` make input octal or decimal,
and `$x` makes it hexadecimal again. `P` prints a far pointer as a
symbol. `*`, the word at an address, keeps that address's segment when
it is not the default one, since a near pointer stored in the network's
data segment points into that segment ([the network](network.md)):
`*_ifnet$<ifnet` prints the first interface. A selector's low two bits,
its privilege level, do not change its segment. The kernel marks the
network's functions among the callouts with a privilege level of one
(`SUPERFUN`).

A core file holds the user structure, the process's segment table, and
each of the process's own segments (`core(5)`). It is named
`prog.core`, as upstream's kernel names it. Upstream's `adb` still looks
for `core`, and so does this port's `adb`, so give the name:
`adb prog prog.core`. `adb -k /unix /dev/kmem` reads the running kernel,
whose segment N is at N × 64K in `/dev/kmem`. The scripts in
`/usr/share/adb` print the kernel's structures as the 286 compiler lays
them out:

- `*_uptr$<u`: the running process's user structure;
- `_proc$<proc`: the first slot of the process table;
- `$<callout`: the clock's callouts;
- `*_mfreelist$<mbuf.nxt`: the free mbufs.

`$c` follows a stack in the kernel from a frame it is given.
`*(_uslot+118)$c` is the swapper's stack, from the BP in its `u_rsave`;
the first slot of user structures belongs to the swapper alone
(`machine/machdep.c`). `adb -k` reads a crash dump as well, and in a
dump `$c` starts where the dump was taken ([crash dumps](#crash-dumps)).
`#` before anything but a hexadecimal digit is logical negation, as in
4.3BSD's `adb`; the `callout.next` script ends its list with `#`.

In the kernel, `ptrace` takes the address in the traced process as a
far pointer, whatever the caller's model (`syscalls.tab`). Before
`ptrace` reads or writes the 287's registers in the user structure,
`ptrace` has the 287 save its registers there (`fpsync`), as a core dump
does.

## Crash dumps

Upstream's `savecore` saves the dump that a panic leaves in the swap
area ([disks](disks.md#crash-dumps)), with the kernel that took it.
`/etc/rc` runs `savecore` at the next start if `/etc/crash` is a
directory or a link to one, as upstream's `rc` does
([configuring](configuring.md#crash-dumps)).

`savecore` copies `/unix` to `unix.N` and the dump to `core.N`, in
`/etc/crash`, where N is the number in the file `bounds` in that
directory, and then adds one to that number. `savecore` writes in
`/usr/adm/shutdownlog`, which `etc`'s Makefile installs as upstream's
does, when the system started again and which panic it started after.
`savecore` then clears the time in the dump, so that the next start does
not save the dump again. A dump is as big as memory, including the
hole from 640K to 1M: 4.4 MB on a machine with 4 MB. If there is a
number in `minfree`, `savecore` saves nothing when the file system has
fewer kilobytes free than that.

`savecore` finds what it reads in the dump (the time, the panic message
and the kernel version) through the kernel's segments, whose locations
are in the global descriptor table saved in the dump. `savecore` takes
the dump's length from the dump's header (`machine/seg.h`).

```
adb -k /usr/crash/unix.0 /usr/crash/core.0
*_panicstr/s	the panic's message
$c		the stack, from where the dump was taken: _dumpsys, _boot,
		_panic and what called it, back to the system call
*_uptr$<u	the user structure of the process that was running
```

`ps` and `pstat` read a dump with `-k`, as upstream's do:
`ps -alx -k /usr/crash/core.0:/usr/crash/unix.0` lists the processes in
the dump, and `pstat -p -k /usr/crash/unix.0:/usr/crash/core.0` prints
the process table. `adb`, `ps` and `pstat` recognise a dump by its
header, and read each of the kernel's segments from where the
descriptors saved in the dump say the segment is. `crash(8)` is
upstream's, with the PDP-11's traps, registers and console switches
rewritten for the 286.

## Profiling

`cc -p` compiles a program so that it counts the calls to each of its
functions, and links it with `/lib/mcrt0.o` and `/usr/lib/libc_p.a`,
the C library compiled the same way. When the program exits it writes
`mon.out`. From that file and the program's symbols, `prof` reports for
each function how much of the time it took, from the clock's record of
where the program was at each tick, how many times it was called, and
how long a call took:

```sh
cc -p -O -o prog prog.c
./prog
prof prog
```

Profiling is upstream's, with what the 286 needed:

- Profiling works for the small model only. The kernel's record of where
  a program is, `profil(2)`, records IP, which does not say which code
  segment. `cc -p` with `-mm` or `-ml` says so and does nothing, and the
  compiler's second pass refuses `-p` with those models too.
- A function compiled with `-p` calls `mcount` once it has set up its
  frame, passing the address of its counter on the stack, where the
  PDP-11 passed it in r0 (`lib/ccom/i286/c15.c`,
  `lib/libc/i286/csu/mcount.s`).
- The C code in `libc_p.a` is compiled with `-p`, and its system call
  stubs count their calls (`mkstubs -p`). The rest of `libc_p.a`'s
  assembly code is the small model's. The time a system call takes in
  the kernel is counted where the program made the call, in its stub.
- `mon.c` is upstream's. `mcount` is in a file of its own, where
  upstream put it after `mon.c`'s assembly. Both are in `libc.a` too, as
  upstream's `mon.o` is, for `f77 -p`, which links with `libc.a`.
  `mcrt0.o` is `crt0.s` built with `MCRT0` only: upstream joined `mon.o`
  to `mcrt0.o` with `ld -r`, which the 286's `ld` does not have.
  `crt0.o` has an `mcount` that does nothing, for a program that has a
  file compiled with `-p` but is not linked for profiling.

`tests/prof` has the system compile a program with `cc -p` and run it.
The test checks:

- what `prof` counts for the program's functions, one of them static,
  for the library's `abs`, and for the `getpid` stub;
- that the program's longest function had time;
- that the same object files linked without `-p` write no `mon.out`;
- that `-mm` is refused;
- `f77 -p`.
