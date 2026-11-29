# Calling convention and kernel interface

Tests cover the calling convention and the helper routines: `tests/crt`
in real mode with near calls, and `tests/pm` in protected mode with far
calls. The system call entry and the user address type are used in the
kernel itself, and `tests/kernel` tests them there. [Processes](processes.md)
describes them as they are built.

## C calling convention

The kernel and programs use one convention, and both compilers follow
it. The system's own compiler generates it (`usr/src/lib/ccom/i286`).
For Open Watcom, a pragma in `tools/cc286.h` sets it, and `tools/cc286`
applies it to every compilation.

| | |
|---|---|
| arguments | on the stack, pushed right to left; the caller removes them |
| names | get a leading underscore: `main` becomes `_main` |
| `char`, `int`, near pointer result | AX |
| `long`, far pointer result | DX:AX |
| `float`, `double` result | top of the 287 stack |
| structure argument | on the stack, whole, padded to a word |
| structure result | 1, 2 or 4 bytes: in AL, AX or DX:AX; any other size: the caller passes the address of a buffer in SI, and that call does not preserve SI |
| preserved by the callee | SI, DI, BP; DS too, except in the large model |
| free for the callee | AX, BX, CX, DX, ES; DS too in the large model |
| calls | near in small model, far in medium and large |

Why this convention:

- The tree's old-style C code calls functions with more or fewer
  arguments than they declare, and its `stdarg.h` and `varargs.h` step
  through the arguments in memory. Both habits need every argument on the
  stack, and the caller to remove them.
- Open Watcom's own `cdecl` returns a `double` through a static buffer,
  which a signal handler that uses floating point would overwrite. The 287
  is required here, so results go on its stack.

A plain `char` is signed, because the tree stores small negative numbers
in `char` variables. Open Watcom's default is unsigned, so `tools/cc286`
gives it `-j`.

## Helper routines

Compiled code calls these routines. The system supplies its own instead
of using Open Watcom's library:

| routine | does |
|---------|------|
| `__I4M`, `__U4M` | 32-bit multiply |
| `__I4D`, `__U4D` | 32-bit divide and remainder |
| `__CHP` | round the top of the 287 stack toward zero, for conversion to an integer |
| `__PIA`, `__PIS`, `__PTS`, `__PTC` | add to and subtract from a `__huge` pointer; subtract and compare two `__huge` pointers |

These are the only helper routines that either compiler's output refers
to. They are in `usr/src/lib/libc/i286/crt`, built once per model. The
four `__huge` routines (`pia.s`) are only in the large model's library,
and only Open Watcom calls them.

Open Watcom turns a tail call (a call that is the last thing a function
does) into a jump. In that case, assembly code that looks at the return
address to its caller finds the caller's caller instead.

## System calls

A program enters the kernel with a software interrupt, `INT 30h`. The call
number is in AX, and the arguments are in BX, CX, DX, SI, DI and BP; a
call with more than six words of arguments passes the far address of all
of them instead. A pointer argument is always passed as an offset and a
selector. The result comes back in AX or DX:AX with the carry flag clear.
On an error, AX holds the error number and the carry flag is set.
`usr/src/lib/libc/i286/sys/mkstubs.c` writes the C library's side, and
[processes](processes.md) has the kernel's.

Registers replace the PDP-11's arguments on the program's stack. The
arguments arrive in the frame the kernel saves, so nothing is fetched from
the process, and the kernel need not know a program's memory model to find
them or to widen a 16-bit pointer. A 286 call gate was rejected: copying
arguments to the kernel stack gains nothing when they are in registers,
and an interrupt frame is simpler for signals and restarted calls.

## What is kept from the PDP-11 system, and what is not

These are kept, because code outside the machine-dependent layer depends
on them:

- The system calls themselves: their numbers and their behaviour. All of
  the user-level source is written for them.
- The names and meanings of the routines and headers that the shared
  kernel code calls and includes: `copyin`, `copyout`, `spl`,
  `machine/seg.h` and the rest. Keeping them keeps the shared code close
  to upstream, whose patches are diffs against that code.
- A symbol table that `nlist` can read.

Not kept: anything that the PDP-11 system decided because of the PDP-11's
hardware. These are all decided for the 286: argument passing, the layout
of a process's memory, the units memory is counted in, the clock rate, the
executable format, and how the kernel reaches memory outside its data
segment. Where shared code assumes the PDP-11's design, that code is
changed.

## User addresses in the kernel

The kernel's own pointers are 16 bits. An address in a process is 32: a
selector and an offset. The PDP-11 code uses one type, `caddr_t`, for both
kinds of address. Here an address in user memory is a far pointer,
`char __far *`, which `machine/seg.h` names `uaddr_t`. It is used
everywhere such an address is passed: system call argument structures,
`copyin` and `copyout` and their relatives, `struct uio` and
`struct iovec`, and the pathname argument to `namei`.

A small- or medium-model program's data pointers are 16 bits. Its system
call stubs pass each such pointer together with the data segment's
selector, so the kernel sees only one form.

The kernel does not dereference a user address; `copyin` and `copyout`
do, with the process's privilege.

## Far pointers in the kernel, and what the compiler does not check

The kernel is compiled with near data pointers, and far pointers are the
exception. They are used for an address in a process, for a buffer's data
(`mapin(bp)` is a far pointer kept in the buffer's header; nothing is
mapped), and for a table that was moved out of the kernel's data segment.
Old-style C gives the compiler little information to check such a mix of
pointers, and four things turned out to matter.

- A function that takes a far pointer must be declared with a prototype
  wherever it is called. Without one, the caller pushes a near pointer as
  two bytes where the function expects four. The copy routines and
  `bcopy`, `bzero` and `bcmp` take far pointers, so that one routine
  serves memory both inside and outside the data segment. They are
  declared in `machine/seg.h`, which `param.h` includes for every file.
- Both compilers warn when a far pointer is implicitly converted to a
  near one. The kernel's Makefile makes that warning an error with
  `TOOLS=cross`; with the system's own compiler it is only printed.
  Neither warns for a cast, and the tree is full of `(caddr_t)` casts
  that were harmless when every pointer was 16 bits. Nor is a far
  argument to a function with no prototype checked. `tools/farlint.py`
  looks for both problems by pattern matching. In the network code,
  whose data segment is not the stack segment, the address of a local
  variable is itself far. `tools/netcheck.py` keeps count of the places
  that convert such an address to near ([the network](network.md)).
- A based pointer is not checked at all. The terminals' character blocks
  are in a segment of their own. A pointer to one is `CLSPACE`: 16 bits
  that are an offset in that segment (`machine/machparam.h`). If such a
  pointer is assigned to an ordinary pointer, the compiler gives no
  warning, and the result points into the kernel's data. An array inside
  the object that such a pointer points at is far, not based, and needs a
  cast back (`sys/tty_subr.c`).
- `sizeof` a pointer is no longer `sizeof (int)`. One system call copied
  out `sizeof (uap->status)` bytes, and so wrote four bytes over a
  two-byte variable in the process.
