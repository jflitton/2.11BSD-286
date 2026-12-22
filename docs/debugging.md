# Debugging

This page explains how to find out why a program or the kernel failed. It
covers tracing system calls, the debugger `adb`, and the crash dumps that
the kernel leaves when it panics. The last section explains how to find
out where a program spends its time.

## Following a program

The kernel can print what programs ask it to do. Set the variable
`sctrace` in the kernel file with
`tools/kpatch.py obj/nPC/unix sctrace=1`, and boot that kernel. It then
prints on the console each system call that fails, each call that this
kernel does not have, each program executed, each exit and each fault,
in the form `login[7]: call 149: error 22`. If you set `sctrace` to 2,
the kernel prints every call.

The Bourne shell faults on purpose. As in the Seventh Edition, the shell
catches the segmentation violation it gets when it runs past its break
(the end of its data), moves the break up and carries on
(`bin/sh/fault.c`). So each shell shows a fault or two, such as
`sh[2]: trap 13 at F:12D`. These faults are also among the last
exceptions that the test harness lists when a test fails.

## adb

`adb` is 2.11BSD's debugger, with its PDP-11 parts rewritten for the 286:

- The disassembler (`opset.c`) prints the 286's and the 287's
  instructions in `as`'s syntax, which is NASM's.
- `adb` reads a process's registers from the trap frame at the top of the
  process's user structure (`machine/frame.h`). `$f` prints the 287's
  registers.
- A breakpoint is an INT 3 in place of an instruction's first byte.
- `$c` prints the calls on the stack. It follows the stack by BP, the
  frame pointer that every function compiled by the system's compiler
  keeps, with far returns in the medium and large models. It follows the
  cross compiler's frames too, whose functions may save SI and DI before
  BP, and whose static functions are called near and have no symbols.
  `adb` finds a frame by the address a call returns to, which it
  recognises by the instruction before that address. When the code of the
  frame's function does not show how many words it saved, the code of the
  function the call went to does.
- The maps of a program, a core file and the kernel are maps of segments.

Overlays, and `$a`, the ALGOL 68 backtrace, went with the PDP-11.

You write an address as a far pointer, with the selector in the high word
and the offset in the low word. An address whose selector is 0 is in its
command's default segment, which is the code segment for `?` and the data
segment for `/`. So in a small-model program a 16-bit address means
what it did on the PDP-11 with separate I and D space. A symbol's value
includes its segment.

`adb` reads and prints numbers in hexadecimal, where upstream's `adb`
used octal. `$o` and `$d` make input octal or decimal, and `$x` makes it
hexadecimal again. `P` prints a far pointer as a symbol.

`*` gives the word at an address, and keeps that address's segment when
it is not the default one, since a near pointer stored in the network's
data segment points into that segment ([the network](network.md)). So
`*_ifnet$<ifnet` prints the first interface. A selector's low two bits,
its privilege level, do not change its segment. The kernel marks the
network's functions among the callouts with a privilege level of one
(`SUPERFUN`).

A core file holds the user structure, the process's segment table, and
each of the process's own segments (`core(5)`). The kernel names the file
`prog.core`, as upstream's kernel does. Upstream's `adb` still looks
for `core`, and so does this port's `adb`, so give the core file's name,
as in `adb prog prog.core`.

`adb -k /unix /dev/kmem` reads the running kernel, whose segment N is at
N × 64K in `/dev/kmem`. The scripts in `/usr/share/adb` print the
kernel's structures as the 286 compiler lays them out:

| Command | Prints |
|---|---|
| `*_uptr$<u` | the running process's user structure |
| `_proc$<proc` | the first slot of the process table |
| `$<callout` | the clock's callouts |
| `*_mfreelist$<mbuf.nxt` | the free mbufs |

In the kernel, `$c` follows a stack from the frame you give it.
`*(_uslot+118)$c` prints the swapper's stack, from the BP in the
swapper's `u_rsave`, because the first slot of user structures belongs to
the swapper alone (`machine/machdep.c`). `adb -k` reads a crash dump as
well, and in a dump `$c` starts where the dump was taken
([crash dumps](#crash-dumps)). `#` before anything but a hexadecimal
digit is logical negation, as in 4.3BSD's `adb`. The `callout.next`
script uses `#` to end its list.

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
directory. Then it adds one to that number. `savecore` also writes in
`/usr/adm/shutdownlog` when the system started again and which panic it
started after. (`etc`'s Makefile installs `shutdownlog`, as upstream's
does.) Finally, `savecore` clears the time in the dump, so that the next
start does not save the dump again.

A dump is as big as memory, including the hole from 640K to 1M, which
makes 4.4 MB on a machine with 4 MB. If there is a number in the file
`minfree` in `/etc/crash`, `savecore` saves nothing when the file system
has fewer kilobytes free than that number.

`savecore` finds what it reads in the dump (the time, the panic message
and the kernel version) through the kernel's segments, whose locations
are in the global descriptor table saved in the dump. `savecore` takes
the dump's length from the dump's header (`machine/seg.h`).

To look at a saved dump, run `adb` on the two files and type these
commands:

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
`mon.out`, which holds the counts and the clock's record of where the
program was at each tick. From that file and the program's symbols,
`prof` reports how much of the time each function took, how many times
the function was called, and how long a call took:

```sh
cc -p -O -o prog prog.c
./prog
prof prog
```

Profiling works as it does in 2.11BSD, with these differences for the
286:

- Only small-model programs can be profiled. The kernel's record of where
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
- `mon.c` is upstream's, but `mcount` is in a file of its own, where
  upstream put it after `mon.c`'s assembly. Both are in `libc.a` too, as
  upstream's `mon.o` is, for `f77 -p`, which links with `libc.a`.
- `mcrt0.o` is `crt0.s` built with only `MCRT0` defined. Upstream joined
  `mon.o` to `mcrt0.o` with `ld -r`, which the 286's `ld` does not have.
- `crt0.o` has an `mcount` that does nothing, for a program that has a
  file compiled with `-p` but is not linked for profiling.

`tests/prof` has the system compile a program with `cc -p` and run it.
The test checks that `prof` counts the right calls for the program's
functions, one of them static, for the library's `abs`, and for the
`getpid` stub, and that the program's longest function had time. It also
checks that the same object files linked without `-p` write no `mon.out`,
that `-mm` is refused, and that `f77 -p` works.
