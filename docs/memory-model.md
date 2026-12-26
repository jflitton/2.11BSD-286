# Memory model

This page explains how programs and the kernel use the 286's segments,
and why. It is background for reading the kernel or the compilers. The
clock counts are from Intel's *80286 and 80287 Programmer's Reference
Manual*, and [performance](performance.md) has the speeds measured on
the system.

## What the 286 charges for

These are the costs in protected mode, in clocks (100 ns each at 10
MHz):

| operation | clocks |
|-----------|--------|
| load a word from memory | 5 |
| load a segment register | 17 to 21 |
| near call and return | 18 |
| far call and return | 51 |
| `rep movsw` | 5, plus 4 a word |
| trap from user to kernel, and return | 78 + 55 |

Crossing a segment costs three to four times what staying inside one does.
The design below keeps data in one segment where it can, and spends
segment loads only where data is too big for that one segment.

## User programs

On the PDP-11 a process has a fixed text, data and stack. Here a process
is a list of segments in its own local descriptor table, and each
segment is at most 64K. A process is swapped as a whole
([processes](processes.md#swapping)). Processes running the same program
share its code segments. A program is built in one of three memory
models:

| model | code | data | pointer sizes | replaces |
|-------|------|------|---------------|----------|
| small | one segment | one segment, holding stack, data and heap | both 16 bits | PDP-11 separate I and D |
| medium | many segments | one segment | function 32, data 16 | PDP-11 overlays |
| large | many segments | many segments; one object at most 64K | both 32 bits | nothing; the PDP-11 has no such model |

These rules apply to the models:

- A program states its model in its Makefile. Small is the default,
  because every existing program works in it unchanged. The executable
  records the model, and the linker refuses to mix objects or libraries
  of different models.
- Moving a program to the large model is a deliberate change made after
  cleaning it up. Old C that passes a bare `0` for a pointer, keeps a
  pointer in an `int`, or calls an undeclared function that returns a
  pointer compiles without complaint in large model and then fails.
  `tools/lmlint.py` finds most of these.
- Objects over 64K are available through the `__huge` keyword in a
  large-model program built by Open Watcom, not as a model of their own.
- A system call gives a process extra data segments, so that a small-model
  program can keep one big buffer behind `__far` pointers without being
  converted (`segalloc(2)`, [processes](processes.md)).
- The C library is built once per model.

### The large model as it is built

Both compilers build the large model, each with its own libraries
([the compiler](toolchain.md#models)), and lay out a program the same
way:

- A program still has one segment for its own data, which also holds its
  stack. SS always names that segment, but DS does not. DS is a scratch
  register, loaded with the segment of whatever is being pointed at, and
  a function need not preserve it. The compiler reaches a program's
  variables through SS, and so does the library's assembly code
  (`-DFARDATA`, `crt/DEFS.inc`). A signal handler is entered with DS set
  to SS again.
- The cross compiler gives an object of more than 32K a segment of its
  own. The other objects are in the program's own data, which is limited
  to 64K as in the other models. The system's own compiler keeps all
  objects in the program's own data.
- `malloc` takes its memory from `segalloc`, a segment at a time, and
  grows each segment to 64K before it asks for another
  (`libc/i286/gen/lmalloc.c`). `sbrk` still moves the end of the
  program's own data segment.
- `NULL` is `0L`, so that it is four bytes when it is passed to a
  function with no prototype in scope. A bare `0` there is two bytes,
  and the function reads a pointer whose selector is whatever was next
  on the stack. This is the most common way old C fails in this model.
- `__huge` pointers step from one segment to the next, through the
  helper routines in `crt/pia.s` ([the ABI](abi.md)). Only the cross
  compiler has them. With the system's own compiler, use `SEGADDR`
  (`<segment.h>`) to get the address of a byte in a block of more than
  64K that `segalloc` returned.

## The kernel

The kernel is a medium-model program, with far code and near data. Its
many code segments replace the PDP-11 kernel's overlays. It has one 64K
data segment, so a pointer still fits in an `int`, and the
machine-independent C compiles largely as it stands. A kernel with far
data everywhere was rejected, because every pointer and every table of
pointers would double in size, and all of that C would need auditing.

What is too big for the kernel's data segment gets segments of its own,
which the kernel reaches through based or far pointers. These are the
buffer cache's data, user memory, the terminals' character blocks, the
quotas, each inode's three times, and any table grown past its PDP-11
size. The PDP-11 kernel already treats buffers this way, through `mapin`
and `mapseg5`, the quotas through `QUOTAMAP`, and the inodes' times
with its `EXTERNALITIMES` option, so the shared code already had places
for it.

The network code keeps a data segment of its own. On the PDP-11 the
network code runs in supervisor mode in a separate address space, and
the kernel and network code call each other through `KScall` and
`SKcall`. On the 286 each of those calls becomes a far call that
switches the data segment. The network code runs on the kernel's stacks,
and reaches the kernel's data through SS ([the network](network.md)).

### The user area and kernel stack

Each process has a kernel stack and a user area, `u`, which holds what
the kernel does not need while the process is swapped out. The PDP-11
remaps a page so that `u` and the kernel stack of the running process
are always at one address. The 286 cannot remap part of a segment, and
the compiler needs the stack inside the data segment so that the address
of a local variable is an ordinary pointer.

Two ways to give each process its own `u` were rejected:

- `u` could be a fixed global, copied out and in at every switch.
  Copying the 878-byte `struct user` and a few hundred bytes of stack
  both ways takes about 5,800 clocks, 0.6 ms, per switch. That is too
  much for this system, whose expected load is telnet sessions. There
  `telnetd` and the user's program trade the processor for every chunk
  of input or output.
- `u` could have a segment of its own. That adds a segment load at about
  380 places on the most-used structure in the kernel, and turns every
  `&u.u_x` passed to a function into a bug (the compiler flagged 24). It
  also still leaves the stack to copy.

The kernel uses slots instead. A slot is a piece of the kernel's data
segment that holds one process's user area and kernel stack, and there
are only a few of them. `u` is `*uptr`, and `uptr` is a near pointer to
the running process's slot. Switching between processes in different
slots changes `uptr` and the stack pointer and copies nothing.
[Processes](processes.md#slots-the-user-structure-and-kernel-stack)
describes the slots as built.

Slots compete with the process, inode and file tables for the 64K data
segment. Each active telnet user keeps two processes busy, so the number
of slots should be about twice the number of users working at once.

## Assembly

The machine-dependent layer is written in assembly, as it is on the
PDP-11. That layer is the traps, the system call entry, the context
switch, and the copies between kernel and user.

Machine-independent code is rewritten in assembly only where a profile
shows the need, because upstream's patches are diffs to the C, and a
file rewritten in assembly stops receiving them. The C version is kept
as the reference. [Performance](performance.md#what-was-done-and-why)
lists the rewrites done so far.
