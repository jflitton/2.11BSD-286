# The compiler, the assembler and the linker

This page describes the system's own C compiler, assembler and linker,
where they come from, and how they differ from the cross compiler. Read
it if you want to use the compilers or to change them.

The system has its own C compiler and the tools that go with it: `cc`,
`/lib/cpp`, the compiler's passes, `as`, `ld`, `ar`, `ranlib`, `nm`,
`size`, `strip` and `lorder`, plus `/usr/include` and the libraries.
Programs are compiled on the system as on any UNIX:

```sh
cc -O -o prog prog.c sub.c -lm      # small model
cc -mm -o big big.c                 # medium model: far code
cc -ml -o bigger bigger.c           # large model: far data as well
cc -p -o prog prog.c; ./prog; prof prog  # where prog's time went
```

The same tools, compiled to run on the host, build the system. (The host
is the machine the build runs on, such as a Mac or a Linux PC.) They
build the programs (`tools/cc -ccom`), the kernel ([below](#the-kernel))
and the programs that load the kernel ([booting](boot.md)). With
`TOOLS=cross`, the cross compiler, Open Watcom, builds the system
instead ([building](building-and-testing.md)).

The tests can boot either build, `TOOLS=cross` or `TOOLS=native`
([tests](../tests/README.md#the-suites)). The `TOOLS=native` build is
made entirely by these tools, and it is the build the tests boot unless
told otherwise. A system built by one compiler can read the files that a
system built by the other writes ([where the two compilers
differ](#where-the-two-compilers-differ)).

The system can also build these tools from their own source
([below](#the-system-makes-its-own-compiler)).

## What runs what

`cc` is upstream's. (Upstream is 2.11BSD as it is distributed.) For each
file `cc` runs these programs:

| | | from |
|---|---|---|
| `/lib/cpp` | the preprocessor | upstream's (`lib/cpp`) |
| `/lib/c0` | the compiler's first pass: C to trees | upstream's (`lib/ccom`), with the changes for the 286 under `#ifdef i286` |
| `/lib/c1` | the compiler's second pass: trees to assembly | written for the 286 (`lib/ccom/i286`): upstream's tree reader and tree optimizer, with a code generator in place of the PDP-11's code tables |
| `/lib/c2` | the object code improver, run with `-O` | written for the 286 (`lib/c2/i286`), based on upstream's design |
| `/lib/c2l` | the same program, built for the large model: `cc` gives it any file with a function too large for `c2` | the same sources |
| `/bin/as` | the assembler | new (`bin/as/i286`) |
| `/bin/ld` | the linker | new (`bin/ld/i286`), based on upstream's design |

Upstream's assembler is written in PDP-11 assembly, and its linker is
built around overlays and PDP-11 relocation, so both were rewritten.
`ar`, `ranlib`, `nm`, `size`, `strip` and `lorder` are upstream's, with
changes where they read the object file format.

The compiler's two passes and `c2` are always compiled by this compiler,
whichever compiler builds the rest of the system, because they are
written for this compiler. `tests/ccom` has them compile a program on
the system, and compares their output with what they produced on the
host.

## Models

`cc` makes a small-model program unless it is given `-mm` or `-ml`
([memory models](memory-model.md)). `cc` passes the flag on to every
step:

- The first pass makes pointers to functions far.
- The second pass makes calls far, and is told the name of the segment
  for the file's code.
- The assembler records the model in the object file.
- The linker refuses to mix models.

A call to a function defined earlier in the same file is a near call,
with CS pushed first for the function's far return. A static function
whose address is never taken returns near instead, and removes that CS
from the stack (`ret 2`). That near return takes 11 clocks in protected
mode, where a far return takes 25.

Each model has its own start-up code and libraries:

| | small | medium | large |
|---|---|---|---|
| start-up | `/lib/crt0.o` | `/lib/m/crt0.o` | `/lib/l/crt0.o` |
| C library | `/lib/libc.a` | `/lib/m/libc.a` | `/lib/l/libc.a` |
| others (`-lNAME`) | `/usr/lib/libNAME.a` | `/usr/lib/m/libNAME.a` | `/usr/lib/l/libNAME.a` |

In the small and medium models a pointer to data is near unless it is
declared `__far`. A far pointer is how a program reaches the segments
that `segalloc` gives it. A far pointer to `void` can be assigned to and
from any other data pointer without a cast, as a near pointer to `void`
can. `segalloc` returns that type and `segfree` takes it, and `ve` is
written using it ([ve](../usr/src/local/ve/README.286)). A function may
be declared `__far` in the medium and large models, although every
function in those models is far anyway. `cc -mm` defines `__MEDIUM__`
for the preprocessor, as the cross compiler does, for code such as the C
library's `sigaction` that needs to know the size of a function pointer.

In the large model a pointer declared with `*` is far unless it is
declared `__near`, and the address of anything is far as well. The
first pass does this. The second pass then reaches the program's data
through SS, since the data segment is also the stack segment. In the
large model DS is not reserved for anything. It is loaded with the
segment of whatever is being pointed at, by the library's assembly code
as by any other code, and a function need not restore it ([the large
model as it is built](memory-model.md#the-large-model-as-it-is-built)).
So a variable is addressed as `[ss:_x]`, or as `[ss:bx+_x]` when it is
reached through BX, SI or DI, as an array is. A variable in the stack
frame is `[bp-4]` as always. A variable's address is made far with SS.

`cc -ml` defines `__LARGE__` for the preprocessor, which is how the
headers tell the model. It also defines `NULL` as `0L`, so that the
value is four bytes when it is passed to a function with no prototype.
For the assembler it defines both `FAR` and `FARDATA`, as the build does
for the library's assembly files.

`ld -mm` looks in the `m` directories for `-l` libraries, and `ld -ml`
looks in the `l` directories. The system has these libraries, each for
every model: `libc`, `libm`, `libtermcap`, `libcurses`, `libutil`,
`libdbm`, `libln`, `liby`, `libident`, `liberrlst`, `libmp`, `libvmf`
and the `libplot` libraries.

## Far variables, and pointers into a segment

In any model a static or external variable may be declared `__far`, with
`__far` written before its name, as in
`struct pseg __far pseg[NPROC * NSEG];`. Such a variable is not in the
program's data segment. The variable is in a segment that belongs to its
file, `FILE_FAR`, of class `FAR_DATA`. (In the small model that segment
is `FAR_DATA`, and every file shares it.) The linker combines these
segments with others as they fit ([object files](#object-files)).
Anything added to a far variable's address, such as an index or a
member's offset, is added to the near part. A far variable with no
initial value is defined in its file, and is not a common symbol.

Two more kinds of pointer are for the kernel. Both are near pointers,
like an ordinary one:

- `__ss` before a `*` makes a pointer into the segment in SS. That is
  the segment of the stack frame, in code where SS is not DS.
- `__based(NAME)` before a `*` makes a pointer into the segment `NAME`.
  Before a variable's name, `__based(NAME)` puts the variable in that
  segment. A file can use only one such segment.

To reach what either kind points at, the compiler makes the pointer far,
with SS or `NAME` as its segment, as for a far pointer. Taking the
address of what one of these pointers points at gives a pointer of the
same kind.

The option `-nd=NAME` of `tools/ncc`, which runs `c0 -S` and
`c1 -NNAME`, is for code whose DS is not SS, such as the kernel's
network code ([the network](network.md)). In such code:

- The data is in `NAME_DATA` and `NAME_BSS`, in the group `NAME_GROUP`,
  which is not the program's data segment. A variable with no initial
  value is defined there, not common.
- The address of anything in the stack frame is an `__ss` pointer.
- A structure is copied using the far addresses of both structures.
- Anything on the stack is reached through SS.
- A structure larger than two words cannot be returned, since the place
  for it could be in either segment.
- The compiler warns when an `__ss` pointer is converted to an ordinary
  pointer by a cast, an assignment or an argument, or is passed to a
  function with no prototype. The warning names the function it is in
  ("pointer into SS made near, in FUNC"). The generated code shows
  nothing of the conversion
  ([netcheck](network.md#what-the-compiler-does-not-see-netcheck)).

In the cross compiler the same features are `__far` on a variable,
`__based(__segname(...))`, and the options `-nd -zu`. The kernel's
headers write each one in the syntax of whichever compiler is compiling
them (`i286/machparam.h`).

## In-line functions

A function declared `__inline` is expanded in place of each call to
it. Its body is assembly and nothing else, one `asm()` per line:

```c
__inline u_short
htons(u_short x)
{
	asm("xchg al,ah");
}
```

The first argument is in AX, or in DX:AX if it is a long, because that
is where the second pass always keeps an expression's value. Any other
arguments are pushed as for a call, last first, and removed afterwards.
The body leaves its result where a function does, and may change the
same registers a function may, which are AX, BX, CX, DX, ES and the
flags. A line that begins with a name and a colon is a label, and any
other line is an instruction. `%%NAME` is a label local to that one
expansion, as in a NASM macro. A name that begins with `_` is a C name,
and the assembler is told about it like any other name the file uses.
The function itself is not compiled and has no address, so a header may
define it in every file that includes the header. A body is at most 510
characters, with at most eight labels. `c2` treats the body as it treats
the code around it. `c2` knows `jz` and the other names of the
conditional jumps, and treats `[ss:_x]` and `[_x]` as possibly the same
location.

The kernel's spl routines and byte swaps are written this way
(`i286/machparam.h`). For the cross compiler the same functions are
written with `#pragma aux`.

## The assembler

`as` reads NASM syntax, or as much of it as the compiler writes and the
C library's own assembly files use
([`as(1)`](../usr/src/bin/as/i286/as.1)). Those files were written for
NASM before the system had an assembler, and both NASM and `as` still
assemble them. That is how the assembler is tested. `tests/as` gives
both the same files and compares the output.

If a line holds a single word with no colon, and the assembler does not
know the word as an instruction, the assembler reports an error, where
NASM would take the word for a label. This is how an instruction missing
from the assembler's table is found.

The compiler leaves the choice of a short or a long jump to the
assembler, as the PDP-11 compiler does. The assembler starts with every
jump short and lengthens those that do not reach until none is left, so
the code is as short as it can be. The order of its symbol table is
computed in 16 bits whatever the size of `int` on the machine running
the assembler, so an object file is identical byte for byte wherever it
is assembled. Each boot block is one file, so `as -b` builds each boot
block, as NASM did.

## Object files

An object file uses the [executable format](executable-format.md), with
the magic number `A_OBJECT`. Three segments are always present, for the
text, the data and the bss. Any named segments come after them, and then
the relocation. [`a.out.h`](../usr/include/a.out.h) describes each part.
A named segment holds data that is not in the program's data segment,
such as a far variable. `nm` shows segment names as `s` and group names
as `g`. A library is an `ar` archive with a `ranlib` table of contents,
both in upstream's format.

## The linker

`ld` ([`ld(1)`](../usr/src/bin/ld/i286/ld.1)) reads its arguments
twice, as upstream's does. The first time it collects the symbols and
the sizes, and takes from each library the members that define symbols
still undefined. The second time it copies the text and the data and
relocates them.

In the medium and large models each file's text stays whole in one
segment, and files share a segment, in the order they are linked, until
the next would not fit. A near call or jump from one file to another
that has ended up in a different segment is an error, so the library's
system call stubs reach their common error path with a far jump.

A far call to a function that has ended up in the segment the call is in
does not need to load CS again. The assembler marks each far call
(`R_CALL`, [`a.out.h`](../usr/include/a.out.h)), and the linker makes
such a call `push cs` and a near call, with a DS prefix that does
nothing so that it stays five bytes. The function returns far as before.
The `push cs` and near call take 10 clocks in protected mode, where the
far call takes 26. The cross compiler's linker does the same. Over half
of the kernel's far calls are to the caller's own segment
([performance](performance.md#the-systems-own-compiler)).

A segment's selector follows from its number, so the linker fills in the
selectors and the program is loaded unchanged. With `-b` the linker
writes a flat image, which is what `/boot` is. A flat image is laid out
as a PDP-11 program without separate text and data, minus the header.

## Where the system is built

The same sources are also compiled to run on the host.
`make -C usr/src/lib/ccom/i286 host` builds `cpp`, `c0`, `c1`, `c2`,
`as` and `ld` in `obj/host/ccom`, and these commands use them:

| | |
|---|---|
| `tools/ncc` | compiles one file: runs `cpp` with what `cc` gives `/lib/cpp` on the system, then `c0`, `c1`, `c2` with `-O`, and `as` |
| `tools/cc -ccom` | works as `cc` does, with those in place of the cross compiler, `as` for assembly files, and `ld` |
| `tools/ar.py` | makes a library with its table of contents, as `ar` and `ranlib` do on the system |
| `make -C usr/src/lib/libc/i286` | builds the C library with these tools, in `obj/nlib` |
| `make -C usr/src` | builds the libraries and every program with these tools, using their Makefiles, in `obj/nbuild` (`tools/build`) |
| `make -C usr/src/sys/i286stand` | builds the boot blocks with `as -b`, and `/boot` with `tools/ncc` and `ld -b`, in `obj/nstand` |

The libraries and the compiler on the root file system are always the
ones the system's own tools built, whichever compiler built the
programs, because the cross compiler's object files are in a different
format. With `TOOLS=cross` the libraries' Makefiles build each library
twice: once with the system's own tools, for the root, and once from
the cross compiler's object files, for linking the cross compiler's
programs. That second copy is an archive, which `tools/cc` turns into a
library in its linker's format as it links.

The headers used to write the object files assume a 32-bit `long` and a
16-bit pointer. The host's copies of them are generated with the types
corrected (`obj/host/ccom/include`). The host has to store numbers low
byte first. On the host, `cpp` is given the tree's `usr/include` for the
system headers, a 32-bit type for `#if` arithmetic (a `long` on the
286), and buffers and tables as large as they are on the 286
(`lib/cpp/i286`), so that it writes what `/lib/cpp` writes. The
compiler evaluates constant expressions in the 286's 16 bits on any
machine, in its first pass (`fold`, `c01.c`) as in its second
(`Xconst`, `i286/c12.c`).

## The system makes its own compiler

The system builds all of itself ([building on the
286](building-on-the-286.md)). The compiler is built first, and it is
built twice. `make build` in `/usr/src` does this as 2.11BSD's does,
using upstream's Makefiles in `lib/ccom`, `lib/c2` and `lib/cpp`, which
build the 286 versions. `make build` builds and installs the C library
and the compiler, then builds both again with what was installed. That
second install keeps the first compiler as `/lib/oc0`, `oc1`, `oc2` and
`oc2l`. The two compilers are identical byte for byte.

`tests/ccom/self.sh` boots the system from a disk that holds, on a file
system of its own, the sources of the twelve programs above that are
written in C: `cc`, `cpp`, `c0`, `c1`, `c2`, `c2l`, `as`, `ld`, `ar`,
`ranlib`, `nm` and `size`. (`tests/ccom/self.sh` lists the files each
is built from.) The system compiles, assembles and links each one, and
each must be identical, byte for byte, to what `tools/cc -ccom` builds
from it on the host. Then the system installs the twelve programs in
place of the ones it booted with, and builds all twelve again with the
new ones. The second time, the compiler is the one the system built.

On the host the files also go through the system's own preprocessor,
built for the host, so the comparison covers the preprocessor's output
as well.

## The compiler on the system

`cc` and the programs it runs are on the system, with `ar`, `ranlib`,
`nm`, `size` and `lorder`, `/usr/include`, and the libraries for each
model. The sections above describe each one and where it comes from.
`cc`, `/lib/cpp`, `ar`, `ranlib`, `nm`, `size` and `lorder` are
upstream's. This is what they needed for the 286:

- `cc` has `-ms`, `-mm` and `-ml` to choose the model. `cc` tells the
  compiler passes, the assembler and the linker which model the program
  is, and takes the start-up code from `/lib`, `/lib/m` or `/lib/l`. It
  runs the assembler without the PDP-11's `-V` and `-u`.
- `/lib/cpp` defines `i286` where the PDP-11's defined `pdp11`, and
  keeps its macros in segments from `segalloc`, where upstream's ran
  out of memory on tcsh's files ([its notes](../usr/src/lib/cpp/README.286)).
- `size` adds up the segments. The text is the sum of the code
  segments, the data is the part of the last segment that is in the
  file, and the bss is the rest of that segment. For a medium-model
  program it also gives each text segment, as it gives the PDP-11's
  overlays.
- `ranlib` reads the segment table as well as the header to find an
  object file's symbols.
- `ar` copies a member through the PDP-11's 2K buffer on its stack.
  Upstream's other value, 8K, is the whole of a small-model program's
  default stack on this system.
- `nm` needed nothing more than the headers
  ([programs that read the
  kernel](porting.md#programs-that-read-the-kernel)), and
  is given `ar`'s headers for a library. In a program it shows a
  symbol's segment after its name, as it shows the PDP-11's overlay.

`tests/programs` compiles a program of two files on the system in
several ways, and runs each result. It compiles the program with and
without `-O`, through a library that `ar` and `ranlib` made on the
system, by way of `cc -S` and the assembler, and for the medium and
large models.

These programs and libraries came with the compiler, because they needed
it:

- `liby` is for a parser with no `main` or `yyerror` of its own. It is
  built for each model, with the other libraries. `libl.a` is a link to
  `lex`'s `libln.a`, as upstream installs it, so that `-ll` finds it.
- `mkdep` is a script that has `cc -M` write a Makefile's dependencies.
- `calendar` is a program in `/usr/libexec` that writes patterns for
  today's and tomorrow's dates, and a script that passes the user's
  `calendar` file through `/lib/cpp` and `egrep`. `/usr/adm/daily` runs
  `calendar` for every user each night, as upstream's does.
- `learn` has the lessons from `share/learn` in `/usr/share/learn`. They
  teach files, the editor, `vi`, more about files, the `-ms` macros,
  `eqn` and C. A C lesson has `cc` compile what the user types, and runs
  the result. Two of the C lessons link the user's program with
  `getline.o` or `getnum.o`. Upstream compiles those two files when the
  lessons are installed. On this system the build has the system's
  compiler make them (`tools/ncc`).

The manual has the pages for `cc`, `cpp`, `ar`, `ranlib`, `nm`, `size`,
`lorder`, `mkdep`, `calendar` and `learn` as upstream wrote them, with
`-ms`, `-mm` and `-ml` added to `cc`'s page. `as(1)`, `ld(1)` and
`a.out(5)` are written for the 286 (`bin/as/i286`, `bin/ld/i286`),
because upstream's describe the PDP-11's assembler, its overlays and its
format. The Makefiles of `bin/as` and `bin/ld` install those three
pages, and `man`'s Makefiles leave out upstream's versions. `a.out(5)`
is installed with `ld`, as `ar(5)` is with `ar`.

## The kernel

`make -C usr/src/sys/PC` builds the kernel in `obj/nPC`, with the
system's own tools as built for the host. It takes three steps:

- `tools/ncc -k -O -mm` compiles each C file, with the kernel's own `-I`
  directories in their order. The network's files are compiled with
  `-nd=NET` as well.
- `as` assembles the kernel's assembly files.
- `ld -gdt 16` links the whole kernel.

This kernel's segments are laid out in the same order as the cross
compiler's kernel's. The code is first, then the data (DGROUP), the
network's data (NET_GROUP), and the character blocks (CLIST) with the
far variables. This kernel's code is larger than the cross compiler's,
and can take one more segment. `unix.map` in `obj/nPC` and `obj/PC` has
the sizes.

Both compilers expand the spl routines and the network's byte swaps
(`htons` and the rest) in line ([above](#in-line-functions)).
`tools/netcheck.py` reads this kernel's object files as it reads the
cross compiler's, together with the compiler's warnings about the
network's pointers into SS
([the network](network.md#what-the-compiler-does-not-see-netcheck)).
The tests that boot the system boot it with this kernel, or with the
cross compiler's kernel when given `TOOLS_KERNEL=cross` or
`TOOLS=cross` ([tests](../tests/README.md#the-suites)).

`config` writes the kernel's Makefile and its `GNUmakefile` for this
build ([how the build works](build-internals.md)).

## Fortran

`f77` is upstream's driver and first pass, `/usr/libexec/f77pass1`,
both built for the medium model. A `.r` file goes through `ratfor`
first, a `.e` file through `efl` and a `.F` file through `cpp`. Then
`f77pass1` writes the procedures as trees for `c1`, as `c0` does for C,
and writes the initial values from `DATA`, which the driver sorts and
puts after the procedures. `c1` generates the code for both, `c2`
improves it (`c2l` when `c2` has no room), and `ld -ms` links it with
`-lU77 -lF77 -lI77 -lm -lc` (`usr.bin/f77/i286.c`, `i286defs`,
`drivedefs`).

```sh
f77 -O -o prog prog.f sub.f
```

- A Fortran program uses the small model, as on the PDP-11. It has 64K
  of code and 64K of data, with `COMMON` in the data. A common block
  larger than 64K is an error.
- `REAL` and `DOUBLE PRECISION` are the 287's IEEE formats, and
  `libF77`'s `flmax` and the related functions give the IEEE limits.

There is no `f77` on the host. Upstream's is older C than the host's
compiler accepts, and older than the cross compiler accepts. So in a
`TOOLS=cross` build the cross compiler leaves `f77`, `efl` and `struct`
to the system's own compiler (`tools/build/native.py`). `libU77` has one
Fortran file, `ioinit.f`, which the host therefore cannot compile. The
build uses `tools/build/ioinit.s` in its place, which is what the
system's `f77 -O -S` wrote from `ioinit.f`. `tests/fortran` checks that
`tools/build/ioinit.s` still matches what the system's `f77` writes.

## Open Watcom, the cross compiler

The system can also be built by a cross compiler, Open Watcom v2, which
runs on Linux (x64, arm64) and macOS (x64, arm64), with NASM for the
assembly code. To use it, pass `TOOLS=cross` to `make`. The cross
compiler was the first way to build the system. It is kept working, and
the tests use it to build things.

With `TOOLS=cross`, each `make` does the same work with the cross
compiler, in `obj/PC`, `obj/stand` and `obj/build`, and the root is made
from those. The system's own tools still build `f77`, `efl`, `struct`,
`prof` and the Pascal programs, because their C is older than the cross
compiler accepts, and because `px` is written for the system's
assembler. An object file that a Makefile compiles in the root at
install time, such as `learn`'s `getnum.o`, is for the system's linker,
so the system's own tools build it too (`tools/build/native.py`).

Open Watcom was chosen in November 2026, after compiling test code and
448 unmodified files of this tree with each candidate compiler. These
were the reasons:

- It has the large and huge memory models, where pointers are far by
  default, so an existing program gets several data segments without
  source changes. gcc-ia16 stops at the medium model, which has one data
  segment, and a program needs `__far` on every pointer to anything
  outside that segment.
- It generates 287 instructions inline. gcc-ia16 calls a software routine
  for every floating-point operation.
- Its far-pointer code loads segment registers only with selectors it was
  given and does no segment arithmetic, which protected mode requires.
- Based pointers (`__based`) let near-data code reach another segment with
  a 16-bit offset. That is the kernel's situation when it touches a buffer
  or a user's memory.
- Its linker writes segmented executables with a segment table and
  per-segment relocations. ELKS loads that format for the same compiler.
- Compiled code needs only a handful of helper routines (32-bit multiply
  and divide, float-to-integer rounding, huge-pointer arithmetic), small
  enough to write for this system instead of taking Open Watcom's
  library.

Open Watcom also has costs:

- Open Watcom cannot run on the 286. When Open Watcom was chosen, none
  of the compilers small enough to run on the 286 (pcc, ACK, C86, the
  Fuzix compiler, bcc) had far data. The system now has its own compiler.
- Its object files are OMF, and its assembler takes Intel syntax. None of
  the tree's own `as`, `ld`, `ar`, `nm` or a.out format carries over
  unchanged.
- Open Watcom is stricter than the tree's compiler. About one file in
  seven fails to compile as distributed, mostly because of old-style
  definitions that disagree with a prototype, and functions that mix
  `return;` with `return x;`. gcc-ia16 rejects about as many.

`tools/cc286` lists the flags the build uses, with the reason for each.

## Where the two compilers differ

The system's `c2` keeps track of what `les` loaded into ES and BX, so a
far pointer used again is not loaded again while nothing can have
changed the pointer. A store through a pointer cannot change a far
pointer in the stack frame, if the function takes no address in its
frame. `c2` also knows that an access through SS is to the program's
data, which is how the large model addresses that data. Over all the
programs, the system compiler's code is nearly a tenth larger than the
cross compiler's.

A far pointer is declared as in the cross compiler, with `__far` before
the `*`, as in `char __far *p` and `int (__far *f)()`. It takes the same
four bytes. In the medium model a pointer to a function is far without
being declared so. The two compilers agree on what is done with a far
pointer:

- Adding to a far pointer changes only its offset.
- Two far pointers are equal if both words are equal, and are ordered
  and subtracted by their offsets.
- A near pointer converted to far gets the data segment, or the code
  segment if it points to a function. Only the constant 0 becomes a null
  pointer.

The tree's compiler lacks some features of the cross compiler:

- It has no `__huge` pointers.
- In the large model, the cross compiler gives a variable larger than
  32K a segment of its own. The tree's compiler keeps such a variable in
  the program's own data unless it is declared `__far`.
- It has no `__interrupt` and no `#pragma aux`. The headers use
  `#pragma aux` only under `__WATCOMC__`, and `__inline` for this
  compiler ([in-line functions](#in-line-functions)). For this compiler
  alone, `alloca` is a library function
  (`usr/src/lib/libc/i286/gen/alloca.s`), while the cross compiler
  expands it in line.
- It does not accept more than four `*`, `[]` and `()` in one type. The
  PDP-11 compiler allowed five, but the far pointer took the room
  (`lib/ccom/c0.h`). Nothing in the tree uses five.
- It has no signed bit fields. It ignores `signed`, and reads every bit
  field as unsigned, so a field of 3 bits that was given -1 reads back
  as 7. `sudo` alone used signed bit fields, and its fields are now
  `signed char`s.
- It cannot `switch` on a `long`. It switches only on an `int`, and
  calls a `long` an "Illegal type of operand".

The two compilers do not lay out every structure the same way, and
either one can build the system. So a system built by one must be able
to read what a system built by the other writes. The layouts differ in
these ways:

- The tree's compiler pads a structure that holds only characters to a
  whole word, and aligns it on a word, as on the PDP-11. The cross
  compiler does neither: `struct { char c[3]; }` is 4 bytes to the
  tree's compiler and 3 to the cross compiler.
- To the tree's compiler an `enum` is an `int`. To the cross compiler
  it is the smallest type that holds its values.
- When bit fields in an `int` leave its second byte unused, the tree's
  compiler puts a `char` that follows them in that byte. The cross
  compiler gives the whole word to the bit fields.
- Anonymous structure and union members exist only in the cross
  compiler. The tree's compiler has instead the old rule that a
  member's name can be used with any structure. `sed.h` declares its
  union both ways, chosen by `__WATCOMC__`, which `tools/ncc` does not
  define.

`tools/layouts.py` has both compilers compile every structure and union
in `usr/include` and in the kernel's headers, in each model, and in the
programs' own sources, in each program's model. `layouts.py` compares
their sizes, their members' offsets and their bit fields' bits. Every
structure that differed and is stored in a file, or passed between the
kernel and a program, is now the same to both, with padding where
needed, such as `t_spare` in `sys/tty.h`.

The structures that still differ exist only in one program's memory:

- the kernel's `struct uio`, because of its `enum`s;
- `popper`'s state, because of an `enum`;
- `tar`'s `struct header`, whose members are in the same places in the
  512 bytes of `union hblock` that go on the tape;
- `addbib`'s skeleton;
- `monop`'s `struct rr_st`, which its save files hold as it is in
  memory, and which only `monop` reads;
- `hack`'s table of what a character starts with.

Nothing sent over the network differs. The host tools that write
structures for the root file system and the disks lay them out as both
compilers do (`tests/layouts`).

## What is not there

- Medium-model and large-model programs cannot be profiled. The kernel's
  record of where a program is, `profil(2)`, records only IP, which does
  not say which code segment the program is in
  ([profiling](debugging.md#profiling)).
- `ld -r`, which joins object files into one, has not been written.
- Fortran has no medium model. `f77` generates only small-model code,
  and its libraries are built that way. In the medium model a
  procedure's address would be two words ([Fortran](#fortran)).
- There is no `lint`. Upstream's `lint` is a script that says the old
  `lint` did not understand prototypes and that a new one is to come,
  and the system has that script.
- The system's compiler lacks some features of the cross compiler
  ([above](#where-the-two-compilers-differ)).
