# Calling convention and kernel interface

Decided in November 2026. Tests cover the calling convention and the
helper routines: `tests/crt` in real mode with near calls, and `tests/pm`
in protected mode with far calls. The system call entry and the user
address type are used in the kernel itself, and `tests/kernel` tests
them there. [Processes](processes.md) describes them as they are built.

## C calling convention

The kernel and programs use one convention. A single pragma in
`tools/cc286.h` sets it, and `tools/cc286` applies it to every
compilation.

| | |
|---|---|
| arguments | on the stack, pushed right to left; the caller removes them |
| names | get a leading underscore: `main` becomes `_main` (the compiler treats `main` specially, so the pragma file also names it explicitly) |
| `char`, `int`, near pointer result | AX |
| `long`, far pointer result | DX:AX |
| `float`, `double` result | top of the 287 stack |
| structure argument | on the stack, whole, padded to a word |
| structure result | 1, 2 or 4 bytes: in AL, AX or DX:AX; any other size: the caller passes the address of a buffer in SI, and that call does not preserve SI |
| preserved by the callee | SI, DI, BP, DS |
| free for the callee | AX, BX, CX, DX, ES |
| calls | near in small model, far in medium and large |

Why this convention:

- The tree's old-style C code calls functions with more or fewer
  arguments than they declare, and its `stdarg.h` and `varargs.h` step
  through the arguments in memory. Both habits need every argument on the
  stack, and the caller to remove them.
- Open Watcom's own `cdecl` returns a `double` through a static buffer,
  which a signal handler that uses floating point would overwrite. The 287
  is required here, so results go on its stack.
- Open Watcom's register convention made kernel code 5.6% smaller but
  breaks the two habits above. It remains available for individual kernel
  functions that are declared with prototypes, once a profile shows which
  ones.

A plain `char` is signed (`-j`). Open Watcom's own default is unsigned,
but the tree stores small negative numbers in `char` variables. With the
default, the kernel compiled without complaint, and an `open` of a device
that did not exist returned a file descriptor.

The compiler is strict in two known ways. It rejects:

- a call whose arguments differ in number or type from an old-style
  definition anywhere in the same file, before or after the call;
- an old-style definition that differs from a prototype, even if only in
  a `const`.

These cases are fixed in the source. For user space,
[the C library and programs](userland.md) says how.

## Helper routines

Compiled code calls these routines. The system supplies its own instead
of using Open Watcom's library:

| routine | does |
|---------|------|
| `__I4M`, `__U4M` | 32-bit multiply |
| `__I4D`, `__U4D` | 32-bit divide and remainder |
| `__CHP` | round the top of the 287 stack toward zero, for conversion to an integer |
| `__PIA`, `__PIS`, `__PTS`, `__PTC` | add to and subtract from a `__huge` pointer; subtract and compare two `__huge` pointers |

These are the only helper routines that the tree's compiled files refer
to. They are in `usr/src/lib/libc/i286/crt`, beside the PDP-11's `lmul.s`
and `ldiv.s` in `lib/libc/pdp/crt`. Assembled with `-DFAR`, they use a far
return, for the medium and large models. The four `__huge` routines
(`pia.s`) are only in the large model's library. They take a pointer in
DX:AX, and the amount to add or the second pointer in CX:BX. A carry out
of the offset adds 8 to the selector, which selects the next slot in the
process's table ([processes](processes.md)).

The compiler turns a tail call (a call that is the last thing a function
does) into a jump. In that case, assembly code that looks at the return
address to its caller finds the caller's caller instead.

## System calls

A program enters the kernel with a software interrupt, `INT 30h`. The call
number is in AX, and the arguments are in BX, CX, DX, SI, DI and BP. A
pointer argument is always passed as an offset and a selector. The result
comes back in AX or DX:AX with the carry flag clear. On an error, AX holds
the error number and the carry flag is set. [Processes](processes.md) has
the details.

At first the arguments were left on the program's stack for the kernel to
copy in, as 2.11BSD does on the PDP-11. Registers fit better here. The
arguments are already in the frame the kernel saves, so there are six
words to move and nothing to fetch from the process. The kernel also no
longer needs to know a program's memory model to find the arguments or to
widen a 16-bit pointer.

The alternative to the interrupt was a 286 call gate. A call gate can copy
arguments to the kernel stack itself, but with the arguments in registers
that gains nothing. An interrupt frame is also simpler for signals and
restarted calls.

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

The kernel's own pointers are 16 bits. A large-model program's pointers
are 32 bits: a selector and an offset. The PDP-11 code uses one type,
`caddr_t`, for both kinds of address. Here an address in user memory has a
type of its own, `uaddr_t`, 32 bits wide. It is used everywhere such an
address is passed: system call argument structures, `copyin` and
`copyout` and their relatives, `struct uio` and `struct iovec`, and the
pathname argument to `namei`.

A small- or medium-model program's data pointers are 16 bits. Its system
call stubs pass each such pointer together with the data segment's
selector, so the kernel sees only one form.

`uaddr_t` is a far pointer, not an integer. So the compiler keeps the
selector and the offset separate, adds only to the offset, and converts a
kernel address to a `uaddr_t` on assignment. The kernel does not
dereference a `uaddr_t`; `copyin` and `copyout` do, with the process's
privilege.

The type was used from the start. The kernel has 93 system call argument
structures and about 144 calls to the copy routines. Introducing the type
later would have meant changing each of them twice.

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
- The compiler warns when a far pointer is implicitly converted to a near
  one, and the kernel's Makefile makes that warning an error. The
  compiler gives no warning for a cast, and the tree is full of
  `(caddr_t)` casts that were harmless when every pointer was 16 bits.
  Nor does it check a far argument to a function with no prototype.
  `tools/farlint.py` looks for both problems by pattern matching. In the
  network code, whose data segment is not the stack segment, the address
  of a local variable is itself far. `tools/netcheck.py` keeps count of
  the places that convert such an address to near
  ([the network](network.md)).
- A based pointer is not checked at all. The terminals' character blocks
  are in a segment of their own. A pointer to one is `CLSPACE`: 16 bits
  that are an offset in that segment (`machine/machparam.h`). If such a
  pointer is assigned to an ordinary pointer, which is also 16 bits, the
  compiler gives no warning, and the result points into the kernel's
  data. Such pointers are confined to `sys/tty_subr.c` and three loops in
  `sys/tty.c`, as the PDP-11's `UCB_CLIST` confined them. An array inside
  the object that such a pointer points at is far, not based, and needs a
  cast back.
- `sizeof` a pointer is no longer `sizeof (int)`. One system call copied
  out `sizeof (uap->status)` bytes, and so wrote four bytes over a
  two-byte variable in the process.

Two more problems are specific to this compiler:

- It has no common storage. A variable declared in a header without
  `extern` is defined in every file that includes the header. The linker
  keeps the first definition and warns, and the first may have no initial
  value while a later one has it. The kernel's headers now say `extern`,
  the variables are defined once (most in `sys/sys/init_main.c`), and the
  Makefile makes the linker's warning an error. User space has far more
  such headers, so common storage is added there instead: as each file is
  compiled, `tools/commonize.py` makes each variable that has no initial
  value an OMF communal ([the C library and programs](userland.md)).
- A null near pointer converted to far is a null far pointer, not offset
  0 of the data segment. So the address of an object at offset 0 of a
  program's data segment cannot be passed to the kernel. A program's
  start-up code therefore keeps the first bytes of that segment unused
  ([processes](processes.md)).
