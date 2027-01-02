# Porting a program

This page explains what the 286 and its compilers need from a program's
code. Read it before you change one of the system's programs or port
another one. Many programs also have notes of their own, in a
`README.286` beside the source, and [the last
section](#each-programs-notes) lists them.

## Upstream's programs, and the port's own

Most of the system's programs are upstream's, meaning that they come
from 2.11BSD itself. They are kept as 2.11BSD has them, so that each one
behaves as its manual page says and the system can still be used to
learn 2.11BSD. The port changes them only for what it needs:

- It fixes bugs, most of them caused by an assumption that a 16-bit
  `int` breaks ([what the PDP-11 let programs
  assume](#what-the-pdp-11-let-programs-assume)).
- It makes the changes that the compiler needs
  ([below](#what-this-compiler-needed)).
- It chooses the settings that upstream leaves to each machine, such as
  the sizes of `ex`'s buffers in `ex_tune.h`, which already differ
  between the PDP-11 and the VAX.

One change goes further, on purpose. When a program is put in a
directory of the path after `csh` or `tcsh` started, the shell finds the
program without `rehash` ([csh's notes](../usr/src/bin/csh/README.286)).

The port also has its own configuration and data, which are the termcap,
`/etc` and root's files.

Users now expect some behaviour that upstream's programs lack. The port
puts that behaviour in separate programs of its own, which are installed
beside upstream's and do not replace them. The port's programs are
`adduser`, `bench` (a benchmark), `ve` (an editor in the style of
`vim`), `gzip`, `wget`, `tinyirc` (an IRC client), `uweb` (a web
server), `unfsd` (an NFS server), `sudo` and `pkg` ([pkg](pkg.md)). They
are kept where 2.11BSD keeps a site's own programs:

- Each has a directory in `usr/src/local`. The Makefile there,
  `usr/src/local/Makefile`, lists the port's programs in `PORT` and
  upstream's in `UPSTREAM`. `make port` in `usr/src/local` builds only
  the port's programs.
- Each installs in `/usr/local`, with its manual page in
  `/usr/local/man`, though `adduser` and `bench` have no manual page
  yet. `man` searches `/usr/local/man` after `/usr/man` and
  `/usr/new/man`.
- The `path` that `csh` uses includes `/usr/local`, as upstream's does.
  Root's `.profile` also has `/usr/local`, at the end of its path, where
  upstream's leaves it out.

## Building

`tools/cc` does the work of `cc` on the build host, the Linux or macOS
machine that builds the system. With `-ccom`, `tools/cc` uses the
system's own compiler, assembler and linker, built for the host ([the
compiler](toolchain.md#where-the-system-is-built)). Without `-ccom`, it
uses the cross compiler, Open Watcom. It compiles each `.c` file with
`tools/cc286`, assembles each `.s` file with NASM, links the result with
`crt0.o` first and `libc.lib` last, and converts the linked program to
the system's format with `tools/ne2aout.py`. The comment at the top of
`tools/cc` lists its options.

`-mm` makes a medium-model program, `-ml` a large-model one, and `-ms`,
the default, a small-model one ([memory model](memory-model.md)). In the
medium model, code is far and in as many segments as it needs, where the
PDP-11 would use overlays. Data is near and in one segment, as in the
small model. In the large model the data is far too
([below](#the-large-model)). Each model has its own library. The system
has the three libraries in `/lib`, `/lib/m` and `/lib/l`. The copies in
`obj/lib/s`, `obj/lib/m` and `obj/lib/l` are used only by `tools/cc`.

Open Watcom's linker would accept object files of different models
together without complaint, and the program would then fail as it ran.
So `tools/cc` reads the model that the compiler records in each object
file and library, and refuses a mixture. The linker packs the code of a
medium-model program into segments of nearly 64K. `-packcode N` limits
each segment to N bytes.

The programs are built by upstream's own Makefiles, as the system builds
them with `make build` ([building on the 286](building-on-the-286.md)).
A medium-model program has `-mm` in its Makefile's flags, and a
large-model one has `-ml`. On the build host, the Makefiles are run by
the host's `make`, with versions of the system's commands written for
the host (`tools/build`), in a copy of `usr/src` in `obj/nbuild`. To see
what the commands printed, look in `obj/nbuild/log`.
`obj/nbuild/sources` records what each command compiled, where and how.

`usr.lib`'s Makefiles build `libutil`, `libtermcap`, `libm` (which is
`usr.lib/libom`, as upstream installs it), `libcurses`, `libdbm`,
`libln` and the other libraries for each model, in `/usr/lib`,
`/usr/lib/m` and `/usr/lib/l`. `libexec/tcpd`'s Makefile builds
`libwrap` for `tcpd`.

The build also needs a C compiler for the build host, which is `cc`
unless `HOSTCC` names another
([the options](building-and-testing.md#building)). The build uses the
host's C compiler to compile the system's compiler and the tree's
`yacc`, `lex`, `nroff`, `eqn` and `zic`
([grammars](#grammars-yacc-and-lex)), which the build runs on the host.

The medium-model programs are `csh`, `ex`, `tcsh`, `sendmail`, `jove`,
`kermit`, `rn`, `ve`, `f77`, `f77pass1` and `efl`, the games `hack`,
`phantasia`, `rogue` and `warp`, and `uucico` and the rest of UUCP. The
notes on each one say how its memory is laid out
([below](#each-programs-notes)).

## The library

The C library is the tree's portable C, as `lib/libc`'s Makefiles list
it, with `lib/libc/i286` in place of `lib/libc/pdp`. The library is
built three times, once for each model:

- The C is compiled with `-ms`, `-mm` or `-ml`.
- The assembly is assembled with `-DFAR` for the medium and large
  models, and with `-DFARDATA` for the large model. From these flags
  `crt/DEFS.inc` works out how a routine returns, how it calls another,
  and where its arguments start.
- The stubs for the system calls are made for that model.

On the system, upstream's `lib/libc` Makefiles build the library ([how
the build works](build-internals.md#upstreams-makefiles)). On the build
host, `lib/libc/i286/GNUmakefile` builds the library, from the same
files in the same order.

| File | Contents |
|---|---|
| `csu/crt0.s` | start-up code: `main(argc, argv, envp)`, `environ`, `__progname`, and where the break is, which the kernel passes in BX. The first bytes of the data segment are left unused, so that nothing has the address of a null pointer. |
| `sys/syscalls.tab` | one line for each system call. `mkstubs` (`sys/mkstubs.c`, compiled wherever the library is built, on the build host or on the system) writes a stub for each call, each in its own object file, so that a program gets only the calls it makes. The Makefile has `mkstubs` check each line against the kernel's own table (`sys/sys/init_sysent.c`), because each stub must pass as many words as the kernel takes. |
| `sys/*.c`, `sigtramp.s` | the calls that need more than a stub. These are `brk` and `sbrk`; `execl`, `execle` and `execv`; `setlogin`; `sigaction`, with the trampoline that it passes to the kernel (the handler is passed as a far address, and in the small model the library adds CS); and `readv`, `writev`, `sigaltstack` and `sigstack`, whose structures hold pointers that are far in the kernel and near in a small- or medium-model program. |
| `gen/setjmp.s` | `setjmp`, `longjmp`, `_setjmp`, `_longjmp`. A `jmp_buf` is a `struct sigcontext`, 17 words here (`setjmp.h`). `longjmp` has the kernel resume the saved context with `sigreturn`, which restores the signal mask and every register at once. In the medium model the context's CS is the segment of the return address. |
| `gen/ldexp.s`, `modf.s` | `ldexp` and `modf`, using the 287 |
| `gen/strcmp.s`, `strncmp.s`, `strcpy.s`, `strlen.s`, `index.s`, `memcpy.s` | the string routines that a profiled compile spent its time in. They are written with the 286's string instructions, `REPNE SCASB` to find the end of a string and `REP MOVSW` to copy. Each is one file for all three models, using `crt/DEFS.inc`'s macros for a pointer argument. |
| `gen/memchr.s` | `memchr`, with `REPNE SCASB`. `telnetd` uses `memchr` to find the bytes of a terminal's output that need changing, and stdio uses `memchr` to find the end of a line. The C version never found a byte over 127. |
| `net/htons.s` | byte order conversion |
| `crt/` | the routines that compiled code calls for 32-bit arithmetic ([the ABI notes](abi.md)) |
| `csu/mon.c`, `mcount.s`, and `crt0.s` with `MCRT0` | profiling, for the small model. They make the monitor and `mcrt0.o` ([profiling](debugging.md#profiling)). |

The other routines that `lib/libc/pdp/gen` has in assembly (`strcat`,
`bcopy` and the like, and `frexp`) come from the C in `lib/libc/gen`
that the assembly replaced. `lib/libc/pdp/gen`'s `atof.c`, `ecvt.c` and
`setjmperr.c` are used as they are, except that `atof` now takes a
number to be 0 only below 10 to the -308th, the smallest 287 double.

The library leaves out these parts of upstream's:

- `gen/fakcu.c` is an empty `_cleanup` for `exit` to call in a program
  without stdio. `fakcu.c` relies on the order of the PDP-11's library,
  which `ld` reads in one pass. Here every program has stdio's
  `_cleanup` instead, which is about 650 bytes.
- `stdio/fpfcom.c` is the version of printf's floating point for a
  program that uses none. The PDP-11's compiler marks a program that
  uses floating point with a reference to `fltused`, which brings in the
  real `stdio/pfcom.c`. This port's compilers make no such mark, so
  every program that formats output has the real `pfcom.c`, about 2K.
- `recvmsg` and `sendmsg` are missing because their structures need
  converting, as `readv`'s do. The kernel's side is written.
- `compat-2.9` is only for the PDP-11.

`nlist` is in the library, and reads this system's executable format
([programs that read the kernel](#programs-that-read-the-kernel)).

`strtod`, which `stdlib.h` declares and upstream's library lacked, is
the port's own (`stdlib/strtod.c`). It finds where the number ends and
has `atof` convert it.

`fseek` has 4.4BSD's optimisation back, which upstream took out because
it was of no use on the PDP-11. A seek within the data a stream has
already read moves within the stream's buffer, and a seek beyond that
data reads the block it lands in. `nlist`, which seeks to each symbol's
name, depends on this. A seek also clears a character put back with
`ungetc`, which upstream's `fseek` left in place.

On an unbuffered stream, as `stderr` is, `printf` and the related
functions format the output into a buffer and write it at once, as
4.3BSD's `fprintf` and 4.4BSD's `__sbprintf` did, rather than making a
`write` of each character.

As on the PDP-11, the system's error messages are in `/etc/syserrlst`,
not in each program's data. `tools/mkerrlst.py` makes the file from
`usr.lib/liberrlst/errlst.c`.

These headers changed for the 286:

- `float.h` is new, for the 287 (`sys/i286/float.h`).
- `setjmp.h` sets the size of a `jmp_buf`.
- `stdlib.h` makes `alloca` inline for Open Watcom, which restores the
  stack pointer from the frame pointer. The system's own compiler calls
  `gen/alloca.s`.
- `netinet/ip.h`, `netinet/tcp.h` and `arpa/nameser.h` list the 286
  among the little-endian machines.

## What this compiler needed

Except for the paragraph on prototypes, this section is about Open
Watcom, the cross compiler. The system's own compiler is upstream's,
with common storage and PCC's rule for member names ([where the two
compilers differ](toolchain.md#where-the-two-compilers-differ)).

Old C counts on common storage. It declares variables in headers without
`extern`, so every file that includes the header defines them. The
linker is then expected to merge each name into one variable, with the
value from whichever file gives it one. Open Watcom makes each
uninitialized variable an ordinary definition, and the linker keeps the
first definition it meets. In the shell, that first definition was an
empty copy of the shell's table of character classes.

`tools/commonize.py` rewrites each object file as it is compiled (in
`tools/cc`, and in the library's Makefile). Every public variable
without a value becomes an OMF communal, which the linker merges with
the other definitions of that name and with the one that has a value.
The compiler refers even to a file's own variables through the file's
list of external names, so moving the name moves every reference. After
this, a variable that is still defined twice is an error at link time.

What is left in the file's `_BSS` is its static variables. The static
variables are moved down to the start of `_BSS`, and `_BSS` is made only
as long as they need. Otherwise every file would keep room for every
variable its headers define.

The kernel is linked without communals. The headers the kernel shares
with programs now declare the kernel's variables `extern` where
upstream's headers defined them, and each variable is defined once in
the kernel. A program that relied on a header for a variable of its own
now defines the variable itself.

Old programs use `inline`, `near`, `far`, `interrupt` and others as
names. In Open Watcom `inline` is a keyword, and the rest are macros
that the compiler predefines, so `tools/cc` undefines the macros and
renames `inline`. Where the system's headers mean the keywords, the
headers write them with two leading underscores. `_leave`, `_try`,
`_except` and `_finally` are predefined too, for the compiler's
exception handling, and are undefined the same way.

Open Watcom is strict, and rejects these as errors:

- an old-style definition that disagrees with a prototype, even if only
  in a `const` or in a parameter narrower than an `int`;
- a call whose number or types of arguments disagree with an old-style
  definition anywhere in the file, before the call or after it;
- a function that is used before it is declared `void`, and then defined
  as `void`.

The usual case of a call that disagrees is a function such as
`fatal(status, fmt, a)`, called with more or fewer arguments. Such
functions became variadic, using `vfprintf` or `vprintf`. Where the
calls only left out trailing arguments that go unused, the calls now
pass them.

A few of the disagreements were real bugs on any 16-bit machine,
including the PDP-11:

- `dd` passed an `int` where `number()` takes a `long`.
- The XNS address parser passed an `int` where `cvtbase()` takes a
  `long`.
- `srandom` was defined with a `long` and declared with an `unsigned`.

Open Watcom also treats any macro named `va_start` as its own variadic
one, and refuses `va_start` in a function not declared with `...`. So a
function written with `varargs.h`, whose `va_alist` is an ordinary
parameter, is rewritten with `stdarg.h`.

Code written for both old and standard compilers, as `tcsh` is, declares
its functions with `__P((...))`. That keeps the prototype where
`__STDC__` is true and drops it for the PDP-11's compiler. The compilers
here define `__STDC__`, so the prototypes are kept, and the code is held
to them, which the PDP-11's compiler never did.

PCC, the Portable C Compiler, let a structure member's name be used with
a pointer to any structure. The Bourne shell relies on this to reach
every kind of parse-tree node through one pointer type. The structure
behind that pointer type, the shell's proforma node, now holds each
kind's members at their own offsets, in anonymous structures within a
union (`bin/sh/mode.h`). The shell's few other such uses have casts.

## What the PDP-11 let programs assume

Programs written on the PDP-11 assume things that are not true on the
286. These are the assumptions found so far, and what was done about
each:

- Some programs read address 0. `getty` passed 0 as the buffer of an
  `ioctl` that reads an `int`. It now passes a pointer to a zero.
- Some programs expect the heap to begin at `end`. On the 286 a
  program's arguments and environment lie between its data and the
  break, and its stack is below its data ([processes](processes.md)).
  - The shell started its arena at `end`, and so on top of its
    arguments. The arena now starts at the break.
  - `csh` frees only memory between `end` and its stack, to pass over
    strings in its data and on its stack, and on the 286 that would free
    nothing. On the 286 `csh` frees memory above where the break started
    (`_minbrk`).
  - Upstream's `c2` also takes the heap to start at `end`. The 286's
    `c2` (`usr/src/lib/c2/i286`) gets its space from `malloc`.
  - `sendmail` freezes the memory from `end` to the break. On the 286
    that memory is the BSS and the heap with the arguments between them,
    so `sendmail` writes the BSS and the heap separately
    ([mail](../usr/src/usr.sbin/sendmail/README.286)).
- `monop` expects its data to start at address 0, and saves a game by
  writing its memory from 0. On the 286 the stack is at 0, so `monop`
  writes from `_sdata`, the first byte above the stack, which the
  start-up code marks.
- Many programs expect the stack to grow as it needs to. On the PDP-11
  the kernel grows a program's stack down into free memory. On the 286
  the stack has the size the program was linked with, 8K unless `ld` is
  given `-stack`, and a stack that grows past that size makes the
  program fault ([processes](processes.md)).
  - Some programs need more than 8K. `exrecover` keeps 10K of file names
    on its stack, `inetd`'s echo service an 8K buffer, `uux` 10K in
    `main`, `mtools` a 16K cluster, and `csh` goes about 11K deep in a
    command substitution in a sourced file. These programs, and the
    programs whose deepest calls come close to their stack size, have
    larger stacks ([how the build
    works](build-internals.md#upstreams-makefiles)).
  - The build warns of a program whose deepest calls may need more stack
    than the program has. `tools/stackuse.py` estimates the depth of the
    calls from the program's code.
  - `px` limited the Pascal program's stack by where `px`'s own stack
    used to be, and now limits the Pascal program's stack by offset 0.
- `csh` expects a `printf` written in PDP-11 assembly. `csh` prints
  through its own `putchar`, with the formats of `doprnt11.s`. On the
  286 that code is in C, in `bin/csh/printf.c`.
- Some programs expect the network calls to exist. In a kernel without
  networking those calls end a process with SIGSYS. `syslog` falls back
  to writing to `/usr/adm/messages` and then to the console when that
  happens. The fallback was for the PDP-11 only, and now applies to the
  286 too.
- `chpass` expected every year to begin with 19. It showed a year as
  `19` followed by the years since 1900, so 2026 appeared as 19126,
  which `chpass` could not read back. `chpass` now shows the whole year.
- `getpwent` expected the password database to exist. With only the flat
  `master.passwd`, it took the password from the start of the file, so
  root's password was "root". That code was meant for the ndbm files,
  where the password's place holds an offset, and is now used only for
  the ndbm files.
- `init` runs `/etc/autoconfig` on the PDP-11 to find the devices. This
  kernel finds its own devices, and `init` no longer runs
  `/etc/autoconfig`.

The tree's `#ifdef pdp11` sometimes means "a 16-bit `int`", and the
`#ifdef`'s other branch was written for a 32-bit `int`. These programs
and functions needed the PDP-11's branch, or a change of their own:

- `rand` returned its generator's low 16 bits, which are the least
  random and are negative half the time, although `RAND_MAX` is 0x7fff.
  `rand` now takes the PDP-11's branch, as `syslog` does. So does
  `valloc`, since a page boundary means no more in a segment than it
  does on the PDP-11.
- `csh` takes the PDP-11's branch in its allocator, in its limit on the
  number of words a pattern expands to, and in printing the most
  negative `int`. `csh`'s `time` leaves out the PDP-11's count of
  overlay changes.
- `tcsh` has the same changes as `csh`. `tcsh` also takes the PDP-11's
  flags for its error numbers, its smaller buffers for the terminal and
  the line editor, a `long` for the milliseconds `time` prints, and the
  freeing of every word of a pattern's expansion, not only the list. Its
  `$HOSTTYPE` is `i286`.
- `tcsh`'s `SIGN_EXTEND_CHAR` was written for a 32-bit `int`. With 16
  bits, `0xffffff00` is a `long`, so the result was never negative, and
  `$<` did not stop at a byte with its high bit set.
- `ifconfig` gave its `NEXTARG` the 32-bit branch's value, which a
  16-bit `int` cuts short, so `netmask`, `metric`, `broadcast` and
  `ipdst` never took the argument that follows them.
- `route` printed an address as four `long`s with a `%u` that takes an
  `int`. The PDP-11's branch casts the four `long`s.
- `telnetd` passed a 0 where `lmode` takes a `long`, a bug on any 16-bit
  machine.
- `ping` worked out its average time in microseconds in an `int`, which
  at 16 bits holds only up to 32 ms.

The kernel changed for one of these assumptions. `execve` puts the
arguments and environment above the program's data, not on its stack, so
the program has the whole of the stack it was linked with.

## Before a program is built

`tools/preflight.py` examines a program, given as a C file or a
directory of C files, and reports what the two sections above suggest
the program will need. Run `preflight.py` over a batch of programs
before you build any of them, to see which need nothing, which need
what, and which hide a bug that no build will show. The report has four
parts:

- It counts what the compiler rejects by kind, with what each kind has
  usually needed.
- It lists the calls that disagree across files. The compiler checks
  calls against an old-style definition's arguments only within one
  file, and this tree has no `lint`. So `preflight.py` has the compiler
  check each file's calls against the definitions in the program's other
  files, in the library and in `sys/syscalls.tab`. A function with a
  prototype in scope is left alone, since the compiler converts its
  arguments. The results are sorted by how much they matter:
  - A *wrong size* is a bug on the PDP-11 too. It means an `int` where a
    `long` is taken, or a function returning a `long` that the caller
    never declared and whose result it uses.
  - A different *count* of arguments needs reading.
  - An `int` for a pointer is the same size, and is only counted.
- It lists traps, which are lines that match something that has gone
  wrong before. The patterns are a conditional on the machine, the
  kernel's memory, an executable's header, `varargs.h`, the break and
  `end`, a null pointer passed to `ioctl`, a year after "19", and an
  allocation of a bare count. A person needs to read this list.
- If every file compiles, it makes a trial build. The program is linked
  with whichever libraries it turns out to need, as small model and, if
  it does not fit, as medium. The trial build reports the names the
  libraries lack, names defined twice, the program's size, and the
  functions with 1K or more of local variables, which matter with the 8K
  stack.

`preflight.py` does not look into subdirectories, so for `sendmail`,
`named` and the like, name the directories that hold their sources.

`tests/preflight` tests `preflight.py` on two files that contain one of
each thing it looks for across files, and on calls that are correct.

Some of what `preflight.py` lists needs reading, but is not wrong:

- Some functions take their arguments by address, as `tcsh`'s `mkprintf`
  does.
- Some functions are called with trailing arguments left off, as in `ex`
  and `csh`.
- `unistd.h` declares `sethostid` as an `int` and the library defines it
  as a `long`. `sethostid` returns 0 or -1 either way.

## The large model

A large-model program's pointers are all far, and its data may be larger
than one segment ([memory model](memory-model.md) says how it is laid
out). `cc -ml` builds a large-model program on the system. On the build
host, `tools/cc -ccom -ml` builds one with the system's own compiler,
and `tools/cc -ml` with the cross compiler ([the
compiler](toolchain.md#models)).

`make -C usr/src/lib/libc/i286` builds the large model's C library with
the others, in `obj/nlib/l`, or in `obj/lib/l` with `TOOLS=cross`. The
large model's library has the same sources as the others, except in
these ways:

- The start-up code, `setjmp`, the signal trampoline, `modf`, `alloca`,
  the byte-order functions and the system call stubs each have a
  large-model form.
- The large model has its own `malloc` (`gen/lmalloc.c`).
- For the cross compiler, the library has helpers for `__huge` pointers
  (`crt/pia.s`).

The large model's `malloc` asks the system for a segment (`segalloc(2)`)
and hands out pieces of it. `malloc` grows the segment 8K at a time up
to 64K, then asks for another. So a program can have as much memory as
the system gives a process (2 MB, or all the memory there is if that is
less), but no single block larger than 65508 bytes. A freed block is
merged with free neighbours, and `realloc` grows a block in place when
the space after it is free.

Old C breaks in the large model where an argument has the wrong size and
no prototype gives the right one. There are three cases:

- A `0` passed for a pointer supplies two bytes of the four. `NULL` is
  `0L` in this model for this reason.
- A pointer is passed where an `int` is expected.
- A function that returns a pointer is called with no declaration, so
  that half of its result is lost.

`tools/lmlint.py FILE...` reports each such call. `lmlint.py` compiles
each file for the large model with the compiler's warnings on, and
compares the calls that the warnings name with the definitions in those
files, in files named with `-k`, and in the C library.

`tests/libc` also runs its checks as a large-model program, with more
checks for the model. They take 400K from `malloc` in blocks, ask for a
block of nearly a segment and one too big, use `realloc` in place, and
reach 150,000 bytes through a `__huge` pointer. The system's own
compiler has no `__huge`, so with that compiler the last check uses
`SEGADDR`. `tests/ccom` runs, on the system, a large-model program built
by the system's compiler that takes 200K from `malloc`. `tests/ccom`
also runs its checks of the code the compiler generates as a second
large-model program on the system.

By default the system's own compiler builds every program in the root.
That includes the large-model programs, which are `window`, `make`,
`gzip`, `wget`, `pkg`, `sudo`, `visudo` and `c2l`.

## Programs that read the kernel

`ps`, `w` (which is also `uptime`), `pstat`, `vmstat`, `iostat`,
`netstat`, `arp` and `route -f` read the kernel's tables as they do on
the PDP-11. Each finds a table by its name in `/unix` with `nlist`, and
reads it through `/dev/kmem`. `ps` and `w` also read a process's user
structure and arguments through `/dev/mem` and the swap device. As
upstream installs them, these programs run with group `kmem`, the group
of those devices and of the swap partitions. `install` gives these
programs that group. On the build host, `install` records the group for
the root file system (`tools/build/install.py`), and `tools/mkfs.py`
gives a file a group when the file's mode in the list it is given is
followed by one, as in `2755:2`.

`nlist` is upstream's `gen/nlist.c`, changed to read this system's
format ([executable format](executable-format.md)). In `sys/exec.h`,
`struct xexec` is the header followed by the table of segments, in place
of the PDP-11's table of overlays. `N_SYMOFF` and `N_STROFF` in
`a.out.h` add up the segments' sizes from the table of segments
(`lib/libc/i286/gen/nsym.c`). `ps` has its own copy of `nlist`, which
uses the same headers. A symbol's value is its segment, in `n_ovly`, and
its offset in that segment, in `n_value`.

An offset in `/dev/kmem` is formed as a far pointer is. The high 16 bits
hold the kernel segment's number, counting from 1 as the executable
does, and the low 16 bits hold the offset within that segment. So a
symbol's `n_ovly` and `n_value` together say where to read the symbol.
Segment 0 is the kernel's data segment, so an offset below 64K is an
address in that segment, as on the PDP-11, and a program that knows only
`n_value` reads what is there.

Most of the kernel's tables are in the kernel's data segment. The tables
of every process's segments (`pseg`) are in a segment of their own, and
the network's variables and mbufs are in another. Code can be read
through `/dev/kmem` but not written.

On the PDP-11, `ps` works out a process's user structure and stack from
`p_addr`, `p_daddr` and `p_saddr`. On the 286 `ps` reads the kernel's
tables instead ([processes](processes.md)):

- While the process occupies one of the kernel's slots, as `slotproc`
  says, the user structure is in that slot. Otherwise the user structure
  is at `p_addr`, which is a place in memory, or on the swap device when
  the process is swapped out, as on the PDP-11.
- The arguments are above the data, in the segment that `u_dseg` names.
  They end at the break the program started with (`u_brk0`).
- `pseg` says where that segment is, in memory or on the swap device.

That lookup is a separate function in `ps`, `getu286`, and `w` has a
copy of it. So `w` also needs `nlist` and `/dev/kmem`, which upstream's
`w` does not.

The arguments are laid out as at the top of a PDP-11 program's stack,
with a zero word and the strings below it, so `ps` finds them the same
way. `ps` shows what a program has written over its own arguments: an
interactive `csh` writes `-` over the first letter of its name, as
upstream's does, and `init` blanks its second argument. `ps` takes the
names of wait channels from the kernel's data segment only, since a wait
channel is an address in that segment.

On the PDP-11 the network has an address space of its own, which
`netstat`, `arp` and `route -f` reach at an address the kernel gives
them (`_netdata`). On the 286 the network's pointers are offsets in the
network's own data segment. These programs follow those pointers with
that segment's number in the high 16 bits (the number the symbols give
for the network's variables), and otherwise follow the PDP-11's path
through their code.

`pstat` lists a process's slot and the size of all its own segments,
where the PDP-11's `pstat` lists the addresses and sizes of its data and
stack. `pstat -u` takes a process's `p_addr`, as `ps -l` shows it, and
reads the user structure from the process's slot if the process occupies
one. `pstat -u` prints the 286's fields in place of the PDP-11's
segmentation registers, overlays and FP11, and shows the addresses in
the process in hexadecimal, as selector and offset.

`pstat` lists the console's terminals and the serial ports. The kernel
keeps their counts for `pstat` (`ncons`, `ncom`), as the PDP-11's kernel
does for its own lines. `pstat` shows the maps of memory and of the swap
area in kilobytes by shifting right. The PDP-11's `pstat` shifts left by
a negative count, which the PDP-11's `ash` takes as a shift right and
the 286 does not.

A program reads the kernel's structures with its own idea of their
layout, so the structures are laid out the same in every model. The
addresses in the process that the user structure holds are declared
far, as the kernel has them: the signal handlers, the trampoline and the
signal stack's base. So is a terminal's output routine, `t_oproc`,
which is far in the medium-model kernel. `signal.h` gives a
`struct sigaltstack` a far base only in the kernel, and marks this with
`__SIGALTSTACK_FAR`. `user.h` checks `__SIGALTSTACK_FAR` rather than
`KERNEL`, because `pstat` defines `KERNEL` to include `user.h` but has
included `signal.h` without it. The kernel's own pointers are near,
as in a small- or medium-model program, so a large-model program could
not read these structures as they are.

`/etc/rc` runs `dev_mkdb`, which makes `/var/run/dev.db`. `devname(3)`
looks up a device's name in that database, for the terminals `ps` shows
and for the swap device. Then `rc` runs `ps -U`, which saves the symbols
`ps` needs in `/var/run/psdatabase`, so that `ps` need not read `/unix`
each time.

`vmstat` and `iostat` read the counts the kernel keeps with `UCB_METER`
([processes](processes.md#counting)). The kernel counts the time spent
in user mode, in system mode and idle, and the number of system calls,
traps, interrupts, context switches, forks and swaps. It also counts the
use of the name cache and each disk's transfers.

`top`, `tracebuf` and `sysctl` are among the tools for measuring the
system ([performance](performance.md)). `tracebuf` prints the kernel's
counts of the disk work its buffers saved, and is as upstream has it.

`top` reads the table of processes through `/dev/kmem`, and each
process's user structure for its times and its name. `top` finds the
user structure as `ps` and `w` do, with a copy of their lookup
(`getu286`). It takes the size of the stack from the user structure,
since a process on the 286 has no `p_ssize`. `top` counts free memory in
the 286's clicks (the kernel's unit of memory), where upstream's `top`
had the PDP-11's 64 bytes written into the code.

`top` draws with `libcurses`, which keeps two copies of the screen, at a
byte a character, where upstream's gave each character room for a
pointer. A window of 200 columns by 80 lines, as `telnet` logs in from,
fits in `top`'s data segment, with little to spare. Unlike `window`,
`top` cannot be built for the large model ([above](#the-large-model)).
`top` reads the kernel's table of processes into its own `struct proc`,
whose pointers are two bytes in the kernel and would be four in a
large-model program.

`sysctl` knows the PDP-11's names under `machdep` for its tape and disk
controllers. Those names are now there only where the machine's `cpu.h`
defines them.

## Grammars: yacc and lex

Several programs have a grammar for `yacc`, among them `awk`, `bc`,
`expr` and `make`, and `awk` also has a scanner for `lex`. The build
makes their C with the tree's own `yacc` and `lex`, not with the build
host's programs of those names, so that the tables and the parser around
them, `yaccpar`, are upstream's. The host's C compiler builds the tree's
`yacc` and `lex` in `obj/host` (`tools/build/host.mk`). They are C from
before the standard, written for machines where a pointer fits in an
`int`. `HUGE` in `yacc`'s `files` and `INTPTR` in `lex` let the build's
copies run on a host where a pointer does not fit.

The system also has `yacc` and `lex` themselves, in `/usr/bin`, with
`yaccpar` in `/usr/share/misc` and `lex`'s drivers in
`/usr/libdata/lex`. `tests/system` has the system's `yacc` and `lex`
make the C of `awk`'s grammar and scanner, which must be byte for byte
what the build's copies made. `liby` and `libln`, the libraries that go
with them, are on the system for the programs its
[compiler](toolchain.md#the-compiler-on-the-system) makes from their
output.

## Small changes for the 286

These programs needed only a change in an `#ifdef i286`:

- `file` knows the system's executables, and describes them as, for
  example, `medium model executable not stripped` or
  `small model set-uid executable not stripped`. `file` still knows the
  PDP-11's executables.
- `strings` looks for strings in an executable's data segments.
- `sort` takes its 32K above the break, because the stack is between
  `end` and the break.
- `patch` keeps the PDP-11's limit of 48K on a file it holds in memory.
  `patch` works on a larger file from a temporary file.
- `strip` ends a file after its last segment and sets the sizes of the
  symbols and their names to zero. With this, `install -s` works.

## Upstream behaviour left as it is

These behaviours may surprise a user, and are as upstream has them:

- The Bourne shell does not redirect a built-in command, so `: >file`
  makes nothing. The Bourne shell writes an empty line when a command in
  a pipeline is killed for writing to a closed pipe, as in
  `yes | sed 1q`. At a terminal the Bourne shell does not leave on
  `exit`, only at the end of the file.
- `awk` does its arithmetic in `float`, so 7919 times 6000 is not exact.
  As in the Seventh Edition, `awk` reads its input even when the program
  is only a `BEGIN`.
- `tr -s` wants both strings, and `tr` drops every NUL it reads.
  `printf` stops at a `\0` in its format.
- `nohup` writes to `nohup.out` even when its output is already a file,
  because its `test -t`, with no number, is true of a file.
- `dd` truncates its output where it starts to write, even when that is
  the standard output, so `dd if=x >>log` empties `log` first.
  `conv=notrunc` stops the truncating.
- `script` sets the terminal's modes as it starts, which discards what
  was typed before its shell's first prompt.
- `spline` writes its points from the last to the first.
- `diff -h` can report too much. Given files of five and six lines that
  differ in the third, it says that the rest of each file was changed.
- `uname -s` is `BSD` and `uname -r` is `2.11`. Root's group is
  `daemon`.

## Each program's notes

These notes say what the port changed in each program, and why.

| Directory | Notes on |
|---|---|
| [`bin`](../usr/src/bin/README.286) | `mail`, `rmail` |
| [`bin/chflags`](../usr/src/bin/chflags/README.286) | `chflags` |
| [`bin/csh`](../usr/src/bin/csh/README.286) | `csh` |
| [`bin/disklabel`](../usr/src/bin/disklabel/README.286) | `disklabel` |
| [`bin/tcsh`](../usr/src/bin/tcsh/README.286) | `tcsh` |
| [`games`](../usr/src/games/README.286) | the games |
| [`libexec/acctd`](../usr/src/libexec/acctd/README.286) | `acctd`, process accounting |
| [`lib/cpp`](../usr/src/lib/cpp/README.286) | `/lib/cpp` |
| [`libexec/identd`](../usr/src/libexec/identd/README.286) | `identd` |
| [`libexec/telnetd`](../usr/src/libexec/telnetd/README.286) | `telnetd` |
| [`local`](../usr/src/local/README.286) | `afio`, `cxref`, `ddd`, `qterm`, `welcome`, `sz`, `rz` |
| [`local/adduser`](../usr/src/local/adduser/README.286) | `adduser` |
| [`local/bench`](../usr/src/local/bench/README.286) | `bench` |
| [`local/gzip`](../usr/src/local/gzip/README.286) | `gzip`, `gunzip` |
| [`local/less`](../usr/src/local/less/README.286) | `less` |
| [`local/mtools`](../usr/src/local/mtools/README.286) | `mtools` |
| [`local/sudo`](../usr/src/local/sudo/README.286) | `sudo`, `visudo` |
| [`local/tinyirc`](../usr/src/local/tinyirc/README.286) | `tinyirc` |
| [`local/unfsd`](../usr/src/local/unfsd/README.286) | `unfsd`, `portmap` |
| [`local/uweb`](../usr/src/local/uweb/README.286) | `uweb` |
| [`local/ve`](../usr/src/local/ve/README.286) | `ve` |
| [`local/wget`](../usr/src/local/wget/README.286) | `wget` |
| [`man`](../usr/src/man/README.286) | the manual, `man`, `whatis` |
| [`new/ansi`](../usr/src/new/ansi/README.286) | `ansitape`, `vmsprep` |
| [`new/jove`](../usr/src/new/jove/README.286) | `jove` |
| [`new/kermit5.188`](../usr/src/new/kermit5.188/README.286) | `kermit` |
| [`new/nntp`](../usr/src/new/nntp/README.286) | `nntpd` |
| [`new/rcs`](../usr/src/new/rcs/README.286) | RCS |
| [`new/rn`](../usr/src/new/rn/README.286) | `rn`, `inews` |
| [`sbin/dcheck`](../usr/src/sbin/dcheck/README.286) | `dcheck` |
| [`sbin/dmesg`](../usr/src/sbin/dmesg/README.286) | `dmesg` |
| [`sbin/dump`](../usr/src/sbin/dump/README.286) | `dump`, `rdump` |
| [`sbin/fsck`](../usr/src/sbin/fsck/README.286) | `fsck` |
| [`sbin/mount_nfs`](../usr/src/sbin/mount_nfs/README.286) | `mount_nfs`, the NFS client |
| [`sbin/restor`](../usr/src/sbin/restor/README.286) | `restor` |
| [`share/zoneinfo`](../usr/src/share/zoneinfo/README.286) | the time zone files |
| [`ucb`](../usr/src/ucb/README.286) | `gcore` |
| [`ucb/compress`](../usr/src/ucb/compress/README.286) | `compress` |
| [`ucb/ex`](../usr/src/ucb/ex/README.286) | `ex`, `vi` |
| [`ucb/Mail`](../usr/src/ucb/Mail/README.286) | `Mail` |
| [`ucb/pascal`](../usr/src/ucb/pascal/README.286) | Pascal: `pi`, `px`, `pxp` |
| [`ucb/rdist`](../usr/src/ucb/rdist/README.286) | `rdist` |
| [`ucb/sendbug`](../usr/src/ucb/sendbug/README.286) | `sendbug` |
| [`ucb/tn3270`](../usr/src/ucb/tn3270/README.286) | `tn3270` |
| [`ucb/window`](../usr/src/ucb/window/README.286) | `window` |
| [`usr.bin/at`](../usr/src/usr.bin/at/README.286) | `at`, `atrun` |
| [`usr.bin/diction`](../usr/src/usr.bin/diction/README.286) | `diction`, `style` |
| [`usr.bin/eqn`](../usr/src/usr.bin/eqn/README.286) | `eqn`, `neqn` |
| [`usr.bin/f77`](../usr/src/usr.bin/f77/README.286) | Fortran: `f77`, `efl`, `ratfor`, `struct` |
| [`usr.bin/fstat`](../usr/src/usr.bin/fstat/README.286) | `fstat` |
| [`usr.bin/plot`](../usr/src/usr.bin/plot/README.286) | `plot`, `graph`, `libplot` |
| [`usr.bin/refer`](../usr/src/usr.bin/refer/README.286) | `refer` |
| [`usr.bin/roff`](../usr/src/usr.bin/roff/README.286) | `nroff`, `troff` |
| [`usr.bin/spell`](../usr/src/usr.bin/spell/README.286) | `spell` |
| [`usr.bin/tbl`](../usr/src/usr.bin/tbl/README.286) | `tbl` |
| [`usr.bin/tip`](../usr/src/usr.bin/tip/README.286) | `tip`, `cu` |
| [`usr.bin/uucp`](../usr/src/usr.bin/uucp/README.286) | UUCP |
| [`usr.lib/libmp`](../usr/src/usr.lib/libmp/README.286) | `libmp` |
| [`usr.sbin/cron`](../usr/src/usr.sbin/cron/README.286) | `cron` |
| [`usr.sbin/lpr`](../usr/src/usr.sbin/lpr/README.286) | `lpr`, `lpd` |
| [`usr.sbin/named`](../usr/src/usr.sbin/named/README.286) | `named` |
| [`usr.sbin/sendmail`](../usr/src/usr.sbin/sendmail/README.286) | `sendmail` and the mail system |
| [`usr.sbin/sendmail.MX`](../usr/src/usr.sbin/sendmail.MX/README.286) | `sendmail.MX` |
| [`usr.sbin/syslogd`](../usr/src/usr.sbin/syslogd/README.286) | `syslogd` |
| [`usr.sbin/trpt`](../usr/src/usr.sbin/trpt/README.286) | `trpt` |
