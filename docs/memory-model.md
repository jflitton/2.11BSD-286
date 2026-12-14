# Memory model

For anyone reading the kernel or the compilers: how programs and the
kernel use the 286's segments, and why. The clock counts are from
Intel's *80286 and 80287 Programmer's Reference Manual*;
[performance](performance.md) has what the system measures.

## What the 286 charges for

Costs in protected mode, in clocks (100 ns each at 10 MHz):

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

A process is a list of segments in its own local descriptor table, not the
PDP-11's fixed text, data and stack. Each segment is at most 64K. A process
is swapped as a whole ([processes](processes.md#swapping)). Code segments
are shared between processes running the same program.

| model | code | data | pointer sizes | replaces |
|-------|------|------|---------------|----------|
| small | one segment | one segment, holding stack, data and heap | both 16 bits | PDP-11 separate I and D |
| medium | many segments | one segment | function 32, data 16 | PDP-11 overlays |
| large | many segments | many segments; one object at most 64K | both 32 bits | nothing: this is the new capability |

Rules:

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
- libc is built once per model.

### The large model as it is built

Both compilers build the large model, each with its own libraries
([the compiler](toolchain.md#models)), and lay out a program the same
way:

- **The program's own data is one segment still**, the one that holds
  its stack, and SS always names that segment. DS does not always: DS is
  a scratch register, loaded with the segment of whatever is being
  pointed at, and a function need not preserve it. The compiler reaches
  a program's variables through SS, and so does the library's assembly
  code (`-DFARDATA`, `crt/DEFS.inc`). A signal handler is entered with
  DS set to SS again.
- **An object of more than 32K has a segment of its own**, which the
  cross compiler gives it. The other objects are in the program's own
  data, which is limited to 64K as in the other models. The system's
  own compiler keeps all objects in the program's own data.
- **`malloc` takes its memory from `segalloc`**, a segment at a time, and
  grows each segment to 64K before it asks for another
  (`libc/i286/gen/lmalloc.c`). `sbrk` still moves the end of the
  program's own data segment.
- **`NULL` is `0L`**, so that it is four bytes when it is passed to a
  function with no prototype in scope. A bare `0` there is two bytes,
  and the function reads a pointer whose selector is whatever was next
  on the stack. This is the most common way old C fails in this model.
- **`__huge` pointers** step from one segment to the next, through the
  helper routines in `crt/pia.s` ([the ABI](abi.md)). Only the cross
  compiler has them. With the system's own compiler, `SEGADDR`
  (`<segment.h>`) gives the address of a byte in a piece of more than
  64K that `segalloc` gave.

## The kernel

Far code, near data: many code segments, which replace the PDP-11 kernel's
overlays, and one 64K data segment, so that a pointer still fits in an
`int` and the machine-independent C compiles largely as it stands. A
kernel with far data everywhere was rejected: every pointer and table would
double in size, and all of that C would need auditing.

Things too big for the kernel's data segment get segments of their own and
are reached through based or far pointers: the buffer cache's data, user
memory, the terminals' character blocks, the quotas, and any table grown
past its PDP-11 size. The PDP-11 kernel already
treats buffers this way, through `mapin` and `mapseg5`, and the quotas
through `QUOTAMAP`, so this follows the code's existing shape.

Networking keeps a data segment of its own. On the PDP-11 the network code
runs in supervisor mode in a separate address space, and the kernel and
network code call each other through `KScall` and `SKcall`. On the 286
each of those calls becomes a far call that switches the data segment, and
the network runs on the kernel's stacks, reaching the kernel's data
through SS ([the network](network.md)).

### The user area and kernel stack

The PDP-11 remaps a page so that `u` and the kernel stack of the running
process are always at one address. The 286 cannot remap part of a segment,
and the compiler needs the stack inside the data segment so that the
address of a local variable is an ordinary pointer.

Two ways to give each process its own `u` were rejected:

- **A fixed global, copied out and in at every switch.** Copying the
  878-byte `struct user` and a few hundred bytes of stack both ways is
  about 5,800 clocks, 0.6 ms, per switch. That is too much for this
  system: the expected load is telnet sessions, where `telnetd` and the
  user's program trade the processor for every chunk of input or output.
- **A segment of its own.** Putting `u` in its own segment adds a
  segment load at about 380 places on the most-used structure in the
  kernel, turns every `&u.u_x` passed to a function into a bug (the
  compiler flagged 24), and still leaves the stack to copy.

The design is **slots**: `u` is `*uptr`, a near pointer into one of a
few slots in the kernel's data segment, each holding one process's user
area and kernel stack. Switching between processes in different slots
changes `uptr` and the stack pointer and copies nothing.
[Processes](processes.md#slots-the-user-structure-and-kernel-stack)
describes the slots as built.

Slots compete with the process, inode and file tables for the 64K. Each
active telnet user keeps two processes busy, so the number of slots should
be about twice the number of users working at once.

## Assembly

The machine-dependent layer is assembly, as it is on the PDP-11: traps,
system call entry, context switch, and copies between kernel and user.

Machine-independent code goes to assembly only where a profile shows the
need, with its C version kept as the reference, because a file rewritten
in assembly stops receiving upstream's patches, which are diffs to the C.
[Performance](performance.md#what-was-done-and-why) lists the
rewrites done so far.
