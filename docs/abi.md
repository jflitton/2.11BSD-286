# Calling convention and kernel interface

This page describes the calling convention that both compilers follow,
and the helper routines that compiled code calls. It also explains what
to watch for with far pointers in the kernel. You need it if you write
assembly that C calls, or change the kernel's C. `tests/crt` (real mode,
near calls) and `tests/pm` (protected mode, far calls) test the
convention and the routines.

## C calling convention

The kernel and programs use one convention, and both compilers follow
it. The system's own compiler generates code to this convention
(`usr/src/lib/ccom/i286`). For Open Watcom, a pragma in `tools/cc286.h`
sets the convention, and `tools/cc286` applies the pragma to every
compilation.

| | |
|---|---|
| arguments | on the stack, pushed right to left; the caller removes them |
| names | get a leading underscore: `main` becomes `_main` |
| `char`, `int`, near pointer result | AX |
| `long`, far pointer result | DX:AX |
| `float`, `double` result | top of the 287 stack |
| structure argument | on the stack, whole, padded to a word |
| structure result | in AL, AX or DX:AX if it is 1, 2 or 4 bytes; for any other size the caller passes the address of a buffer in SI, and that call does not preserve SI |
| preserved by the callee | SI, DI, BP; DS too, except in the large model |
| free for the callee | AX, BX, CX, DX, ES; DS too in the large model |
| calls | near in small model, far in medium and large |

There are two reasons for this convention:

- The tree's old-style C code calls functions with more or fewer
  arguments than they declare, and its `stdarg.h` and `varargs.h` step
  through the arguments in memory. Both work only if every argument is
  on the stack and the caller removes them.
- Open Watcom's own `cdecl` returns a `double` through a static buffer,
  which a signal handler that uses floating point would overwrite. In
  this convention the result goes on the 287's stack instead, and the
  kernel emulates that stack on a machine without a 287
  ([processes](processes.md#the-287)).

A plain `char` is signed, because the tree stores small negative numbers
in `char` variables. Open Watcom makes a plain `char` unsigned by
default, so `tools/cc286` passes it `-j`, which makes `char` signed.

## Helper routines

Compiled code calls the helper routines below. The system has its own
versions of them, and does not use Open Watcom's library:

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

A program enters the kernel with `INT 30h`, with its arguments in
registers ([processes](processes.md#system-calls) has the details). On
the PDP-11 the arguments are on the program's stack. In registers, they
arrive in the frame the kernel saves, so nothing is fetched from the
process, and the kernel need not know a program's memory model to find
them or to widen a 16-bit pointer.

The 286 also has call gates, which can copy arguments to the kernel
stack. They were rejected, because that copy gains nothing when the
arguments are in registers, and because an interrupt frame is simpler
for signals and restarted calls.

## What is kept from the PDP-11 system, and what is not

The port keeps these parts of the PDP-11 system, because code outside
the machine-dependent layer depends on them:

- The system calls keep their numbers and their behaviour. All of the
  user-level source is written for them.
- The names and meanings of the routines and headers that the shared
  kernel code calls and includes: `copyin`, `copyout`, `spl`,
  `machine/seg.h` and the rest. Keeping them keeps the shared code close
  to upstream, whose patches are diffs against that code.
- An executable has a symbol table that `nlist` can read.

The port keeps nothing that was decided because of the PDP-11's
hardware. Argument passing, the layout of a process's memory, the units
memory is counted in, the clock rate, the executable format, and how the
kernel reaches memory outside its data segment are all decided for the
286's hardware. Where shared code assumes the PDP-11's design, that code
is changed.

## Far pointers in the kernel, and what the compiler does not check

The kernel is compiled with near data pointers, which are 16-bit offsets
in its data segment. Far pointers, which also name a segment, are the
exception. The kernel uses one for:

- an address in a process (`uaddr_t`,
  [processes](processes.md#the-processs-memory-from-the-kernel));
- a buffer's data (`mapin(bp)` returns a far pointer kept in the
  buffer's header, and maps nothing);
- a table that was moved out of the kernel's data segment.

Old-style C gives the compiler little information to check such a mix of
pointers, and four things turned out to matter.

- A function that takes a far pointer must be declared with a prototype
  wherever it is called. Without one, the caller pushes a near pointer as
  two bytes where the function expects four. The copy routines and
  `bcopy`, `bzero` and `bcmp` take far pointers, so that one routine
  serves memory both inside and outside the data segment. They are
  declared in `machine/seg.h`, which `param.h` includes for every file.
- Both compilers warn when a far pointer is implicitly converted to a
  near one. With `TOOLS=cross` the kernel's Makefile makes that warning
  an error, but the system's own compiler only prints it. Neither
  compiler warns for a cast, and the tree is full of `(caddr_t)` casts
  that were harmless when every pointer was 16 bits. Neither compiler
  checks a far argument to a function with no prototype.
  `tools/farlint.py` looks for both problems by pattern matching. In the
  network code, whose data segment is not the stack segment, the address
  of a local variable is itself far. `tools/netcheck.py` keeps count of
  the places that convert such an address to near ([the
  network](network.md)).
- The compilers do not check a based pointer, which is a 16-bit offset
  in a segment named by its type. The terminals' character blocks are in
  a segment of their own, and a pointer to a character block is a based
  pointer, declared `CLSPACE` (`machine/machparam.h`). If such a pointer
  is assigned to an ordinary pointer, the compiler gives no warning, and
  the result points into the kernel's data. An array inside the object
  that such a pointer points at is far, not based, and needs a cast back
  (`sys/tty_subr.c`).
- `sizeof` a far pointer is four, so it no longer equals `sizeof (int)`.
  One system call copied out `sizeof (uap->status)` bytes, and so wrote
  four bytes over a two-byte variable in the process.
