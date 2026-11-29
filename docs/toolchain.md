# The compiler, the assembler and the linker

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

The system is built by these same tools, compiled to run on the
machine the system is built on (the host). They build the programs
(`tools/cc -ccom`), the kernel ([below](#the-kernel)) and the programs
that load the kernel ([booting](boot.md)). With `TOOLS=cross`, the
cross compiler, Open Watcom, builds the system instead
([building](development.md)).

The tests can boot either build, `TOOLS=cross` or `TOOLS=native`
([tests](development.md#tests)). `TOOLS=native` is built entirely by
these tools, and it is the build the tests boot unless told otherwise.
A system built by one compiler can read the files that a system built
by the other writes ([where the two compilers
differ](#where-the-two-compilers-differ)).

The system can also build these tools from their own source
([below](#the-system-makes-its-own-compiler)).

## What runs what

`cc` is upstream's. For each file it runs:

| | | from |
|---|---|---|
| `/lib/cpp` | the preprocessor | upstream's (`lib/cpp`) |
| `/lib/c0` | the compiler's first pass: C to trees | upstream's (`lib/ccom`), with the changes for the 286 under `#ifdef i286` |
| `/lib/c1` | the compiler's second pass: trees to assembly | written for the 286 (`lib/ccom/i286`): upstream's tree reader and tree optimizer, with a code generator in place of the PDP-11's code tables |
| `/lib/c2` | the object code improver, run with `-O` | written for the 286 (`lib/c2/i286`), based on upstream's design |
| `/lib/c2l` | the same program, built for the large model: `cc` gives it any file with a function too large for `c2`, which means a function of about 600 lines | the same sources |
| `/bin/as` | the assembler | new (`bin/as/i286`) |
| `/bin/ld` | the linker | new (`bin/ld/i286`), based on upstream's design |

Upstream's assembler is written in PDP-11 assembly, and its linker is
built around overlays and PDP-11 relocation, so both were rewritten.
`ar`, `ranlib`, `nm`, `size`, `strip` and `lorder` are upstream's, with
changes where they read the object file format.

The compiler's two passes and `c2` are always compiled by this
compiler, whichever compiler builds the rest of the system, because
they are written for it. `tests/ccom` has them compile a program on the
system, and compares their output with what they produced on the host.

## Models

`cc` makes a small-model program unless it is given `-mm` or `-ml`
([memory models](memory-model.md)). The flag is passed to every step:

- the first pass makes pointers to functions far;
- the second pass makes calls far, and is told the name of the segment
  for the file's code;
- the assembler records the model in the object file;
- the linker refuses to mix models.

A call to a function defined earlier in the same file is a near call,
with CS pushed first for the function's far return. A static function
whose address is never taken returns near instead, and removes that CS
from the stack (`ret 2`). That takes 11 clocks in protected mode, where
a far return takes 25.

Each model has its own start-up code and libraries:

| | small | medium | large |
|---|---|---|---|
| start-up | `/lib/crt0.o` | `/lib/m/crt0.o` | `/lib/l/crt0.o` |
| C library | `/lib/libc.a` | `/lib/m/libc.a` | `/lib/l/libc.a` |
| others (`-lNAME`) | `/usr/lib/libNAME.a` | `/usr/lib/m/libNAME.a` | `/usr/lib/l/libNAME.a` |

In the small and medium models a pointer to data is near unless it is
declared `__far`. A far pointer is how a program reaches the segments
that `segalloc` gives it. A far pointer to `void` can be assigned to and
from any other data pointer without a cast, as a near one can. `segalloc`
returns that type and `segfree` takes it, and `ve` is written using it
([ve](userland.md#ve)). In the medium and large models a function may be
declared `__far`; every function there is far anyway. `cc -mm` defines
`__MEDIUM__` for the preprocessor, as the cross compiler does, for code
that needs to know the size of a function pointer (the C library's
`sigaction`).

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
The second pass is given a variable's address as a near address made
far. When it adds to that address, or uses what it points at, it goes
back to the near address, so that `a[i]` and `s.m` are still operands
of a single instruction.

`cc -ml` defines `__LARGE__` for the preprocessor, which is how the
headers tell the model. It also defines `NULL` as `0L`, so that the
value is four bytes when it is passed to a function with no prototype.
For the assembler it defines `FARDATA` as well as `FAR`, as for the
library's assembly files.

Two things the cross compiler has and this one does not:

- In the large model, a variable larger than 32K is in the program's
  own data unless it is declared `__far`. The cross compiler gives such
  a variable a segment of its own.
- There is no `__huge`.

`ld -mm` looks in the `m` directories for `-l` libraries, and `ld -ml`
looks in the `l` directories. The system has these libraries, each for
every model: `libc`, `libm`, `libtermcap`, `libcurses`, `libutil`,
`libdbm`, `libln`, `liby`, `libident`, `liberrlst`, `libmp`, `libvmf`
and the `libplot` libraries.

## Far variables, and pointers into a segment

In any model a static or external variable may be declared `__far`,
before its name: `struct pseg __far pseg[NPROC * NSEG];`. Such a
variable is not in the program's data segment. It is in a segment that
belongs to its file, `FILE_FAR`, of class `FAR_DATA`. (In the small
model that segment is `FAR_DATA`, and every file shares it.) The linker
combines these segments with others as they fit
([below](#the-linker)). The first pass treats the variable as the
object that its far address points at. The second pass builds that
address from the name, with `seg _x` for the segment (`XTOF`). Anything
added to the address, such as an index or a member's offset, is added
to the near part. A far variable with no initial value is defined, not
common.

Two more kinds of pointer are for the kernel. Both are near pointers,
like an ordinary one:

- `__ss` before a `*`: a pointer into the segment in SS. That is the
  stack frame, in code where SS is not DS.
- `__based(NAME)` before a `*`: a pointer into the segment `NAME`.
  Before a variable's name: a variable in that segment. A file can use
  only one such segment.

To reach what either kind points at, the compiler makes the pointer
far, with SS or `NAME` as its segment (`STOF`, `BTOF`), as for a far
pointer. Taking the address of what one of these pointers points at
gives a pointer of the same kind.

`-nd=NAME` to `tools/ncc` (`c0 -S`, `c1 -NNAME`) is for code whose DS
is not SS, such as the kernel's network code ([the
network](network.md)). In such code:

- The data is in `NAME_DATA` and `NAME_BSS`, in the group `NAME_GROUP`,
  which is not the program's data segment. A variable with no initial
  value is defined there, not common.
- The address of anything in the stack frame is an `__ss` pointer.
- A structure is copied using the far addresses of both structures.
- Anything on the stack is reached through SS.
- A structure larger than two words cannot be returned, since the place
  for it could be in either segment.
- An `__ss` pointer converted to an ordinary pointer, by a cast, an
  assignment or an argument, or passed to a function with no
  prototype, gets a warning that names the function it is in ("pointer
  into SS made near, in FUNC"). The generated code shows nothing of
  the conversion
  ([netcheck](network.md#what-the-compiler-does-not-see-netcheck)).

In the cross compiler these features are `__far` on a variable,
`__based(__segname(...))` and `-nd -zu`. The kernel's headers write each
one in the syntax of whichever compiler is compiling them
(`i286/machparam.h`).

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

The first argument is in AX, or in DX:AX if it is a long; that is where
the second pass always keeps an expression's value. Any other arguments
are pushed as for a call, last first, and removed afterwards. The body
leaves its result where a function does, and may change the same
registers a function may: AX, BX, CX, DX, ES and the flags. A line that
begins with a name and a colon is a label; any other line is an
instruction. `%%NAME` is a label local to that one expansion, as in a
NASM macro. A name that begins with `_` is a C name, and the assembler
is told about it like any other name the file uses. The first pass
sends the body to the second pass (`INLDEF`), which keeps it with the
file's external names. The function itself is not compiled and has no
address, so a header may define it in every file that includes the
header. A body is at most 510 characters, with at most eight labels.
`c2` treats the body as it treats the code around it. It knows `jz` and
the other names of the conditional jumps, and treats `[ss:_x]` and
`[_x]` as possibly the same location.

The kernel's spl routines and byte swaps are written this way
(`i286/machparam.h`). For the cross compiler the same functions are
written with `#pragma aux`.

## The assembler

`as` reads NASM syntax: as much of it as the compiler writes and the C
library's own assembly files use. Those files were written for NASM
before the system had an assembler, and both NASM and `as` still
assemble them. That is how the assembler is tested: `tests/as` gives
both the same files and compares the output.

```
as [-o object] [-b] [-Dname[=text]] [-Idir] [-ms|-mm|-ml] file.s
```

What it supports:

- Every instruction of the 8086, the 186 and the 286, including the
  protected-mode instructions, and every instruction of the 287.
- Operands as NASM writes them: `word [bp-4]`, `byte [es:bx+_tab+2]`,
  `far [bx]`, `seg _name`, `st1`.
- `db`, `dw`, `dd`, `incbin`, `resb`, `resw`, `resd`, `times`, `align`,
  `alignb`, `equ`, `global`, `extern` (with NASM's `:wrt GROUP`, which
  has no effect here), `common`, `segment`, `group`.
- Local labels (`.loop`), which belong to the last label without a
  dot; `$` and `$$`; and a far jump or call to a numeric segment,
  `jmp 0:go`.
- Expressions with `+ - * / % << >> & ^ |`, and comparisons with `= == != <>
  < <= > >=`, `&&`, `||` and `!`.
- `%include`; `%define`, with or without arguments in brackets, and
  `%assign`; `%if` and `%elif` with a value, `%ifdef`, `%ifndef`,
  `%else`, `%endif`; `%rep` and `%endrep`; `%+`, which joins two words
  into one; and `%macro` with `%1` to `%9`, where one macro can use
  another.

Three of a file's segments are the text, the data and the bss. Every
`segment` of class `CODE` goes into the text, every one of class `BSS`
into the bss, and every one of class `DATA` into the data, in the order
the file has them. A segment of any other class, such as `FAR_DATA`,
becomes a named segment in the object file ([below](#object-files)), as
the kernel's network data does. `bits` and `cpu` are accepted and
ignored. A group's name stands for the selector of the segment the
linker makes from the group, and a named segment's name stands for its
selector too. `DGROUP` stands for the program's data segment, as `seg`
of anything in it does. The large model's start-up code uses `DGROUP`
this way.

A word alone on a line, with no colon, that is not an instruction the
assembler knows is an error. NASM would take it for a label. This is
how an instruction missing from the assembler's table is found.

A jump to a label uses the short form if the target is in range, and
the long form if not. A conditional jump whose target is out of range
becomes the opposite condition jumping round a jump, as the 286
requires. The compiler leaves this to the assembler, as the PDP-11
compiler does. The assembler works it out between its two passes: it
starts with every jump short and lengthens the ones that do not reach
until none is left, so the code is as short as it can be.

On the 286, what the assembler keeps between its passes has to fit in
what is left of a small-model program's 64K once its own variables,
its stack and its file buffers take about 27K. A symbol takes 14 bytes
plus its name. The compiler's labels, `L12` and `LL12`, of which a file
has hundreds, are stored by number and have no name. A jump takes 12
bytes; jumps are kept in segments of their own (`segalloc`), 1024 to a
segment, outside the 64K. The file in the system that needs the most is
the scanner `lex` makes for `style`, with 1,691 labels. It raises the
break to 55,296 bytes, of the 63,488 the assembler can have.

With `-b` it writes a flat image, the bytes and nothing else, as NASM's
`-f bin` does: a boot block. Its addresses are those of the place where
it will be loaded, which `org` gives. It is all text, with nothing from
another file and no selectors. A `times` whose count is computed from
`$`, such as `times 510-($-$$) db 0`, is taken as padding up to a fixed
offset, and that offset stays where it is when the jumps before it
become long. Each boot block is one file, so `as` builds them, as NASM
did. `/boot` is linked, so `ld -b` builds it ([below](#the-linker)).

A name that is not defined in the file must be declared `extern`; the
compiler does this. Labels the compiler made (`L12`) and local labels
are not put in the object file's symbol table. The other symbols are
written in the order of the assembler's own symbol table. That order is
computed in 16 bits whatever the size of `int` on the machine running
the assembler, so an object file is identical byte for byte wherever it
is assembled.

## Object files

An object file uses the [executable format](executable-format.md), with
a different magic number (`A_OBJECT`, `sys/exec.h`), with the three
segments always present, and with relocation (`a.out.h`):

| | |
|---|---|
| header | the same as a program's; holds the model, or 0 if the assembler was not given one |
| segment entries | text, data, bss, and any named segments; each with its number of relocation entries |
| text, data, named segments | each padded to an even length; the bss takes no space in the file, and a named segment is stored up to the last byte that has contents |
| relocation | each segment's entries in turn; 6 bytes per entry, in address order |
| symbol table, string table | the same as a program's |

A relocation entry names a word in its segment, and either a symbol, by
its number in the symbol table, or one of the file's own three
segments:

| type | what the linker does to the word |
|---|---|
| `R_OFF` | adds the offset of the symbol, or of this file's part of the segment, within its segment |
| `R_SEG` | stores the selector of the segment that the symbol or segment part is in |
| `R_PCREL` | adds the target's distance from the start of this file's part of the word's own segment: for a near call or jump |

The PDP-11 has a relocation word for every word of text and data. A 286
instruction can have addresses at any byte, and few words are
addresses, so here relocation is a list.

A symbol's type says which of the three segments it is in (text, data
or bss), and its value is its offset in that segment. (`n_ovly` is 0
for these symbols in an object file; in a program it is the number of
the symbol's segment.) An undefined symbol with a value is common
storage of that size, as on the PDP-11.

Any segments after the three are named segments. Each holds data that
is not in the program's data segment, such as a far variable. A symbol
of type `N_SEGNAME`, with the segment's number in `n_ovly`, gives the
segment's name. A symbol of type `N_GRPNAME` with the same `n_ovly`
gives the name of the segment's group, if it has one. These symbols
come first in the symbol table. A symbol in a named segment is
`N_DATA`, with the segment's number in `n_ovly`. Relocation refers to a
named segment by its number, as it does to the three. `nm` shows
segment names as `s` and group names as `g`.

A library is an `ar` archive with a `ranlib` table of contents, both in
upstream's format.

## The linker

```
ld [-o out] [-ms|-mm|-ml] [-b] [-s] [-x] [-stack n] [-packcode n] [-gdt n]
   [-real n] [-e sym] [-u sym] [-L dir] [-M] [-t] file ... -lx ...
```

Like upstream's linker, it reads its arguments twice. The first time
it collects the symbols and the sizes, and takes from each library the
members that define symbols still undefined. The second time it copies
the text and the data and relocates them. A library is searched until
nothing more is needed from it, and libraries are searched in the order
given.

A program's data, followed by the bss and then the common storage, is
the segment after its text. In the small model the text is one segment.
In the medium model each file's text stays whole in one segment. Files
share a segment, in the order they are linked, until the next would not
fit; `-packcode n` makes the segments smaller than 64K. The large
model's text is laid out as in the medium model, and its data is also
one segment: anything else its far pointers point at, the program gets
while it runs. A near call or jump from one file to another file that
has ended up in a different segment is an error. For that reason the
library's system call stubs reach their common error path with a far
jump.

The named segments come after the data. Each file's part of a named
segment is combined, in the order the files are linked. The segments of
a group become one segment of the program, in the order the linker
finds them. Other named segments share program segments, as files share
the text, until the next would not fit. A program may have 31 segments
in all.

A segment's selector follows from its number, so the linker fills in
the selectors and the program is loaded unchanged. With `-gdt n` the
selectors are the kernel's, in the global descriptor table from slot
`n` on ([booting](boot.md)), not a process's own. With `-real n` they
are real-mode segment addresses: the first at `n` and each one 64K
after the one before, as the tests' own programs are loaded. `-packcode
n` puts no more than `n` bytes of text in a segment; a file with more
than that gets a segment of its own. `-stack n` sets the stack size the
header asks for (8192 without it). The entry point is the symbol
`..start`, which the start-up code defines, or the symbol given with
`-e`. `_etext`, `_edata` and `_end` are defined if something refers to
them.

With `-b` the program is a flat image, as `/boot` is. Its text, its
data, and then its bss and common storage are in one small-model
segment. The file holds the bytes of the text and the data and nothing
else, as the cross linker's "DOS .COM" format does. Addresses are
counted from the first byte, which is the entry point, and CS, DS and SS
all hold the same segment. Nothing in the image may be a selector. It
is a PDP-11 program without separate text and data, minus the header.

The PDP-11 options `-i`, `-n` and `-z` are accepted and ignored. Its
overlay options (`-Z`, `-L`, `-Y`) and `-r` are not supported.

## Where the system is built

The same sources are compiled to run on the host
(`make -C usr/src/lib/ccom/i286 host`, which builds `cpp`, `c0`, `c1`,
`c2`, `as` and `ld` in `obj/host/ccom`):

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
(`Xconst`, `i286/c12.c`). On the host `int` is wider, and
`((unsigned)-1)>>1`, which `adb` has, was 0xffff there where it should
be 0x7fff.

## The system makes its own compiler

The system builds all of itself ([the system makes
itself](self-hosting.md)). The compiler is the part of that which came
first, and the part that is built twice. `make build` in `/usr/src`
builds it twice, as 2.11BSD's does, using upstream's Makefiles in
`lib/ccom`, `lib/c2` and `lib/cpp`, which build the 286 versions. It
builds and installs the C library and the compiler, then builds both
again with what was installed. That second install keeps the first
compiler as `/lib/oc0`, `oc1`, `oc2` and `oc2l`. The two compilers are
identical byte for byte.

`tests/ccom/self.sh` boots the system from a disk that holds, on a file
system of its own, the sources of the twelve programs above that are
written in C: `cc`, `cpp`, `c0`, `c1`, `c2`, `c2l`, `as`, `ld`, `ar`,
`ranlib`, `nm` and `size`. (`tests/ccom/self.sh` lists the files each
is built from.) The system compiles, assembles and links each one, and
each must be identical, byte for byte, to what `tools/cc -ccom` builds
from it on the host. Then the system installs them in place of the ones
it booted with, and builds them all again with those. The second time,
the compiler is the one the system built.

All 24 match. On the host the files also go through the system's own
preprocessor, built for the host, so the comparison covers the
preprocessor's output as well.

The first run found two problems that a program of two small files had
not shown ([what the programs needed](userland.md#the-compiler)).
`/lib/cpp`, as the cross compiler compiled it, did not recognise a
macro with no arguments. And the assembler's object files had their
symbols in a different order on the 286 than on the host.

## The kernel

`make -C usr/src/sys/PC` builds the kernel in `obj/nPC`, with the
system's own tools as built for the host:

- each C file with `tools/ncc -k -O -mm`, with the kernel's own `-I`
  directories in their order, and the network's files with `-nd=NET`
  as well;
- the kernel's assembly files with `as`;
- the whole kernel with `ld -gdt 16`.

It has the same segments as the cross compiler's kernel, in the same
order:

| | this kernel | the cross compiler's |
|---|---|---|
| code | 185,040 bytes in 3 segments | 165,870 in 3 |
| data (DGROUP) | 63,604 | 63,544 |
| network data (NET_GROUP) | 58,806 | 58,802 |
| character blocks (CLIST) and far variables | 46,352 and 27,704 | 32,768, 13,584 and 27,704 |

Both compilers expand the spl routines and the network's byte swaps
(`htons` and the rest) in line ([above](#in-line-functions)).
`tools/netcheck.py` reads this kernel's object files as it reads the
cross compiler's, together with the compiler's warnings about the
network's pointers into SS
([the network](network.md#what-the-compiler-does-not-see-netcheck)).
The tests that boot the system boot it with this kernel, or with the
cross compiler's kernel when given `TOOLS_KERNEL=cross` or
`TOOLS=cross` ([tests](development.md#tests)).

The kernel needed these features:

- in the compiler: far variables, the two kinds of based pointer, and
  `-nd` ([above](#far-variables-and-pointers-into-a-segment));
- in the assembler: `%if`, `%assign`, `%rep`, `%+`, a `%define` with
  arguments, a macro that uses another, `alignb` and `fsetpm`, and
  named segments in its object files;
- in the linker: those named segments, and `-gdt`.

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

- A Fortran program uses the small model, as on the PDP-11: 64K of
  code and 64K of data, with `COMMON` in the data. A common block
  larger than 64K is an error.
- `c1` has two features for Fortran that C does not use: the
  arithmetic `IF`, a jump on the sign of a value, and the assigned
  `GO TO`, a jump to an address held in a variable.
- A procedure saves `SI`, which holds the address of its arguments,
  and `DI`, its one register variable, which `-O1` asks for.
- `f77` writes a procedure's prologues after its body, and they jump
  back into the body. `c2` assumes a routine ends at its return, so
  each return jumps to the procedure's single return, which is last.
- `REAL` and `DOUBLE PRECISION` are the 287's IEEE formats, and
  `libF77`'s `flmax` and the related functions give the IEEE limits.

There is no `f77` on the host. Upstream's is older C than the host's
compiler accepts, and older than the cross compiler accepts. So in a
`TOOLS=cross` build the cross compiler leaves `f77`, `efl` and `struct`
to the system's own compiler (`tools/build/cc.py`). `libU77`'s one
Fortran file, `ioinit.f`, is supplied on the host as the output of the
system's `f77 -O -S`, `tools/build/ioinit.s`. `tests/fortran` checks
that this file is still the same as that output.

## Where the two compilers differ

The system's `c2` keeps track of what `les` loaded into ES and BX, so a
far pointer used again is not loaded again while nothing can have
changed it. It also
knows that an access through SS is to the program's data, which is how
the large model addresses it. The system compiler's code is nearly a
tenth larger than the cross compiler's: the 317 programs have 5,858,994
bytes of code when the system's own tools build them, and 5,344,626
when the cross compiler does.

A far pointer is declared as in the cross compiler, with `__far` before
the `*`, and takes the same four bytes: `char __far *p`, `int
(__far *f)()`. In the medium model a pointer to a function is far
without being declared so. The two compilers agree on what is done with
a far pointer:

- adding to it changes only its offset;
- two are equal if both words are equal, and are ordered and
  subtracted by their offsets;
- a near pointer converted to far gets the data segment, or the code
  segment if it points to a function; only the constant 0 becomes a
  null pointer.

Features of the cross compiler that the tree's compiler does not have:

- `__huge` pointers, and, in the large model, a segment of its own for
  a variable larger than 32K ([models](#models)).
- `__interrupt`, and `#pragma aux`. The headers use `#pragma aux` only
  under `__WATCOMC__`, and `__inline` for this compiler ([in-line
  functions](#in-line-functions)). For this compiler alone, `alloca` is
  a library function (`usr/src/lib/libc/i286/gen/alloca.s`); the cross
  compiler expands it in line.
- More than four `*`, `[]` and `()` in one type. The PDP-11 compiler
  allowed five; the far pointer took the room (`lib/ccom/c0.h`).
  Nothing in the tree uses five.

The two compilers do not lay out every structure the same way, and
either one can build the system. So a system built by one must be able
to read what a system built by the other writes:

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
in `usr/include` and in the kernel's headers, in each model (338 of
them), and in the programs' own sources, in each program's model (569).
It compares their sizes, their members' offsets and their bit fields'
bits. Every structure that differed and is stored in a file, or passed
between the kernel and a program, is now the same to both:

- `struct tty`, which `pstat` reads through `/dev/kmem`: a padding byte
  before `t_chars` puts it at offset 50 for the cross compiler, as for
  the tree's compiler. It was at 49.
- `hack`'s `struct you`, in its save files: the unused rest of its bit
  fields' word is now declared, which keeps the layout the cross
  compiler had.
- `hack`'s fake corridors, in the vault guard's part of a monster in
  its save and bones files: now 4 bytes to both compilers, where they
  were 3 to the cross compiler. The cross compiler's `hack` now writes
  a guard this way, and does not read a guard that it wrote before.

The structures that still differ exist only in one program's memory:

- the kernel's `struct uio`, because of its `enum`s;
- `popper`'s state, because of an `enum`;
- `tar`'s `struct header`, whose members are in the same places in the
  512 bytes of `union hblock` that go on the tape;
- `addbib`'s skeleton;
- `monop`'s `struct rr_st`; its save files hold its data as it is in
  memory, and only the same program reads them;
- `hack`'s table of what a character starts with.

Nothing sent over the network differs. The host tools that write
structures for the root file system and the disks lay them out as both
compilers do (`tests/layouts`).

## What is not there

- Profiling for the medium and large models. The kernel's record of
  where a program is, `profil(2)`, records only IP, which does not say
  which code segment the program is in
  ([profiling](userland.md#profiling)).
- `ld -r`, and so joining object files into one. It has not been
  written.
- Fortran for the medium model. `f77` generates only small-model code,
  and its libraries are built that way. A procedure's address would be
  two words ([Fortran](#fortran)).
- Features the cross compiler has and this one does not
  ([above](#where-the-two-compilers-differ)).

Upstream has no `lint`. Its `lint` is a script that says the old one did
not understand prototypes and that a new one is to come. That script is
what the system has.
