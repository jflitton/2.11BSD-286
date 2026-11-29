# The C library and programs

How the system's programs are built for the 286, and what the tree's code
needed to build and run here. All of it runs in the emulator under
`tests/libc` and `tests/system`. `tests/system` boots the system from a
hard disk to multi-user mode, then logs in on a serial port and on the
console's screens.

## Upstream's programs, and newer ones

The programs are upstream's, kept as 2.11BSD has them, so that each one
behaves as its manual page says and the system can still be used to
learn 2.11BSD. The port changes them only for what it needs:

- bug fixes, most of them for an assumption that a 16-bit `int` breaks
  ([what the PDP-11 let programs
  assume](#what-the-pdp-11-let-programs-assume));
- what this compiler needs ([below](#what-this-compiler-needed));
- the settings that upstream leaves to each machine, such as the sizes
  of `ex`'s buffers in `ex_tune.h`, which already differ between the
  PDP-11 and the VAX.

This system sets up its own configuration and data: the termcap, `/etc`
and root's files.

Behaviour that users now expect, and that upstream's programs lack, goes
in separate programs of the port's own. These sit beside upstream's
programs rather than replacing them, so both are there. They are kept
where 2.11BSD keeps a site's own programs. Each has a directory in
`usr/src/local` with its own Makefile, which installs the program in
`/usr/local`, and each has a manual page in `/usr/local/man`. `man`
searches that directory after `/usr/man` and `/usr/new/man`. As in
upstream, the csh's `path` includes `/usr/local`. Root's `.profile`
includes it too, last, where upstream's leaves it out, so root runs
these programs by name, such as `adduser`. `usr/src/local/Makefile`
builds them, along with the other programs in its `SUBDIR` list.

The first is `adduser`. In 2.11BSD, `adduser(8)` is only a manual page
that says how to add a user by hand. This `adduser`:

- asks for the login name, full name, group, other groups, shell, home
  directory and uid, and offers `staff`, no other groups, `/bin/tcsh`,
  `/home/name` and the lowest uid from 100 up that is not in use;
- has upstream's `chpass -a` add the entry, so that the password file is
  locked and its database rebuilt, as `vipw` does;
- adds the user to each of the other groups' lists of members in
  `/etc/group`. `su` lets only the members of group 0, `wheel`, become
  root; a user whose own group is `wheel` is not one of them. The new
  file is written as `/etc/group.tmp` and renamed. If that file is there
  already, another `adduser` may be changing `/etc/group`, so this one
  leaves it alone and says to add the user by hand;
- makes the home directory, with copies of the files in `/usr/skel`,
  all owned by the user;
- runs `passwd`.

The entry is added with the password `*`, which no password matches, so
the account cannot be used until `passwd` has given it one. `adduser` is
written in C rather than as a shell script, because the Bourne shell has
no arithmetic for finding a free uid, and would run `expr` for each sum.

The second is `bench`, a benchmark; 2.11BSD has none. It has 18 tests.
Each does a fixed amount of one kind of work, timed by the system's
clock. The tests exercise the processor, system calls, pipes, `fork` and
`exec`, the file system, a pseudo-terminal, TCP, and users logged in by
telnet ([performance](performance.md)).

The third is `ve`, an editor in the style of `vim`, installed beside
`vi` ([below](#ve)). It differs from `vi` in these ways:

- `ve` fills a window of any size. `vi` refuses a window bigger than its
  copy of the screen ("Screen too large for internal buffer").
- `ve` edits files that are megabytes long. `vi` has room for 10,000
  lines.
- In `ve`, Home and End go to the start and end of the line. `vi`'s Home
  goes to the top of the screen, and `vi` does not know End.
- In `ve`, Page Up, Page Down, Delete and Insert work without a `.exrc`.
- `ve` knows the cursor keys in insert mode too.

## Building

```sh
. tools/env.sh
make -C usr/src                 # the libraries, the programs and the
                                # manual, by their Makefiles
make -C usr/src root            # the same, and obj/root/root.fs, a root
                                # file system
make -C usr/src root STRIP=no   # the same, the programs with their symbols
```

The root file system needs the kernel and `/boot` to be built first
(`usr/src/sys/PC`, `usr/src/sys/i286stand`).

`tools/cc` is the cross build's `cc`. It compiles each `.c` file with
`tools/cc286` and assembles each `.s` file with NASM. It links the
result with `crt0.o` first and `libc.lib` last, then converts it to the
system's format with `tools/ne2aout.py`. It takes `-c`, `-o`, `-D`,
`-I`, `-U`, `-L`, `-l`, `-s` and `-stack N`, and `-E`, which writes the
preprocessor's output for each file. It ignores the PDP-11's `-i` and
`-n`.

`-mm` makes a medium-model program, `-ml` a large-model one, and `-ms`,
the default, a small-model one ([memory model](memory-model.md)). In the
medium model, code is far and in as many segments as it needs, where the
PDP-11 would use overlays. Data is as in the small model: near, in one
segment. In the large model the data is far too
([below](#the-large-model)). Each model has its own library. The system
has them in `/lib`, `/lib/m` and `/lib/l`. The copies in `obj/lib/s`,
`obj/lib/m` and `obj/lib/l` are used only by `tools/cc`. The linker
would accept object files of different models together without
complaint, and the program would then fail as it ran. So `tools/cc`
reads the model that the compiler records in each object file and
library, and refuses a mixture. The linker packs the code of a
medium-model program into segments of nearly 64K; `-packcode N` limits
them to N bytes.

The programs are built by upstream's own Makefiles, as the system builds
them with `make build` ([the system makes itself](self-hosting.md)). A
medium-model program has `-mm` in its Makefile's flags, and a
large-model one has `-ml`. On the machine where the system is built, the
Makefiles are run by that machine's `make`, with versions of the
system's commands written for that machine (`tools/build`), in a copy of
`usr/src` in `obj/nbuild`. The commands' output is in `obj/nbuild/log`.
`obj/nbuild/sources` records what each command compiled, where and how.
`usr.lib`'s Makefiles build `libutil`, `libtermcap`, `libm`,
`libcurses`, `libdbm`, `libln` and the other libraries for each model,
in `/usr/lib`, `/usr/lib/m` and `/usr/lib/l`, and `libwrap` for `tcpd`.
The build also needs a C compiler for the machine it runs on: `cc`,
unless `HOSTCC` names another. The build uses it to compile the system's
compiler and the tree's `yacc`, `lex` and `nroff`
([grammars](#grammars-yacc-and-lex)), which it runs on that machine.

So far eleven programs are medium-model, and UUCP's programs are too:

- `csh`, `ex` and `tcsh`, described here;
- `sendmail` ([mail](#mail));
- `jove` ([below](#less-jove-and-tip));
- `kermit` and `rn` ([below](#kermit-rn-and-inews));
- the games `hack`, `phantasia`, `rogue` and `warp` ([games](#games));
- `uucico` and the rest of UUCP ([UUCP](#uucp)).

On the PDP-11, `csh` was linked with two overlays. Here its 67K of code
is in two segments. Its data segment has 11K of data and 8K of stack,
which leaves about 45K for its heap.

`ex`, which is also `vi`, had two overlays as well. Its 82K of code is
in two segments, and its data segment has 35K of data and 8K of stack.
That leaves about 21K for the table of lines, at two bytes a line: room
for 10,000 lines. Of the data, 16K is `vi`'s copy of the screen, three
times the PDP-11's 5,600 bytes, because a window that `telnet` logs in
from is often far bigger than a terminal was. The copy has room for 200
columns by 80 lines, and the widest window `vi` takes is 256 columns.
`vi` refuses a bigger window, as upstream's does, with "Screen too large
for internal buffer".

As on the PDP-11, `ex`'s error messages are kept in
`/usr/share/misc/exstrings`, not in its data. As its Makefile directs,
`mkstr` takes each message out of a copy of the C source and puts the
message's offset in that file in its place, and `xstr` gathers the other
strings into one array. `/usr/share/misc/termcap` is upstream's, with
the commonest terminals moved to the front. The termcap's Makefile has
`ex` move them, and `tools/mktermcap.py` runs the same editor commands.

`vi` learns the arrow keys and Home from the termcap, and maps Home to
`H`, the top of the screen. Upstream's xterm entry did not give Home; it
does now. Root's `.exrc` (`usr/src/etc/root`) uses `vi`'s own `map` to
map these keys, with the sequences that an xterm and the console's
screens send:

- End to `L`, the bottom of the screen;
- Page Up and Page Down to ^B and ^F;
- Delete to `x`;
- Insert to `i`.

Without such maps, those keys' escape sequences are read as commands to
`vi`: Home and End open a line, and Delete and the page keys change the
case of a character.

`tcsh` had seven overlays. Its 143K of code is in three segments. Its
data segment has 27K of data and 8K of stack, which leaves about 29K for
its heap. `tcsh`'s own `mkprstr` moves the format of each `xprintf` out
of the C source into `/etc/tcsh6.00strgs` (5.8K), and turns the call
into a call to `mkprintf`, which reads the format from that file. As its
Makefile directs, `xstr` takes its other strings. The Makefile also
makes three of its headers from its C source. One of them, `sh.err.h`,
holds the 16-bit flags of its error numbers, which the Makefile selects
with `unifdef`, now with `-Di286` where it had `-Dpdp11`.

## The library

The C library is the tree's portable C, as `lib/libc`'s Makefiles list
it, with `lib/libc/i286` in place of `lib/libc/pdp`. It is built three
times, once for each model:

- the C is compiled with `-ms`, `-mm` or `-ml`;
- the assembly is assembled with `-DFAR` for the medium and large
  models, and with `-DFARDATA` for the large model (`crt/DEFS.inc` gives
  the return, the call and where the arguments start);
- the stubs are made for that model.

On the system, upstream's `lib/libc` Makefiles build it ([the system
makes itself](self-hosting.md#upstreams-makefiles)). On the machine
where the system is built, `lib/libc/i286/GNUmakefile` builds it, from
the same files in the same order.

| | |
|---|---|
| `csu/crt0.s` | start-up code: `main(argc, argv, envp)`, `environ`, `__progname`, and where the break is, which the kernel passes in BX. The first bytes of the data segment are left unused, so that nothing has the address of a null pointer. |
| `sys/syscalls.tab` | one line for each system call. `mkstubs` (`sys/mkstubs.c`, compiled wherever the library is built: on the machine where the system is built, or on the system) writes a stub for each call, each in its own object file, so that a program gets only the calls it makes. The Makefile has `mkstubs` check each line against the kernel's own table (`sys/sys/init_sysent.c`): each stub must pass as many words as the kernel takes. |
| `sys/*.c`, `sigtramp.s` | the calls that need more than a stub: `brk` and `sbrk`; `execl`, `execle`, `execv`; `setlogin`; `sigaction`, with the trampoline that it passes to the kernel (the handler is passed as a far address, and in the small model the library adds CS); `readv` and `writev`, `sigaltstack` and `sigstack`, whose structures hold pointers that are far in the kernel and near in a small- or medium-model program. |
| `gen/setjmp.s` | `setjmp`, `longjmp`, `_setjmp`, `_longjmp`. A `jmp_buf` is a `struct sigcontext`, 17 words here (`setjmp.h`). `longjmp` has the kernel resume the saved context with `sigreturn`, which restores the signal mask and every register at once. In the medium model the context's CS is the segment of the return address. |
| `gen/ldexp.s`, `modf.s` | using the 287 |
| `gen/strcmp.s`, `strncmp.s`, `strcpy.s`, `strlen.s`, `index.s`, `memcpy.s` | the string routines that a profiled compile spent its time in, written with the 286's string instructions: `REPNE SCASB` finds the end of a string and `REP MOVSW` copies. Each is one file for all three models, using `crt/DEFS.inc`'s macros for a pointer argument. |
| `net/htons.s` | byte order conversion |
| `crt/` | the routines compiled code calls for 32-bit arithmetic ([the ABI notes](abi.md)) |
| `csu/mon.c`, `mcount.s`; `crt0.s` with `MCRT0` | profiling, for the small model: the monitor, and `mcrt0.o` ([below](#profiling)) |

The other routines that `lib/libc/pdp/gen` has in assembly (`strcat`,
`bcopy` and the like, and `frexp`) come from the C in `lib/libc/gen`
that the assembly replaced. `lib/libc/pdp/gen`'s `atof.c`, `ecvt.c` and
`setjmperr.c` are used as they are, except that `atof` now takes a
number to be 0 only below 10 to the -308th, the smallest 287 double. The
limit was `math.h`'s `LOGHUGE`, the PDP-11's 39, so `1e-300` was read as
0 (`tests/fortran`'s `DOUBLE IF`).

Left out:

- `gen/fakcu.c`, an empty `_cleanup` for `exit` to call in a program
  without stdio. It relies on the order of the PDP-11's library, which
  `ld` reads in one pass. This linker took it in place of stdio's
  `_cleanup`, so output was not flushed at exit. Every program now has
  stdio's `_cleanup`, about 650 bytes.
- `stdio/fpfcom.c`, the version of printf's floating point for a program
  that uses none. The PDP-11's compiler marks a program that uses
  floating point with a reference to `fltused`, which brings in the real
  `stdio/pfcom.c`. This compiler makes no such mark, so every program
  that formats output has the real one, about 2K.
- `recvmsg` and `sendmsg`. Their structures need converting, and their
  kernel side is not written.
- The PDP-11's `compat-2.9`.

`nlist` is in the library, and reads this system's format ([programs
that read the kernel](#programs-that-read-the-kernel)).

`fseek` has 4.4BSD's optimisation back; upstream took it out because it
was of no use on the PDP-11. A seek within the data a stream has already
read moves within its buffer, and a seek beyond that data reads the
block it lands in. Before, each seek threw the buffer away and read it
again. `nlist` seeks to each symbol's name, and `w`, `vmstat` and `top`
spent two seconds or more in the kernel finding a few symbols. `w` now
takes 0.7 seconds, where it took 3. Upstream's `fseek` also left the
flag of an `ungetc`'d character set, so the first read after the seek
returned what had been in the buffer before the seek.

`printf` and the related functions output each character with `fputc`.
On an unbuffered stream, as `stderr` is, each `fputc` was a `write` of
its own, so `getpass`'s `Password:` came through `telnet` one character
per packet. Now, as 4.3BSD's `fprintf` and 4.4BSD's `__sbprintf` did,
output to such a stream is formatted into a buffer and written at once.

As on the PDP-11, the system's error messages are in `/etc/syserrlst`,
not in each program's data. `tools/mkerrlst.py` makes the file from
`usr.lib/liberrlst/errlst.c`.

Headers changed for the 286:

- `float.h` is new, for the 287 (`sys/i286/float.h`).
- `setjmp.h` sets the size of a `jmp_buf`.
- `stdlib.h` makes `alloca` inline. The compiler handles it by restoring
  the stack pointer from the frame pointer.
- `netinet/ip.h`, `netinet/tcp.h` and `arpa/nameser.h` list the 286
  among the little-endian machines.

## What this compiler needed

**Common storage.** Old C declares variables in headers without
`extern`, so every file that includes the header defines them. It relies
on the linker to merge each name into one variable, with the value from
whichever file gives it one. Open Watcom makes each uninitialized
variable an ordinary definition, and the linker keeps the first one it
meets. In the shell, that first one was an empty copy of its table of
character classes.

`tools/commonize.py` rewrites each object file as it is compiled (in
`tools/cc`, and in the library's Makefile). Every public variable
without a value becomes an OMF communal, which the linker merges with
the other definitions of that name and with the one that has a value.
The compiler refers even to a file's own variables through the file's
list of external names, so moving the name moves every reference. After
this, a variable that is still defined twice is an error at link time.

What is left in the file's `_BSS` is its static variables. They are
moved down to the start of `_BSS`, and `_BSS` is made only as long as
they need. Otherwise every file would keep room for every variable its
headers define. In `csh`, whose `sh.h` defines 1.3K of variables and is
included by 19 files, that was 28K of the 64K data segment. In the
shell's data segment it was 6K. The compiler refers to a static variable
by name too, or, for one declared in a function, by its offset in
`_BSS`, which is stored in the instruction or data that holds the
reference. That offset is changed as the variable moves.

The kernel is linked without communals. The headers it shares with
programs now declare its variables `extern` where upstream's headers
defined them, and each variable is defined once in the kernel. A program
that relied on a header for a variable of its own now defines the
variable itself: `netstat` read the kernel's count of open files into
the `nfile` that `sys/file.h` gave it.

**Its own keywords.** Old programs use `inline`, `near`, `far`,
`interrupt` and others as names. In this compiler `inline` is a keyword,
and the rest are macros that the compiler predefines; `tools/cc`
undefines and renames them. Where the system's headers mean the
keywords, they write them with two leading underscores. `_leave`,
`_try`, `_except` and `_finally` are predefined too, for the compiler's
exception handling, and are undefined the same way. `curses.h` has a
member `_leave`, so no program that included it compiled.

**Strictness.** The compiler rejects these as errors:

- an old-style definition that disagrees with a prototype, even if only
  in a `const` or in a parameter narrower than an `int`;
- a call whose number or types of arguments disagree with an old-style
  definition anywhere in the file, before the call or after it;
- a function that is used before it is declared `void`, and then defined
  as `void`. `sa`'s `usage` was one; it is now declared first.

The usual case of the second kind is a function such as
`fatal(status, fmt, a)` called with more or fewer arguments, as in
`chown`, or `fsck`'s `errexit`, `pfatal` and `pwarn`. Those became
variadic, using `vfprintf` or `vprintf`, and `csh`'s `error` became
variadic with a `vprintf` of its own. `ex`'s `error` takes a message and
sometimes one argument, an `int` or a pointer, so it is variadic too.
Where the calls only left out trailing arguments that go unused, as in
`csh`'s `search` and `execute`, `telnet`'s `printoption` and `dosynch`,
and `find`'s `cpio`, the calls now pass them. `telnet`'s `call`, which
walks its arguments up to the null that ends them, is variadic. `mkfs`
passes a block of inodes to routines that take a `char *`, and now casts
it.

A few of the disagreements were real bugs on any 16-bit machine,
including the PDP-11:

- `dd` passed an `int` where `number()` takes a `long`.
- The XNS address parser passed an `int` where `cvtbase()` takes a
  `long`.
- `srandom` was defined with a `long` and declared with an `unsigned`.

`ex`'s `cerror`, which reports a bad regular expression, had a real bug
of its own on the PDP-11. It took the message as a string, but `mkstr`
gives it the message's offset in the file of messages. It printed that
offset with `"%s"`, which printed whatever was at that address in its
data. It now passes the offset on to `error`, as the other callers do.

The compiler also treats any macro named `va_start` as its own variadic
one, and refuses it in a function not declared with `...`. So a
function written with `varargs.h`, whose `va_alist` is an ordinary
parameter, is rewritten with `stdarg.h`. `ex`'s `printf` was the first.
`jove`'s sixteen such functions, for its messages, its prompts and the
commands it runs, are rewritten too.

**Prototypes.** Code written for both old and standard compilers, as
`tcsh` is, declares its functions with `__P((...))`. That keeps the
prototype where `__STDC__` is true and drops it for the PDP-11's
compiler. This compiler defines `__STDC__`, so the prototypes are kept,
and the compiler holds code to them, which the PDP-11's never did. Three
of `tcsh`'s signal handlers were declared to take no arguments, and the
compiler will not pass a function of that type to `signal`, whose
prototype takes a `void (*)(int)`. They are now declared with the `int`.
`tcsh`'s `qsort` of `~user` names now casts its comparison function, as
its other `qsort`s do, and so does `ps`'s `qsort` of the kernel's wait
channels.

**PCC's member names.** PCC let a structure member's name be used with a
pointer to any structure, and the Bourne shell reaches every kind of
parse-tree node through one pointer type. The shell's proforma node now
holds each kind's members at their own offsets, in anonymous structures
within a union (`bin/sh/mode.h`). The shell's few other such uses have
casts.

## What the PDP-11 let programs assume

- **That address 0 can be read.** `getty` passed 0 as the buffer of an
  `ioctl` that reads an `int`. It now passes a pointer to a zero.
- **That the heap begins at `end`.** On the 286 a program's stack lies
  between its data and the break ([processes](processes.md)). The shell
  started its arena at `end`, and so on top of its stack; it now starts
  at the break. `csh` frees only memory between `end` and its stack, to
  pass over strings in its data and on its stack, and here that would
  free nothing. On the 286 it frees memory above where the break started
  (`_minbrk`). Upstream's `c2` also takes the heap to start at `end`;
  the 286's `c2` (`usr/src/lib/c2/i286`) gets its space from `malloc`.
  `sendmail` freezes the memory from `end` to the break. Here that is
  the BSS and the heap with the stack between them, so it writes the two
  separately ([mail](#mail)).
- **That `printf` can be written in PDP-11 assembly.** `csh` prints
  through its own `putchar`, with the formats of `doprnt11.s`. On the
  286 that code is in C, in `bin/csh/printf.c`.
- **That the network calls exist.** In a kernel without networking they
  end a process with SIGSYS. `syslog` has a fallback for that: it writes
  to `/usr/adm/messages` and then to the console. The fallback was for
  the PDP-11 only, and now applies to the 286 too. With the network
  compiled in, as it is now, `syslog` gets its socket and sends to
  `syslogd` at `/dev/log`. It writes to the console itself only if
  `syslogd` is not running.
- **That the year begins with 19.** `chpass` showed a year as `19`
  followed by the years since 1900, so 2026 appeared as 19126, which it
  could not read back. It now shows the whole year.
- **That the password database exists.** With only the flat
  `master.passwd`, `getpwent` took the password from the start of the
  file, so root's password was "root". That code was meant for the ndbm
  files, where the password's place holds an offset, and it is now used
  only for them.
- **That only the PDP-11 has a 16-bit `int`.** The tree's `#ifdef pdp11`
  sometimes means that, and its other branch was written for a 32-bit
  `int`. `rand` returned its generator's low 16 bits, which are the
  least random and are negative half the time, although `RAND_MAX` is
  0x7fff. `rand` now takes the PDP-11's branch, as `syslog` does. So
  does `valloc`, since a page boundary means no more in a segment than
  it does on the PDP-11. So do `csh`'s allocator, its limit on the
  number of words a pattern expands to, and its printing of the most
  negative `int`. `csh`'s `time` leaves out the PDP-11's count of overlay
  changes. `tcsh` has the same changes. It also takes the PDP-11's
  flags for its error numbers, its smaller buffers for the terminal and
  the line editor, a `long` for the milliseconds `time` prints, and the
  freeing of every word of a pattern's expansion, not only the list.
  Its `$HOSTTYPE` is `i286`. Its `SIGN_EXTEND_CHAR` was written for a
  32-bit `int`. With 16 bits, `0xffffff00` is a `long`, so the result
  was never negative, and `$<` did not stop at a byte with its high bit
  set. `ifconfig` gave its `NEXTARG` the 32-bit branch's value, which a
  16-bit `int` cuts short, so `netmask`, `metric`, `broadcast` and
  `ipdst` never took the argument that follows them. `route` printed an
  address as four `long`s with a `%u` that takes an `int`; the PDP-11's
  branch casts them. `telnetd` passed a 0 where `lmode` takes a `long`,
  a bug on any 16-bit machine. `ping` worked out its average time in
  microseconds in an `int`, which at 16 bits holds only up to 32 ms. The
  programs have many more such conditionals, to be read as each program
  is built.
- **That `/etc/autoconfig` exists.** On the PDP-11, `init` runs it to
  find the devices. This kernel finds its own devices, and `init` no
  longer runs it.

The kernel changed for one of these: `execve` makes room for the
arguments and environment above the program's stack, so the stack size
a program is linked with is all its own (8K by default).

## Before a program is built

`tools/preflight.py` examines a program, given as a C file or a
directory of C files, and reports what the two sections above suggest
it will need. It is run over a batch of programs before any of them is
built, to see which need nothing, which need what, and which hide a bug
that no build will show. It reports:

- **What the compiler rejects**, counted by kind, with what each kind
  has usually needed.
- **Calls that disagree across files.** The compiler checks calls
  against an old-style definition's arguments only within one file.
  Between files, and between a program and the library, the PDP-11 had
  `lint`, which this tree does not include. The script has the compiler
  do the check. First it appends to each file a call to every function
  the file defines, with a structure for every argument, and reads the
  parameter types out of the compiler's complaints, with typedefs
  resolved. Then it compiles each file again, with an empty definition
  appended for every function that the file calls and another file
  defines, taking arguments of those sizes. The compiler then checks the
  file's own calls against those definitions. The library's functions
  are worked out the same way from its sources, once, and the system
  calls' from `sys/syscalls.tab`. A function with a prototype in scope
  is left alone, since the compiler converts its arguments. The results
  are sorted by how much they matter: a *wrong size* (an `int` where a
  `long` is taken, or a function returning a `long` that the caller
  never declared and whose result it uses) is a bug on the PDP-11 too; a
  different *count* needs reading; an `int` for a pointer is the same
  size, and is only counted.
- **Traps**: lines that match something that has gone wrong before: a
  conditional on the machine, the kernel's memory, an executable's
  header, `varargs.h`, the break and `end`, a null pointer passed to
  `ioctl`, a year after "19", an allocation of a bare count. This is a
  list for a person to read.
- **A trial build**: if every file compiles, the program is linked with
  whichever libraries it turns out to need, as small model and then as
  medium. That reports the names the libraries lack, names defined
  twice, the program's size, and the functions with 1K or more of local
  variables, which matter with the 8K stack.

`tests/preflight` runs it on two files that contain one of each thing
it looks for across files, and calls that are correct.

Its first run was over the 182 programs and directories of `bin`,
`usr.bin`, `ucb`, `sbin`, `usr.sbin` and `libexec` that were not built
then. It took ten seconds. It found that 118 compile as they are, and
103 of those link; 33 more have five errors or fewer. It found 60 calls
of the wrong size in 15 programs:

- `lseek` given an `unsigned` offset in `trpt` and `trsp`, and its
  result taken as an `int` in `lpr` and `ftpd`;
- `inet_addr` undeclared in `tftp`;
- a `long` for `getpwuid` in `id`;
- an `int` for `ntohl` in `routed`.

It found `socket`, `bind` and `connect` called with one argument too
few, in `whois` and others written before those calls took a length. It
found that `shutdown` defines its own `warn` beside the library's. It
does not look into subdirectories, so `sendmail`, `named` and the like
are given to it as their own directories.

It was also run over the 94 programs that were built then, each with the
sources and flags that the port's own Makefile then gave it. It agreed
with the build that all of them compile and link, and it found what the
build could not:

- `dd` called `gettimeofday` with one argument, so the kernel was given
  whatever lay above it on the stack as the place to put the time zone.
- `netstat`'s `plural` took an `int` and was given a `long` 135 times.
  That reads the low half here, and the high half on the PDP-11, where
  every count was plural.
- The shell and `w` compared `lseek`'s result as an `int` without
  declaring it.
- `test` gave `isatty` a `long`.
- `bc` left with `exit()`, and so with whatever status the stack held.

Those are fixed. What it still lists for those programs needs reading,
but is not wrong:

- functions that take their arguments by address, as `tcsh`'s
  `mkprintf` does;
- functions called with trailing arguments left off, as in `ex` and
  `csh`;
- `sethostid`, which `unistd.h` declares as an `int` and the library
  defines as a `long`; it returns 0 or -1 either way.

## Programs that read the kernel

`ps`, `w` (which is also `uptime`), `pstat`, `vmstat`, `iostat`,
`netstat`, `arp` and `route -f` read the kernel's tables as they do on
the PDP-11. Each finds a table by its name in `/unix` with `nlist`, and
reads it through `/dev/kmem`. `ps` and `w` also read a process's user
structure and arguments through `/dev/mem` and the swap device. As
upstream installs them, they run with group `kmem`, the group of those
devices and of the swap partitions. `install` gives them that group. On
the machine where the system is built, `install` records the group for
the root file system (`tools/build/install.py`), and `tools/mkfs.py`
gives a file a group when the file's mode in the list it is given is
followed by one, as in `2755:2`.

`nlist` is upstream's `gen/nlist.c`, reading this system's format
([executable format](executable-format.md)). `sys/exec.h` has a
`struct xexec`: the header, followed by the table of segments, in place
of the PDP-11's table of overlays. `N_SYMOFF` and `N_STROFF` in
`a.out.h` add up the segments' sizes from it
(`lib/libc/i286/gen/nsym.c`). `ps` has its own copy of `nlist`, which
uses the same headers. A symbol's value is its segment, in `n_ovly`, and
its offset in that segment.

An offset in `/dev/kmem` is formed as a far pointer is: the kernel
segment's number in the high 16 bits, counting from 1 as the executable
does, and the offset within that segment in the low 16 bits. So a
symbol's `n_ovly` and `n_value` together say where to read it. Segment 0
is the kernel's data segment, so an offset below 64K is an address in
that segment, as on the PDP-11, and a program that knows only `n_value`
reads what is there. Most of the kernel's tables are in that segment.
The tables of every process's segments (`pseg`) are in a segment of
their own, and the network's variables and mbufs are in another. Code
can be read through `/dev/kmem` but not written.

On the PDP-11, `ps` works out a process's user structure and stack from
`p_addr`, `p_daddr` and `p_saddr`. On the 286 it reads the kernel's
tables instead ([processes](processes.md)):

- While the process occupies one of the kernel's slots, as `slotproc`
  says, the user structure is in that slot. Otherwise it is at
  `p_addr`. It stays in memory when the process is swapped out.
- The arguments are at the top of the stack, in the segment that
  `u_dseg` names, between the data and the break.
- `pseg` says where that segment is, in memory or on the swap device.

That lookup is a separate function in `ps`, `getu286`, and `w` has a
copy of it. So `w` also needs `nlist` and `/dev/kmem`, which upstream's
`w` does not.

The top of the stack is laid out as on the PDP-11, with a zero word and
the strings below it, so `ps` finds the arguments the same way. `ps`
shows what a program has written over its own arguments: an interactive
`csh` writes `-` over the first letter of its name, as upstream's does,
and `init` blanks its second argument. `ps` takes the names of wait
channels from the kernel's data segment only, since a wait channel is an
address in that segment.

On the PDP-11 the network has an address space of its own, which
`netstat`, `arp` and `route -f` reach at an address the kernel gives
them (`_netdata`). On the 286 the network's pointers are offsets in the
network's own data segment. These programs reach them with that
segment's number in the high 16 bits (the number the symbols give for
the network's variables), and otherwise follow the PDP-11's path through
their code.

`pstat` lists a process's slot and the size of all its own segments,
where the PDP-11's `pstat` lists the addresses and sizes of its data and
stack. Its `-u` takes a process's `p_addr`, as `ps -l` shows it, and
reads the user structure from the process's slot if the process
occupies one. It prints the 286's fields in place of the PDP-11's
segmentation registers, overlays and FP11, and shows the addresses in
the process in hexadecimal, as selector and offset. It lists the
console's terminals and the serial ports; the kernel keeps their counts
for it (`ncons`, `ncom`), as the PDP-11's kernel does for its own lines.
It shows the maps of memory and of the swap area in kilobytes by
shifting right. The PDP-11's `pstat` shifts left by a negative count,
which the PDP-11's `ash` takes as a shift right and the 286 does not.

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
([processes](processes.md#counting)): the time spent in user mode, in
system mode and idle; the system calls, traps, interrupts and context
switches; forks, swaps, the name cache, and each disk's transfers.

`top`, `tracebuf` and `sysctl` came with the tools for measuring the
system ([performance](performance.md)). `tracebuf` prints the kernel's
counts of the disk work its buffers saved, and is as upstream has it.
`top` reads the table of processes through `/dev/kmem`, and each
process's user structure for its times and its name. It finds the user
structure as `ps` and `w` do, with a copy of their lookup (`getu286`).
It takes the size of the stack from the user structure, since a process
here has no `p_ssize`. It counts free memory in this machine's clicks,
where it had the PDP-11's 64 bytes written into the code. Three things
in it were wrong on any machine, and are fixed:

- It kept the addresses of the kernel's tables in an `int` and widened
  that to seek to them, so a table in the upper half of the kernel's
  data, as the table of processes is here, was sought at a negative
  offset.
- It adjusted `argc` and `argv` inside the loop that reads its options,
  so only the first option given was taken.
- It passed the table of processes to its own `readat` as the wrong type
  of pointer, and passed its comparison function to `qsort` as the wrong
  type too.

`top` draws with `libcurses`, which keeps two copies of the screen. It
gave each line of a copy room for as many pointers as the line has
characters, though a line holds characters, a byte each. In a window of
200 columns by 80 lines that `telnet` logs in from, those copies were
bigger than `top`'s data segment. The first allocation to find no room
failed with a message about something else
(`/var/run/dev: Cannot allocate memory`). At a byte a character, that
window fits, with little to spare. `top` cannot be built for the large
model, as `window` is ([below](#the-large-model)), because it reads the
kernel's table of processes into its own `struct proc`, whose pointers
are two bytes in the kernel and would be four in a large-model program.

`sysctl` knows the PDP-11's names under `machdep` for its tape and disk
controllers; those names are now there only where the machine's `cpu.h`
defines them. Given several names, it printed the first one once for
each, because it called `parse(*argv, 1)` in a loop that never moved
`argv`.

## The log, and what the clock runs

`syslogd` is upstream's, unchanged. Messages reach it from three places:

- programs send theirs to the Unix-domain datagram socket that it binds
  as `/dev/log`;
- other machines send theirs to UDP port 514;
- it reads the kernel's from `/dev/klog`: everything the kernel has
  printed since `/dev/klog` was last read, so the boot messages are the
  first lines of the log.

`/etc/syslog.conf` is upstream's too, and says where each kind of
message goes: to the files in `/usr/adm` (`messages`, `cron`,
`daemonlog`, `debuglog`, `lpd-errs`) and `/usr/spool/mqueue/syslog`, to
the console, and to users' terminals. `syslogd` writes only to files
that exist, so the root file system has them, empty. `logger` sends a
message from the shell.

Here, as in upstream, a line the kernel prints with `printf` does not
wake `syslogd`; only the kernel's `log` and `tprintf` do. The line waits
in the buffer until something else wakes `syslogd`: a message from a
program, or `syslogd`'s own timer, which runs every two minutes.
`syslog.conf` sends the kernel's errors to the terminals of root and of
operator as well as to the files, so such a line then appears on each
terminal that root is logged in on.

`syslogd` is linked with a 12K stack. It reads the kernel's 4K of
messages into an array in `main`. Three of the functions below `main`
each format a 1K line in an array of their own, and so does its timer's
handler, on top of them. That is more than the 8K stack a program gets
here unless its Makefile gives another size, and on the 286 the stack
does not grow as the PDP-11's does.

`/dev/klog` could not be opened, as `syslogd` found when it tried.
`logopen` refused a log whose `msg_click` was zero. On the PDP-11 that
field gives where the log's buffer is; on the 286 the buffers are far
arrays in the kernel and the field is not used. The check is gone. The
log device has two more logs: `/dev/errlog`, which nothing reads yet,
and `/dev/acctlog`.

`dmesg` prints the kernel's messages from the buffer itself. The
PDP-11's `dmesg` reads the buffer from `/dev/mem`, at the click that
`msgbuf` gives. On the 286, `msgbuf` holds a far pointer to the buffer,
and `dmesg` reads it from `/dev/kmem` ([programs that read the
kernel](#programs-that-read-the-kernel)), in the segment whose selector
the pointer holds. This works because the selectors of the kernel's
segments are in the same order as the segments' numbers. A program's
`struct msgbuf` has that pointer as an offset and a selector; the offset
is in the member that `dmesg` then points at its own copy.

`cron` and `crontab` are upstream's (Paul Vixie's), unchanged. `cron`
makes `/var/cron/tabs`, where `crontab` keeps each user's table, and it
also runs `/etc/crontab`, which is this port's own. `/etc/crontab` has
upstream's lines: `atrun` every quarter of an hour, and
`/usr/adm/daily`, `weekly` and `monthly` (below), each piped to
`mail root`. It adds `sendmail -q` each hour, to deliver what is in the
mail queue; upstream leaves that to `sendmail`'s daemon ([mail](#mail)).
`cron` mails what a job prints to the job's owner, through `sendmail`.
The times in the table are local ([time zones](#time-zones)).

`daily` runs at five past midnight. It:

- starts a new file of accounting records, has `sa` add the old one to
  its summaries, `savacct` and `usracct`, and compresses the old one,
  keeping four;
- keeps eight days of the mail log and of `daemonlog` and `debuglog`;
- has `msgs -c` remove old messages;
- lists the mail queue.

`weekly` runs at quarter past midnight on Sunday. It keeps four weeks of
`messages` and `cron`, compressed, and makes `/usr/man/whatis` again
with `makewhatis`. It has `updatedb` make `/var/db/find.codes`, the list
of the system's files in which `find` looks up a name when it is given
only the name. It runs `updatedb` as `nobody`, so that the list has only
what anyone may see; the root file system has the file, empty and owned
by `nobody`, for it to write. `monthly`, on the first of the month,
totals each user's login time with `ac -p` and keeps six months of
`wtmp`. `bigram` and `code`, which `updatedb` runs, are in
`/usr/libexec/find` with it.

The scripts are the port's own, based on upstream's, and are in the
tree's `usr/adm` in place of the tape's. `daily` cleans up after UUCP
itself; upstream's has `su` run the script as `uucp`, and that never ran
it. `weekly` leaves out UUCP's report, whose script upstream's tree
lacks ([UUCP](#uucp)). Upstream's scripts also move each log's older
copies along with a fixed list of `mv` commands. On a new system those
mail root an error for each copy not made yet: 27 the first night. The
port's scripts move only the copies that exist.

`cron` reads the tables again when `/etc/crontab` or the directory of
tables has a later modification time than it last saw. So it does not
notice a new table while either is dated in the future. The kernel
takes the clock chip's time to be universal time. The test harness's
86Box kept the host's local time in the chip. On a host west of
Greenwich, that made every file of a root file system built there some
hours newer than the clock. 86Box now keeps universal time (`time_sync`
in `tests/harness/86box.cfg`).

`at`, `atq` and `atrm` run as `daemon`, which owns the queue,
`/usr/spool/at`. `cron` runs `atrun` as root, and `atrun` runs each job
whose time has come as the job's owner. `atrun` could not run any job.
It reads the four lines at the head of a job with four calls to
`fscanf`, and each format ends with `%*[^\n]\n`, to skip the rest of
the line. Where the line has nothing more, that conversion matches
nothing, and `fscanf` returns there with the newline unread. The next
call's format began with `#`, which a newline does not match. The tree's
older `_doscan` carried on after a conversion that matched nothing;
`vfscanf`, which upstream's library now uses as well, stops, as the C
standard says. The later formats now begin with a blank, which skips the
newline. (`atq` and `atrm` open the file again for each line they want.)
`atrun` mails a job's owner, through `/bin/mail`, if the job wrote to
its standard error or was queued with `-m`.

`/etc/rc` turns on process accounting as upstream's does, with
`accton /usr/adm/acct`. `accton` writes `/etc/acctd.cf` and starts
`acctd`. The kernel writes a record to the log device as each process
ends. `acctd` reads the records from `/dev/acctlog` and appends them to
the file, and stops while the file system has less than 2% free.
`lastcomm` lists the records and `sa` adds them up. The file lags some
way behind: the kernel wakes `acctd` at every tenth record, and `acctd`
writes the file a kilobyte, 32 records, at a time. `acctd` does not make
the file, so the root file system has it, empty.

`/etc/rc` clears `/tmp` with `find`.

## Time zones

`localtime` gets the system's time zone, and when its clocks change,
from `/etc/localtime`, or from the file in `/usr/share/zoneinfo` that a
user's `TZ` names. Without either it keeps universal time, which it
calls GMT. The root file system has no `/etc/localtime`; a command such
as `zic -l US/Pacific` makes it a link to that zone's file. The kernel
takes the clock chip to keep universal time
([above](#the-log-and-what-the-clock-runs)). On a machine whose chip
keeps local time, as DOS has it, the chip must be set to universal time
in the machine's setup. The kernel reads the chip only as it starts and
never writes it, so `date` sets the time only until the next boot.

`zic` makes the files from upstream's tables in `usr/src/share/zoneinfo`:
72 zones and 13 other names for them. They cover the United States,
Canada, Europe, Australia, New Zealand, Japan and Singapore, System V's
names, and `GMT+N` and `GMT-N` for each whole hour. `zdump -v` shows each
zone's changes. As on the PDP-11, a file holds a zone's changes from 1901
to 2038, the range of a 32-bit `time_t`. The build makes the files, as
upstream's Makefile has the system do, but with upstream's `zic` built
for the machine the build runs on. That makes the same files, because a
file's numbers are four bytes, high byte first, on any machine.
`tests/programs` has the system's own `zic` make them all again and
compares them. The build's `zic` is built with a 32-bit `time_t`
(`tools/hostzic.h`), because `zic` works out from the type which years
to cover. With the 64-bit `time_t` of such a host it would write each
rule's changes up to the year 292 billion.

Patch level 500 brought the rules of the United States and Canada up to
those of 2007. But it ended the United States' rule that sets the clocks
back in October in 1973, so from 1974 to 2006 summer time never ended
there. And it left Canada's matching rule going on after 2007, so
Canada's clocks went back in October and again in November. Both rules
now end in 2006. Compared with the database of the machine the build ran
on, these zones have every change from 1970 to 2038 right: the four
zones of the 48 states, Arizona's, Hawaii's, and Canada's Atlantic and
Eastern zones. Alaska's has those from 1984 right. The rest are as
upstream had them in the 1990s, and many of their places have changed
their rules since: Indiana, Newfoundland, British Columbia, much of
Europe, Russia, Australia and New Zealand, among others.

`zdump -v` showed the second and the second-last of its times wrong. It
added and took off a day as `SECS_PER_HOUR * HOURS_PER_DAY`, 86400 in an
int, which a 16-bit int does not hold, on the PDP-11 as here. It now
uses `SECS_PER_DAY`, a long.

## Grammars: yacc and lex

`expr`, `awk`, `egrep`, `bc` and `make` each have a grammar for `yacc`,
and `awk` also has a scanner for `lex`. `lex` is itself built from a
`yacc` grammar. The C is made from them by the tree's own `yacc` and
`lex`, not by the programs of those names on the machine the system is
built on, so that the tables and the parser around them, `yaccpar`, are
upstream's. The Makefile builds the two with that machine's C compiler,
in `obj/host`, and runs them there; the C they make is in `obj/gen`.

Both are C from before the standard, and are compiled as such
(`-std=gnu89`, with the compiler's complaints about missing return
values and about integers passed for pointers made warnings again). They
were written for machines where a pointer is the size of an `int`, and
the machine they are now built on is not one of those. The changes this
needed:

- `yacc` keeps the grammar's rules in an array of `int`, and then, in
  the same array, the items of its states, which are two pointers each.
  That works wherever a pointer may be stored at an `int`'s alignment,
  but the items take twice the room they did. `files`, which sets the
  size of `yacc`'s tables, now lets the compiler be given `HUGE` in
  place of its `MEDIUM`, and the path of `yaccpar` too; the build's
  `yacc` is given both. The tables written do not depend on the size,
  as `tests/system` shows in passing: the system's own `yacc` is
  `MEDIUM`.
- `lex` keeps either a number or a pointer to characters in the left and
  right of each node of its parse tree, and in the values of its
  grammar's symbols, all of them `int`. They are now an `INTPTR`, which
  is `int` unless the compiler is told otherwise; the build's `lex` is
  told `long`. When `INTPTR` is not `int`, the functions that take one
  are declared with prototypes, so that a number passed is widened.
  `lex` also asked `malloc` once for the tree's memory, to see whether
  there was enough, by way of an `int`; that now goes by way of a
  pointer.
- `lex` gave `errorf` the value `stdout` where `errorf` is defined,
  which needs `stdout` to be a constant; `main` now sets it. The paths
  of its drivers, `ncform` and `nrform`, can be given to the compiler.
  `lex` has its own `index`, with the arguments the other way round from
  the library's, and calls it undeclared; the compiler is told not to
  take it for the library's (`-fno-builtin-index`).
- Each has an `error` that takes a format and sometimes an argument.
  Both are now variadic, using `vfprintf`, which this system's compiler
  wanted too ([strictness](#what-this-compiler-needed)).

`lex` chooses its character set with `#ifdef unix`, which the PDP-11's
compiler defines and this one does not; the Makefile gives it `-Dunix`.

`awk`'s Makefile makes three more files, and so does the build's
Makefile:

- `awk.h`, the tokens' numbers, which `yacc -d` writes;
- `token.c`, with its table of the tokens' names, made from `awk.h` by
  `sed` where upstream has an `ex` script, and at present the same as
  the file in the tree;
- `proctab.c`, the function that runs each token, written by `awk`'s
  own program `proc`, built for the machine the build runs on.

`proc` used `tokname`, which returns a pointer, without declaring it.

The system also has `yacc` and `lex` themselves, in `/usr/bin`, with
`yaccpar` in `/usr/share/misc` and `lex`'s drivers in
`/usr/libdata/lex`. `tests/system` has each one make the C of `awk`'s
grammar and scanner, which must be byte for byte what the build's made.
That shows that the programs on the 286 and the ones compiled for the
build's machine, from the same source, agree. `liby`, the library that
goes with `yacc`, and `lex`'s library, `libln`, which `atc`'s scanner
uses too ([games](#games)), are on the system for the programs its
[compiler](#the-compiler) makes from their output.

`awk` uses floating point throughout, and the mathematical library for
`sqrt`, `exp` and `log`. `libm` is `usr.lib/libom`, the older of
upstream's two and the one in C, which is what upstream installs under
that name on the PDP-11. As in the Seventh Edition, this `awk` reads its
input even when the program is only a `BEGIN`. A statement it could not
parse, followed by another, made it fault after it had reported the
error. The grammar's rule for a statement in error left it the value of
the error token, which `linkum` took for the next statement and
followed, past the end of the data segment. That rule now makes no
statement, as the empty statement's rule does.

`bc` compiles its input for `dc`, which it runs, and `bc -l` reads its
library of functions from `/usr/share/misc/lib.b`. `dc` could not copy a
number that was zero. Such a number has no digits, so `copy` asked
`malloc` for no bytes, and this patch level's `malloc` returns a null
pointer for that, which `dc` took to mean that memory had run out ("out of
space: copy"). The routine that allocates a new number already asks for
one byte more for that reason; the routine that copies now does too.
Any sum that passed through zero failed, among them `bc -l`'s
arctangent.

What else the compiler needed in these programs, all of the kinds listed
[above](#what-this-compiler-needed):

- `expr`'s `match` and `yyerror` declare their parameters.
- `awk`'s `error` is variadic and declared in `awk.def`.
- `egrep` passes `execute` a null pointer, not a 0.
- `bc`'s `bundle`, which walked up the stack from its first argument, is
  variadic, and a string passed to `output` is cast.
- `dc` casts between its two kinds of block where it passes one for the
  other.
- `make`'s signal handler is `void`, and an array of characters is
  initialized with a string, not a character.

`make`'s `mkqlist` returned no value for an empty list, after it had
made its buffer the empty string; it now returns the buffer.

## Programs that work on text and files

The next 77 programs were chosen with `tools/preflight.py`: those of
`usr.bin` and `ucb`, and some of `bin`, `usr.sbin`, `sbin` and `libexec`, that
need nothing but themselves, together with those that needed a few lines
changed. 58 are compiled as upstream has them. All are small-model
programs.

| Where | Programs |
|---|---|
| `/bin` | `diff`, `sed`, `strip`, `su`, `tar` |
| `/usr/bin` | `basename`, `cal`, `cb`, `checkeq`, `col`, `comm`, `crypt`, `deroff`, `fgrep`, `file`, `id`, `install`, `join`, `look`, `m4`, `mesg`, `patch`, `printf`, `ptx`, `renice`, `rev`, `shar`, `sort`, `spline`, `split`, `sum`, `tabs`, `touch`, `tr`, `traverse`, `tsort`, `tty`, `uname`, `uniq`, `units`, `whereis`, `xargs` |
| `/usr/ucb` | `apply`, `checknr`, `clear`, `colcrt`, `colrm`, `compress`, `ctags`, `expand`, `fold`, `head`, `last`, `leave`, `lock`, `mkstr`, `more`, `printenv`, `script`, `soelim`, `strings`, `tail`, `tset`, `ul`, `unexpand`, `unifdef`, `users`, `wc`, `what`, `xstr`, `yes` |
| `/usr/libexec` | `diff3`, `diffh`, `makekey` |
| `/usr/sbin`, `/sbin` | `ac`, `chroot`, `flformat`; `shutdown` |

With them come the files that upstream installs beside them:

- the scripts `true`, `false`, `whoami`, `groups`, `nohup`, `which` and
  `diff3`, which runs the program of that name in `/usr/libexec`;
- the other names `e` for `ed`, `u` for `users`, `uncompress` and `zcat`
  for `compress`, `page` for `more`, and `reset` for `tset`;
- `units`, `eign` and `more.help` in `/usr/share/misc`.

`install` is `xinstall` in the tree.

What the compiler needed:

- `sed` keeps a command in a union of two structures that differ in one
  member, and names the members without saying which structure, on 121
  lines. The union is now an anonymous structure, and that member an
  anonymous union, which this compiler accepts. No line that uses them
  is changed.
- `more`'s `execute` hands `execv` the address of its third argument,
  as the list of the arguments from there on. `execute` is now variadic,
  with a prototype before its calls. `join`'s `error` is variadic too.
- `ul` has its own `puts`, and `apply` its own `system`. Their
  definitions now take what the headers' prototypes say.
- `shutdown` has a `warn`, and so does the library, in the file with
  `err`, which `shutdown` calls. `shutdown`'s own `warn` is now static.
- Casts: of the comparison function `mkstr` gives `qsort`; of a
  structure's address in `units`; and of a bare 0 for a pointer in `id`,
  `more`, `tset` and `diff`.

What the machine needed, each in an `#ifdef i286`:

- `file` knows the system's executables, and describes them as, for
  example, `medium model executable not stripped` or
  `small model set-uid executable not stripped`. It still knows the
  PDP-11's, though `a.out.h` no longer has three of their magic numbers.
- `strings` looks for strings in an executable's data segments, where
  the PDP-11's looked in its data.
- `sort` takes its 32K above the break. It measured from `end`, where
  the stack is here, and so had 8K less than it meant to.
- `patch` keeps the PDP-11's limit of 48K on a file it holds in memory.
  The size of a larger file does not fit the 16 bits `malloc` takes.
- `diff` counts a directory's entries before it allocates space for
  them, as on the PDP-11; on the VAX it grows the list an entry at a
  time.
- `strip` ends a file after its last segment and sets the sizes of the
  two tables that followed it to zero: the symbols, and their names.
  With this, `install -s` works.

Bugs, which the PDP-11 has too:

- `touch -t` set a time a day late for any date before March 2000. It
  passed `isleap` the years since 1900, so 2000 was an ordinary year,
  and it counted the day of the month as a day gone by. From March 2000
  the two errors cancel.
- `chroot` changed to the new root and then passed the `chroot` system
  call the same name, which, if it is relative, no longer names that
  directory from there. It now passes ".".
- `id`, given a number for a user, passed `getpwuid` a `long`.
- `ctags` left out an argument of `pfnote` for a Fortran function, and
  `diff -c` left out one of `fetch`.

Upstream behaviour that the test's author did not expect, left as it
is:

- The Bourne shell does not redirect a built-in command, so `: >file`
  makes nothing. It writes an empty line when a command in a pipeline
  is killed for writing to a closed pipe, as in `yes | sed 1q`. At a
  terminal it does not leave on `exit`, only at the end of the file.
- `awk` does its arithmetic in `float`: 7919 times 6000 is not exact.
- `tr -s` wants both strings, and `tr` drops every NUL it reads.
  `printf` stops at a `\0` in its format.
- `nohup` writes to `nohup.out` even when its output is already a file:
  its `test -t`, with no number, is true of a file.
- `script` sets the terminal's modes as it starts, which discards what
  was typed before its shell's first prompt.
- `spline` writes its points from the last to the first. `diff -h`, of
  files of five and six lines that differ in the third, says that the
  rest of each was changed.
- `uname -s` is `BSD` and `uname -r` is `2.11`. Root's group is
  `daemon`.

Left out of this batch:

- `tc` and `tk`, which are for a Tektronix 4014;
- `from`, `biff` and `msgs`, which came with [mail](#mail), and
  `calendar`, which runs `/lib/cpp`;
- `tcopy` and `mt`, which came with the tape driver ([tapes](#tapes)),
  and `tp`, for DECtape;
- the scripts `lorder`, `mkdep` and `lint`, which run `nm`, the compiler
  and the passes of `lint`, and came with [the compiler](#the-compiler),
  as `calendar` did;
- `spell` and `indent`, which came [with what documents go
  through](#what-documents-go-through);
- the programs that read the kernel: `fstat`, `top` and `gcore`;
- the programs for object files: `nm`, `ar`, `ranlib`, `size` and `ld`;
- the network's programs, which came next.

`look` searches `/usr/dict/words` by default. That file is not in
upstream's source tree but on its `/usr` tape, and was imported from
there with the games ([games](#games)).

`tests/programs` has the system run one or more checks of each: 75
short scripts, each with what it must write, to the byte. They are in
`tests/programs/checks`, with the files they read.

## The network's programs

After `telnet` came the rest of the programs used with the network: 31
programs, and `ntest`, `ntp`'s check of its own arithmetic. 18 are
compiled as upstream has them. All are small-model programs; `ftp` is
the largest, with 54K of code.

| Where | Programs |
|---|---|
| `/bin` | `rcp` |
| `/usr/ucb` | `finger`, `ftp`, `rlogin`, `rsh`, `ruptime`, `rwho`, `safe_finger`, `talk`, `tcpdchk`, `tcpdmatch`, `tftp`, `try-from`, `whois` |
| `/usr/libexec` | `fingerd`, `ftpd`, `ntalkd`, `rexecd`, `rlogind`, `rshd`, `tcpd`, `tftpd` |
| `/usr/sbin`, `/sbin` | `nc`, `ntp`, `ntpd`, `ntpdc`, `rwhod`, `timed`, `timedc`, `traceroute`; `routed` |

`ntalkd` is `talkd` in the tree. As upstream installs them, `rcp`,
`rlogin`, `rsh` and `traceroute` run as root, to bind a reserved port or
open a raw socket, and so does `timedc`; `talk` runs with the group
`tty`.

Two libraries came with them. `talk` draws its two windows with
`libcurses`, which is upstream's unchanged except for one declaration.
Its `printw` hands the address of its last argument to the library's
`vfprintf`, which the calling convention and this `stdarg.h` allow
([the ABI](abi.md)). `tcpd` and its four companions share `libwrap`,
which upstream's Makefile also builds for them. `tcpdmatch` and
`tcpdchk` define some of its functions themselves, and take only the
rest from it.

What the compiler needed:

- Functions of a program's own that format a message and are called
  with whatever the message takes: `error` in `rcp`, `rshd` and
  `rexecd`; `reply`, `lreply` and `setproctitle` in `ftpd`; and `holler`
  and `bail` in `nc`. Each took a fixed number of `int`s or pointers
  and passed them all on, and `ftpd` gave its `reply` a `long` among
  them. They are now variadic.
- `ftp` has its own `getpass`, whose argument is now `const`, as the
  header's is. `routed`'s `ifinit` returned a value in one place and
  none elsewhere, and no caller looked at it. Casts: of a null pointer
  in `ntpd`, and of an address in `routed`.
- `libcurses` declared `tgoto` at the end of a list of static
  variables, and so declared it static. (It also gave each line of a
  window twice the room it needs: [`top`](#programs-that-read-the-kernel).)

What the machine needed:

- `timed` keeps its Internet checksum in a directory for the machine.
  The PDP-11's is C whose assembly an `ed` script finishes; the 286's is
  `timed/i286/cksum.c`, in C alone.
- These take the PDP-11's branch, where it is there for the 16-bit
  `int`: the value `timed` and `timedc` use for a host that does not
  answer, the mask on `routed`'s hash, and the size of the buffer
  `ntpdc` asks for.
  `rwhod` writes what it receives to a file for `rwho` and `ruptime`,
  with the numbers converted from the network's byte order, on the 286
  as on the VAX and the PDP-11.
- On the stack, `rshd` and `rexecd` hold a 5K command line, `ftp` and
  `ftpd` what a pattern expands to, and `tcpd` and its companions a
  rule's options and a banner. They are linked with a 16K stack.
- `ftpd` did not declare `lseek`. So it tested only half of the result,
  the place where a restarted transfer is to begin, to see whether the
  seek failed. On the PDP-11 that is the upper half, which serves; here
  it is the lower half, and a transfer restarted at 32768 was refused.
  `lseek` is now declared.
- `ftpd` says what kind of system it is only where `unix` is defined,
  as the PDP-11's compiler defines it. Here the Makefile defines it for
  `ftpd`, and `ftp` then sends files as they are without being told to.

Bugs, which the PDP-11 has too:

- `ftp` opens a data connection on the descriptor it used for the last
  one, after closing that descriptor in case it is still open. In
  passive mode, which is how `ftp` starts, the last connection was
  closed when its transfer ended, and by then `put` has opened the file
  to send, which gets the same number. So a `put` after a `get` closed
  its own file, then read from the new connection, which had nothing to
  say, and both ends waited. `ftp` now forgets the descriptor when the
  transfer ends.
- `ftpd` answered a failed `MDTM` with `%s` and the error, because it
  gave the routine a format where the routine takes a name. Its answer
  to `SYST` printed the system's version, a `long`, as an `int`.
- `rlogind` left out the descriptor in a call to its `fatalperror`, the
  one for when it cannot tell who has connected. `rlogind` and `rshd`
  gave `setsockopt` the address of a length where the length goes.
- `tftp` did not declare `inet_addr`, so an address given in numbers
  lost its upper half.
- `ntpd` did not declare `atof`, which it uses for the size of a jump in
  time that it will make at once. It gave `htonl` an `int` twice, and it
  shifted an `int` 1 by 18 where it works out how fast to correct the
  clock.
- `routed` gave `ntohl` an `int`, a metric already in the machine's
  order, on its way to a trace record. It printed that record's metric,
  a `short`, as a `long`.

Upstream behaviour that the test's author did not expect, left as it
is:

- `routed -s` on a machine with one interface never sends its routes,
  since all of them go through the interface it would send them on. So
  it does not hear itself, takes the interface to be dead after three
  minutes, and deletes the network's route from the kernel. `routed -q`
  only listens, and leaves the interface alone. Upstream's `rc.conf`
  says not to run `routed` at all.
- `ntpd` passes over a peer that is the machine itself, such as the one
  upstream's `ntp.conf` names. `ntpdc` waits for ever on an `ntpd` that
  has no peers, because its alarm does not interrupt the read.
- When one `rlogin` runs inside another, `~.` is taken by the first
  `rlogin`, and ends both.
- `fingerd` runs with `-s`, so it answers a request that names no user
  with `must provide username`.
- `nc -r`, for ports in a random order, asks for 64K, which comes to
  none. `safe_finger` stops reading after 100000 bytes, counted in an
  `int`; its one-minute limit is what stops it.
- `tcpd` knows a client's user only if the client runs `identd`
  ([below](#named-identd-and-rdist)), which `inetd.conf` leaves off, as
  upstream's does.
- Anonymous `ftp` is confined to the home directory of the user `ftp`,
  and files outside it are not there: `/bin/ls` for `dir`, and
  `/etc/syserrlst`, without which an error is `Unknown error: 2`.
- The Bourne shell has no functions, and a here document for a command
  put in the background is gone before the command reads it.

`inetd.conf` is now as upstream's: `ftpd`, `telnetd`, `rshd` and
`rlogind` are started through `tcpd`, `fingerd` runs as `nobody`, and
`rexecd`, `tftpd` and `ntalkd` have lines ready to be turned on. `tcpd`
goes by `/etc/hosts.allow` and `/etc/hosts.deny`. Upstream's
`hosts.allow` lets in its example domain and the hosts whose names have
no dot, and its `hosts.deny` refuses the rest. On a network without
names, that is everyone but the machine itself. The port's `hosts.allow`
lets in everyone, as before there was a `tcpd`, and says how to narrow
that. `hosts.equiv` names `localhost`. As upstream's does, `/etc/rc`
starts `rwhod`, `routed`, `timed` and `ntpd` if `/etc/rc.conf` says to;
none is on as shipped.

Left out of these:

- `comsat`, `biff` and `popper`, which came with [mail](#mail);
- `rmt`, which came with [the administrator's
  programs](#backups-and-the-rest-of-the-administrators);
- `named`, `identd` and `rdist`, which came later
  ([below](#named-identd-and-rdist)), and `tip`
  ([below](#less-jove-and-tip));
- `slattach`, which gives SLIP its serial port, and `testnet`, which
  says whether the kernel has the network, as upstream's `netstart`
  asks. Both came with SLIP ([the network](network.md#slip)). The port's
  kernel always has the network;
- `mkhosts`, which is built as upstream builds it, and not installed: it
  needs `gethostent`, which the library's name server routines do not
  have ([what main leaves out](upstream.md#what-main-leaves-out));
- `trpt` and `trsp`, which came later ([printers, and the rest of
  upstream's](#printers-and-the-rest-of-upstreams)), `tn3270`, which
  came with [troff](#troff-graph-and-plot), and `uucp` ([UUCP](#uucp)).

`tests/network` has the system run these programs on the loopback
interface, and, for the daemons that talk to the whole network, on the
Ethernet card. There are 24 checks in `tests/network/checks`, together
with those of `named`, `identd` and `rdist` below, and `rlogin` and
`talk` are run at terminals.

## named, identd and rdist

`named`, the name server, is upstream's BIND 4.8 with one fix, with
`nslookup`, `nsquery` and `nstest`. Upstream's Makefile links it without
overlays, which the Makefile says it needs only when compiled with
`DEBUG` and `STATS`. Here it is a small-model program too: 58K of code
and 21K of data, which with its 8K of stack leaves about 35K for the
zones it loads and the answers it keeps. `nslookup`, of 47K, has its
commands' scanner made by `lex`. As its Makefile says, `nstest` prints
nothing unless the library's resolver is compiled with `DEBUG`.

As upstream's does, `/etc/rc` starts `named` before `inetd` when
`rc.conf` says `named=YES`. `named` reads `/etc/named.boot`; upstream
has examples of that file in `usr/src/usr.sbin/named/master` and
installs none. The C library asks `named`: `HOSTLOOKUP` is `named` in
`lib/libc/Makefile`, as upstream has it. So `gethostbyname` asks the
server that `/etc/resolv.conf` names, or this machine's server when
there is no such file, and reads `/etc/hosts` when no server answers.
`tests/network` has `named` serve a zone of its own and the zone of
127.0.0.1's name, asks it with `nslookup`, and has `finger` find a host
by an alias in that zone.

The fix is for `forwarders`. `named` sends no question, not even to a
forwarder, until it has an address for one of the root's name servers.
When it starts, it asks its forwarder for the root's name servers.
Today's servers answer with their names alone, so `named` had no
address for any of them, and every question it should have passed on
went unanswered. Now `nslookup()` in `ns_forw.c` takes a name server's
addresses from the cache file (`root.cache`) when its cache has none,
as `findns()` already takes the name servers from that file. The
release's `named` passes its questions to 86Box's name server this way
([releases](release.md)).

`identd` tells another machine which user a connection to it belongs to,
for that machine's `tcpd` or its logs. Like `fstat`, it finds the
connection among the kernel's TCP connections, then the open file that
is that socket, then the process that has the file open. Upstream's
`identd` reads the PDP-11's kernel: the network's memory from `/dev/mem`
at the click that `netdata` gives, the network's symbols in `/netnix`,
and a user structure in memory or on the swap device. The 286's
(`libexec/identd/src/kernel/2.11bsd.c`) reads the network's data segment
through `/dev/kmem` by the segment's number, which `/unix`'s symbol
`tcb` has, and a user structure in the kernel's slot or in memory, as
`ps` does ([programs that read the
kernel](#programs-that-read-the-kernel)). `inetd` runs it as the user
`sys`, whose group is `kmem`. As upstream's does, `inetd.conf` has it
commented out. Installed with it are `itest`, which shows what it finds
of the kernel, `idecrypt`, and the script `identconn`. `libident`, with
which a client asks an `identd`, is built for the three models as the
other libraries are.

`identd`'s Makefile has a `GDEFS` line, with which `identd` logs each
question and its answer (`STRONG_LOG`). That line followed a
commented-out line that ended in a `\`, and 2.11BSD's `make`, which
goes on past an empty line after a `\`, read the `GDEFS` line as comment
too. The commented-out line now ends, and both `make`s read `GDEFS`.
`tests/network` asks `identd` whose two connections are, one root's and
one a user's, and asks about a port with no connection, which gets
`NO-USER`. It also has
`tcpd`'s `try-from` name the user at the other end of an `rsh`.

`rdist` brings files on other machines up to date with this machine's.
It has `rdist -Server` run on each of them through `rsh`'s daemon. It is
set-user-id root, because `rcmd` must bind a reserved port. Upstream links it with `libstubs`, whose `ctime`
and the rest asked `ctimed` for what the PDP-11's program had no room
for. Here the library's own functions are linked. `tests/network` has a
user install a directory with `rdist` on the same machine, and then
bring a file there up to date.

What the cross compiler needed in these programs ([what this compiler
needed](#what-this-compiler-needed)):

- `named`'s signal handlers are defined `void`, as its `main` declares
  them.
- `identd`'s `error1`, whose second argument is one word, an `int` or a
  string, is variadic, and its `getbuf` takes a `void *`.
- `rdist` casts the null it passes for a `char *`, and casts the 0 it
  passed `notify` for a `time_t`, which was a bug on any 16-bit machine.
  Its `makesubcmd` has lost the parameter that no call gave it.
- `mkhosts`, which compiles though it does not link, declares
  `fetchhost` before it uses it.

## Mail

Then came mail, which `cron`, `at` and the editor were waiting for:
`sendmail`, `/bin/mail` and `Mail`, and the programs that were waiting
for them: `comsat` and `biff`, `from`, `msgs`, `vacation` and `popper`.
Of the 10, 4 are compiled as upstream has them. `sendmail` is
medium-model, and the rest are small-model.

| Where | Programs |
|---|---|
| `/bin` | `mail` |
| `/usr/ucb` | `Mail`, which is also `mail`; `fmt`, `biff`, `from`, `msgs`, `vacation` |
| `/usr/sbin` | `sendmail`, which is also `newaliases` and `mailq` in `/usr/bin` |
| `/usr/libexec` | `comsat`, `popper` |

Every letter goes to `sendmail`, whoever sends it: `/bin/mail` given
names, `Mail`, `cron`, `at`'s `atrun`, `expreserve` through `/bin/mail`,
or another machine by SMTP. `sendmail` works out from
`/etc/sendmail.cf` whom the letter is for and hands it on:

- for a user here, to `/bin/mail -d`, which adds it to the user's
  mailbox in `/usr/spool/mail` and tells `comsat`; `comsat` tells the
  user at each terminal where `biff y` was given;
- to a program, for an alias such as `msgs`'s;
- or by SMTP to another machine.

`sendmail.cf` is upstream's: mail for a user here is delivered here, and
the rest goes to a relay it calls `RELAY.EXAMPLE.COM`, which is to be
set for the machine's network. `/etc/aliases` is upstream's too.
`sendmail.cf` had a bug. The rule of its TCP mailer that writes an
address of this host with this host's name, `R$+<@$=w>`, matched its
own result again when the name has no dots, and `sendmail` rewrote the
sender of the first letter for another machine for ever. The rule is now
applied once (`$:`), as upstream's `cf` files write such rules.

`sendmail` looks an alias up in a database, `aliases.dir` and
`aliases.pag`, which `newaliases` makes. Until the database is there and
has its last key, every `sendmail` waits for someone to finish making
it, for as long as `sendmail.cf`'s option `a` says: ten minutes. So the
root file system has the database, made by `tools/mkaliases.py` with
`tools/mkpasswd.py`'s copy of ndbm, as the password database is. The
system's own `newaliases` makes the same bytes, which `tests/network`
checks. A user may forward mail with a `.forward` file, which is also
how `vacation` is set to answer mail.

On the PDP-11, `sendmail` had three overlays. Here its 75K of code is in
two segments, and its data segment has 15K of data and 16K of stack,
which leaves about 33K for its heap. It takes the PDP-11's sizes for its
tables (`conf.h`): lines of 256 bytes, and ten jobs to a run of the
queue. On the PDP-11 it is linked with `libstubs`, which has another
process, `ctimed`, do `localtime` and the like for it, to save room in
its code. Here it is linked without `libstubs`, and has the library's
own functions. Its Makefile takes its messages out into
`/usr/share/misc/sendmail.sr` with `mkstr` and `xstr`, as `ex`'s are,
and so they are here too.

What the compiler needed: `syserr`, `usrerr`, `message`, `nmessage`,
`setproctitle` and `smtpmessage`, which took five arguments or three and
passed them on, are now variadic. `daemon.c` has two `#else`s to one
`#ifndef DAEMON`, which the PDP-11's preprocessor took as a toggle and
this one refuses.

`sendmail -bz` freezes its configuration. It writes the memory it read
`sendmail.cf` into, from `edata` to the break, to `/etc/sendmail.fc`. A
later `sendmail` reads that back in place of `sendmail.cf`, which is
quicker. On the 286 the stack lies between `end` and the heap, with the
arguments and environment above the stack. So the BSS and the heap are
written separately, and the heap is read back to where it was. That
place is above the later `sendmail`'s own arguments only if they and its
environment take no more clicks than those of the `sendmail` that froze
it. Otherwise it reads `sendmail.cf`, as it also does when the frozen
file is empty. The frozen file is shipped empty, as upstream ships it.
`tests/network` freezes the configuration, moves `sendmail.cf` away and
has a letter delivered.

`sendmail`'s daemon (`sendmail -bd -q1h`) takes mail from other machines
by SMTP, and every hour tries again to deliver what is in its queue.
Upstream's `rc.conf` starts it. This port's `rc.conf` leaves it off,
because while it waits it holds its 70K of code and at least 37K of
data, a sixth of what a machine of 1 MB has for programs, and mail sent
here is delivered without it. Instead, `/etc/crontab` has `sendmail -q`
try the queue each hour. `sendmail=YES` in `rc.conf` starts the daemon,
as upstream's `rc.local` does.

`/bin/mail` passes letters to send to `sendmail`, and delivers what
`sendmail` gives it with `-d`. Its `panic` is variadic, and its signal
handler is `void`. It took the size of a mailbox before a letter from
`ftell` on a stream that `fdopen` had opened to append. The tree's stdio
leaves such a stream's position where the descriptor is, at the start,
until it has written. So `/bin/mail` told `comsat` that the new letter
began at the start of the mailbox, and if the write had failed it would
have cut the mailbox back to nothing. It now asks the descriptor for the
end. That stdio behaviour is the tree's own, so this was a bug on the
PDP-11 too.

`Mail` now passes its `start_command` the nulls that end its arguments
where one call left them off. It is linked with a 16K stack, because two
of its commands' functions have 3K of local variables each. `fmt` left
out the length of a word in one call to `pack`, a bug on any machine.
`comsat` kept the time `utmp` was last changed in a 16-bit `u_int`,
which never held one, so it read the file again every 15 seconds; that
is now a `time_t`. `popper`'s `pop_msg` used `va_start` without being
declared with `...`, which this compiler refuses. `vacation` keeps whom
it has answered in a dbm database, with `libdbm`, which is built for it
and `sendmail` in each model.

`ex` saves what is being edited when its terminal hangs up, and the
`preserve` command does the same. The `preserve` command runs
`expreserve`, which copies the editor's buffer to `/usr/preserve` and
mails the user that it has done so. `ex` always said "Preserve
failed!", and on a hangup left its temporary files for `expreserve -a`
to save, and mail about, again at the next boot. Its `waitfor` waits for
every child, until `wait` has no more to give, and leaves `rpid` at -1,
so `preserve`'s test that `rpid` is the child's never held. `waitfor`
now leaves `rpid` set to the child's, if the child was among them. This
was a bug on the PDP-11 too.

Upstream behaviour that the test's author did not expect, left as it
is:

- A letter that root sends is postmarked "From daemon" in the mailbox.
  `sendmail` runs no mailer as root, but as `daemon`, and gives
  `/bin/mail` the sender's name only when it was given one, by `-f` or
  SMTP. The `From:` line in the letter is root's.
- If a client sends its SMTP commands without waiting for each answer,
  as `nc` reading from a file does, what it sent after a letter's `MAIL`
  is read again. `sendmail` takes each letter in a child, which reads ahead from
  the connection and ends when the letter is taken. The parent then
  reads from its own buffer what came before the child did.
- `comsat`, while it runs, reads who is logged in every 15 seconds, so
  it does not tell someone who logged in since. It rings the bell after
  the address in "New mail for".
- `Mail` notes each letter it sends (the sender, the number of
  recipients and the size) in `/usr/spool/mqueue/syslog`, where
  `sendmail`'s log goes too.
- `popper` leaves an empty `.user.pop` in `/usr/spool/mail`. It marks a
  letter that it has listed but not given with `Status: U`.
- `vacation` has no message of its own to send: the tree has no
  `/usr/share/misc/vacation.def`, so a user writes `.vacation.msg`.

`popper` is on the system but not started: upstream's `inetd.conf` does
not name it, and upstream's `services` has no `pop3`. This system's
`inetd.conf` has the line, commented out, and says what `services`
needs. `comsat` is started by `inetd`, as upstream has it.

`sendmail.MX` is a later `sendmail`, 5.59. It asks a name server for the
MX records of where a letter goes, and sends the letter to the most
preferred mail exchanger that answers. Upstream has it but does not make
it: `usr.sbin`'s Makefile leaves it out, and `named`'s README points to
it. Here the build makes it but does not install it either; `tests/mx`
installs it on the system it tests. Its Makefile installs it in place of
`sendmail`, and it reads the same `/etc/sendmail.cf`:

```sh
cd /usr/src/usr.sbin/sendmail.MX
make
make install
```

It is ported as `sendmail` is: it is medium-model with a 16K stack and
linked without `libstubs`; its functions that pass on a message's
arguments are variadic; and its frozen configuration is written and read
in two parts. Its Makefile runs `${WHAT}`, which it never set, to list
the objects' versions when it writes `Version.c` anew; `WHAT` is now set
to `what`. Bugs, none of which upstream met, since it never made it:

- Its Makefile made `str.o`, the table of the strings `xstr` takes out
  of each object, in the middle of the objects, and the objects made
  after it found their strings past its end. `readcf`'s `fopen` was
  given no `"r"`, and `sendmail` could not open its configuration.
  `str.o` is now made last, as `sendmail`'s is.
- `deliver.c` called `getmxrr` with the arguments of another version's
  `getmxrr`, the most records to take and this host's name, where
  `domain.c`'s takes this host's name and where to put the error. So it
  never found this host among the exchangers, and a relay that was no
  host was tried for two days (`sendmail.cf`'s `T`) before the letter
  came back.
- `clock.c` declared `tick` as `int`, and `main.c` defined `intsig` as
  `int`, where each is `void`.
- The check that a list of recipients would not overflow its buffer
  subtracted from `sizeof`, which is unsigned here, so the difference
  never came out below 0. `sendmail`'s check takes `sizeof` as an `int`.

`calendar`, which runs the C preprocessor, `/lib/cpp`, came with
[the compiler](#the-compiler). `rmail`, for mail by UUCP, came later
([printers, and the rest of
upstream's](#printers-and-the-rest-of-upstreams)).

After the other checks, `tests/network` has the system run 14 checks of
mail:

- `newaliases`;
- `/bin/mail` and `Mail` sending to a user, and `Mail` and `from`
  reading;
- `sendmail`'s SMTP server, from a client that waits for each answer;
- an alias;
- `msgs` and `vacation`, which get letters through an alias and a
  `.forward`;
- `popper`, once `inetd` is told of it;
- a frozen configuration;
- `ex`'s `preserve`, which mails the user;
- `cron`, which mails a job's owner what the job printed;
- `rmail`, which delivers a letter that came by UUCP;
- `sendbug`, which mails a bug report.

Then a user logged in from the host with `telnet` runs `biff y`, and
`comsat` must tell that terminal about the letter root sends, from where
the letter begins.
## nroff and the manual

Next come `nroff` and the manual: `man`, and `apropos`, which is also
installed as `whatis`.

| Where | |
|---|---|
| `/usr/bin` | `nroff` |
| `/usr/ucb` | `man`; `apropos`, which is also installed as `whatis` |
| `/usr/share/tmac` | the macro packages: `-man`; `-mdoc`, which `tmac.an` reads for a page that starts with `.Dd`; `-ms`, `-me` and the rest of upstream's packages |
| `/usr/share/me`, `/usr/share/ms` | files that `-me` and `-ms` read |
| `/usr/share/term` | the tables for the printers that `nroff -T` can drive |
| `/usr/man` | the formatted manual: `cat1` to `cat8`, and `whatis` |

`nroff` is 2.11BSD's own. Since 2020 it has been reworked with prototypes, a
hash table for its requests, and printer tables that it reads as text. With
no `-T` it writes for a terminal, using a table compiled into the program.
It makes bold text by printing each character twice with a backspace
between, and underlines with `_` and a backspace; `more` shows these as well
as the terminal can. On the PDP-11 it used separate instruction and data
space. Here it is a small-model program, with 36K of code and 30K of data.
It takes the paths of its macros and printer tables from `paths.h` only when
the preprocessor defines `__BSD2_11__`. Upstream's preprocessor defines it;
this compiler is given it only for `nroff`. Three of its signal handlers
were declared to take the signal number but defined to take no arguments.
This compiler allowed that and the host's compiler does not. They now take
the signal number. Each printer table is a table in C, which `mktab` writes
out as text. The build compiles `mktab` with each table, for the machine
that will run it, as upstream's `nroff_term` Makefile does. As in upstream,
there are 25 tables and 8 links among them.

`man` shows only pages that are already formatted. It looks for
`/usr/man/catN/NAME.0` in each section in turn: 1, 8 and 6, then the others.
It pages through the file with `more -s` or `$PAGER`, or copies it out when
its output is not a terminal. Upstream formats each page once, with
`manroff` (`nroff -man -h`), when it installs the page on the PDP-11 itself.
This is done in `usr/src/man` and in each program's Makefile. Formatting a
page each time it is asked for would be slow on either machine. On the 286,
`ls`'s page takes 8.5 seconds, `csh`'s 65, `mkdir`'s (which uses mdoc) 30,
and `printf(3)`'s 3.6 minutes.

Here nothing is installed on a running system: the root file system is made
on the machine the system is built on. So the build formats the pages there,
with the tree's `nroff` built for that machine in `obj/host`, as `yacc` and
`lex` are. That `nroff` is the same as the system's, except that it looks
for its macros in `tmac/` in the directory it runs in, and it is run in its
own directory. The copies of the macros there refer to `tmac/` where the
system's copies refer to `/usr/share/tmac/`. When the Makefiles run `nroff`
or `/usr/man/manroff`, `tools/build/nroff.py` gives it each page with the
files named by the page's `.so` lines put in their place. Such a file is
either another page beside it (`errno.2` is `intro.2`), or a header from the
tree's `usr/include`, which `utmp(5)` and other pages show. The system's
`nroff` produces the same output for a page as the build's, byte for byte.
`tests/programs` checks this with three pages, and it was also seen to hold
for `printf(3)` and for `tcsh`'s page. As upstream's pages do, each page's
footer says `Printed` and the date it was formatted. Here that is the day
the system was built.

The pages are formatted by `usr/src/man`'s Makefiles, or by the Makefile
of a program that keeps its pages with its source, as 2.11BSD does when
the system is built from source. `man`'s lists of pages are upstream's,
minus pages for what the system does not have:

- sections 1 and 8: the pages of the programs on the system, and the
  introductions;
- sections 2, 3, 3f, 5 and 7: all of upstream's pages for the system calls,
  the libraries (Fortran's among them), the file formats and the rest, with
  plus the pages in those sections that `cron` and `tcpd` keep with their
  source;
- section 4: the pages that are not for PDP-11 devices: `tty`, `pty`,
  `null`, `fl`, and the network's;
- section 6: the pages of the games on the system ([games](#games)).

That is 728 pages and 2.7 MB, plus 392 other names that upstream's Makefiles
give the pages with `ln`, such as `egrep` for `grep` and `fprintf` for
`printf`. `whatis` is made the way `usr/src/man`'s Makefile makes it: its
`makewhatis.sed` takes each page's name and the line under its NAME heading,
and `sort -u` sorts the results. The system's `makewhatis` is upstream's
script, which does the same with the system's own `sed` and `sort`. It makes
the same file; `tests/programs` checks this for sections 4 and 7.

`makewhatis.sed` took a page's section only from a heading that says "UNIX
Programmer's Manual", and removed only underlining from a name. The 45 mdoc
pages say "BSD Programmer's Manual" or "BSD Reference Manual", and make the
name bold, so `whatis lseek` said "l^Hls^Hse^Hee^Hek^Hk (l)". It now takes
the section from any heading that ends in "Manual", and removes
overprinting, whether underline or bold.

It also squeezed a run of blanks into one only after a letter, a digit or a
comma, and `nroff -h` writes a tab in place of spaces where it can.
`ncheck`'s line has two spaces after its dash, and came out as "8 ncheck -",
a tab, and the rest, with no section. A run of blanks after a dash is now
squeezed into one as well. That fixes eight lines from the library's pages,
which had "(3) -" followed by spaces. These were bugs on the PDP-11 too. The
heading of `shar`'s page names an institute, and its line in `whatis` has no
section.

Upstream behaviour that is left as it is:

- `timedc`'s page starts with an empty page, because its source starts with
  an empty line.
- mdoc's `.Dd` with no date gives the year as "19" followed by `tm_year`,
  which makes 19126. Every page here has a date.
- `man -f` and `man -k` run `whatis` and `apropos` by name, from the `PATH`.

Left out: `troff`, which drives a phototypesetter; manual pages for programs
that are not on the system; and upstream's `adduser(8)`, which tells how to
add a user by hand. Here `adduser` is this port's own program. Neither
`adduser` nor `bench` has a page yet.

`tests/programs` has the system:

- format three pages, `ls`, `mkdir` and `csh`, and produce the same output
  for each as the build did;
- format a document with `-ms` and with `-me`, and a document with
  superscripts and fonts for its built-in table, `-T37` and `-Tlpr`;
- show pages with `man`: by section, by another name, and saying where a
  page is;
- look pages up with `whatis` and `apropos`;
- make `whatis` from copies of two sections with `makewhatis`.

At the terminal it shows `ls`'s page with `man`, and `more` pages through
it.

## What documents go through

Next come the programs that a document goes through on its way to `nroff`,
and the programs that read its words: 19 programs, with the scripts and
files that go with them. 11 are compiled as upstream has them. All are
small-model programs.

| Where | |
|---|---|
| `/usr/bin` | `tbl`; `eqn` and `neqn`; `refer`, `addbib`, `lookbib`, `sortbib`, and the scripts `indxbib` and `roffbib`; `spellin`, `spellout`, and the script `spell`; the scripts `style`, `diction` and `explain` |
| `/usr/ucb` | `indent` |
| `/usr/libexec` | `spell`, which the script runs; in `refer`: `deliv`, `mkey`, `inv` and `hunt`, which `refer` and the others run; in `diction`: `style1`, `style2`, `style3` and `dprog` |
| `/usr/dict` | `hlista`, `hlistb` and `hstop`, the word lists for `spell`; `papers`, the references that `refer` searches unless it is given others; and `runinv`, which indexes them |
| `/usr/pub` | `eqnchar`, the characters that `eqn` and `neqn` know by name; `ascii` and `greek` |
| `/usr/share/misc`, `/usr/share/tmac` | `dict.d` and `explain.d`, the phrases that `diction` and `explain` look for; `tmac.bib`, the macros for `roffbib` |

`eqn` and `neqn` are built from one grammar for the tree's `yacc` and from
the same source files; `neqn` is compiled with `-DNEQN`. `eqn` writes for a
typesetter. `style` runs three scanners generated by the tree's `lex`. The
scanners include `diction`'s word tables. `diction` runs `dprog`. `refer`'s
`hunt` is `/usr/libexec/refer/hunt`, separate from the game.

`spell`'s lists are made the way its Makefile makes them, by `spellin` built
for the machine the system is built on, as the games' tools are
([games](#games)):

- `hlista` and `hlistb` from `/usr/dict/words` and the local words, with the
  American spellings or the British;
- `hstop` from the words at which `spell` stops before it looks for a stem.

Each list is a table of 400,000 bits stored as shorts, low byte first, on
the PDP-11 too. They are the same bytes as the lists on upstream's `/usr`
tape. Those lists were left out of the import because they are made from
files that are imported ([the upstream branch](upstream.md)). The system's
`spellin` makes the same output from `stop`.

`refer` finds a reference through an index of its keys: `mkey` extracts the
keys and `inv` hashes them. The hash is computed in an `int`, which
overflows, and is shifted by a count that is negative when the sum is
negative. Each machine handles that in its own way, so each machine makes
its own index. The PDP-11's index of `/usr/dict/papers`, on upstream's tape,
was left out of the import with the lists. It differs from the system's: its
`.ib` file is 2172 bytes, against 1982. The build machine, whose `int` is 32
bits, would make a different index again. So `tools/runinv.py` makes the
index the way `mkey` and `inv` do on the 286, identical byte for byte to the
one the system makes. Upstream's Makefile instead has `runinv` make it when
it installs `refer`.

What the compiler needed:

- Casts in calls that pass a pointer to a function that takes an `int`, or
  the other way round, where the call comes before the function's definition
  in the same file. This compiler checks such a call against the definition.
  The functions are `tbl`'s `domore` and `point`, `eqn`'s `error` and
  `define`, and `new` in `refer`'s `glue5.c`. `mkey`'s `chkey` and `refer`'s
  `corout` take a string that they pass on, and now declare it as `char *`.
- `tbl`'s `badsig` and `sortbib`'s `onintr` are now defined as `void`, as
  they are declared. `inv`'s `recopy` now returns 0 after a call to an error
  function that does not return; before, it returned nothing.
- `tbl`, `spell`, `spellin` and `spellout` are compiled with `-Dunix`, which
  upstream's compiler defines and this one does not. `tbl` compiles its
  `SIGPIPE` handler only when `unix` is defined, and without it `spell.h`
  uses the Honeywell's table, of `int`s shifted by up to 31 bits.

What the machine needed:

- `tbl` keeps the PDP-11's limit of 30 format lines in a table, under
  `#if defined(pdp11) || defined(i286)`, where the VAX has 100. Its tables
  of each line's columns take 10K at 30 lines and 32K at 100.
- `spell`, `spellin` and `spellout` each hold a table of 50000 bytes, and
  `dprog` one of 52000. Each has a 4K stack, which leaves room in its 64K
  for its arguments and stdio's buffers. `refer` reads a reference into 4.5K
  of its stack, below the 1K used by its `main` and by the parts of `hunt`'s
  code that it runs. `sortbib` reads a record into 9K of its stack. Each of
  these two has a 16K stack.

Bugs, which the PDP-11 has too:

- `indxbib` moved `db.ia_` to `db.ia`, but `inv` writes `db_.ia`. So
  `indxbib` said it could not move the file, and left the index under names
  that nothing looks for.
- `inv` writes the offset of each reference in the index's `.ic` file as an
  `int`, or as a `long` once the file passes 64K. `getw` reads the `int`s as
  signed, so an offset past 32K became a negative number. `hunt` compares it
  with the offsets it holds for the first key, so such a reference was found
  by one key but not by two. The `long`s were written with `putw`, two bytes
  each, though `inv` counted four, and were read with `getw`. `inv` now
  writes `long`s from 32K on, four bytes each, and `inv` and `hunt` read
  them that way.

Upstream behaviour that is left as it is:

- `nroff` with no `-T` does not move up the page, so the sides of a box that
  `tbl` draws come out below the table. `nroff -T37 | col` draws them.
- `eqn`'s page is formatted like the others, without `eqn`, although
  upstream's Makefile runs `eqn` first. The build machine has no `eqn`,
  because `eqn` keeps pointers in `int`s, so the equations show as they are
  written, between dollar signs. `tbl`'s page has its table formatted
  without `tbl`, as upstream's Makefile has it.

`tests/programs` has the system:

- lay out a boxed table with `tbl`;
- set an equation with `neqn` for `nroff`, and with `eqn` for a typesetter;
- index `/usr/dict/papers` with `runinv`, cite two of its references with
  `refer` in a document for `-ms`, and look one up with `lookbib`;
- index references of its own with `indxbib`, then 4000 more, whose index's
  `.ic` file is 43K, and find and cite the last one;
- sort references with `sortbib` and print them with `roffbib`;
- find misspelt words with `spell`, American and British, and in a list with
  `spellout`, and make `hstop` again with `spellin`;
- find wordy phrases with `diction`, and one with `explain`;
- measure a document with `style`;
- lay out C with `indent`.

## Disks and file systems

Next come the programs that read a disk or a file system directly, and
`fstat`.

| Where | |
|---|---|
| `/bin` | `disklabel` |
| `/sbin` | `dcheck`, `icheck`, `ncheck`, `clri`, `badsect` |
| `/usr/sbin` | `quot`, `makewhatis` |
| `/usr/bin` | `fstat` |
| `/mdec` | `wduboot` and `sduboot`, the boot blocks that `disklabel -B` writes |

`disklabel` prints a disk's label, either the kernel's copy or, with `-r`,
the copy on the disk. It also writes a label: from a description in the form
it prints (`-R`), from that description after an editor has changed it
(`-e`), or with the boot block (`-B`). On the system itself, `disklabel` is
how a partition is marked as a file system, because the kernel mounts only
partitions that the label marks as file systems ([disks](disks.md)).

Like upstream's, `disklabel` writes through the raw device of the disk's
partition `a`. In multi-user mode the kernel does not open a disk's raw
device for writing while the block device is mounted (securelevel 1,
`sys_inode.c`). The root file system is partition `a` of its disk, so that
disk's label can be written only in single-user mode, where `init` sets the
securelevel back to 0. Another disk's label can be written at any time, but
the kernel refuses a label that moves or shrinks one of its open partitions.
A disk with no label gets its first label with `-r`, after `-W`. `-r` writes
the sector directly, because the kernel writes a label only over an existing
one. `-W` is needed because the one partition such a disk has is open by
`disklabel` itself, and the new label makes that partition smaller ([the
system makes itself](self-hosting.md#a-disk)).

Its `-w` option, which writes the label for a type of disk that
`/etc/disktab` describes, has no use here: upstream's `disktab` describes
DEC's disks, and is not installed. A description has no line for the number
of sectors on the disk, so a label made from a description computes that
number from the cylinders, which cover the whole drive. `tools/mkdisk.py`
instead gives the size of the system's PC partition as that number. So on a
disk shared with another system, `disklabel` would let a partition reach
into the other system's part. The kernel now refuses such a label, as it
refuses to read one ([disks](disks.md#whose-disk-it-is)), and `disklabel`
says "No space left on device".

`-B` writes `/mdec/wduboot` (for an IDE disk) or `sduboot` (for a SCSI
disk), both made from `hdboot.s`, to the first sector of partition `a`,
which is the first sector of the system's PC partition. So a disk can be
made bootable from the system itself; `/boot` is a file to copy onto it.
`disklabel` called its `Warning` function with one to three arguments of
different sizes, and the function took six `int`s. It now takes a variable
argument list, as `fsck`'s functions do.

`icheck` reads every inode of a file system, from its raw device or from a
file, and reports whether each block is in exactly one file or on the free
list. With `-s` it rebuilds the free list. `dcheck` reports whether each
file's link count equals the number of directory entries for it. `ncheck`
names the files with given inode numbers, or every file. `clri` clears an
inode. `badsect` makes a file that owns the block holding a bad sector, so
that the block is not given to anything else; `fsck` then keeps that file as
an ordinary file.

`badsect` passes the block number to `mknod` as the device number of a file
of type `IFMT`. The kernel stored it where a device number goes, in the
inode's first address, and `fsck` takes that address as the block. On the
PDP-11, whose longs have their high word first, the device number is the
address's low word; on the 286 it is the high word. So `fsck` read block 750
as 49152000 and threw the file away. The kernel's `mknod` now sets the whole
address for that type.

`dcheck` lists inode 1, as the Seventh Edition's did: `mkfs` makes inode 1,
"a historical hack", an allocated file with no links, and such files are
what `dcheck` lists. `quot` adds up the blocks and files of each user. These
programs are the Seventh Edition's, and had bugs on the PDP-11 too:

- `dcheck` read the inodes twice, and treated them as directories both
  times. So the second pass, which compares each link count with the entries
  the first pass counted, never ran, and `dcheck` found nothing wrong except
  entries for inodes out of range. It also read only a directory's first
  block, and used that block for every block after it.
- `icheck` counted the double indirect blocks twice in the total it reports
  as used, and the triple indirect blocks not at all.
- `ncheck` read the superblock's 1K block into a structure less than half
  that size, overwriting what follows the structure, and printed the number
  of a block it could not read as an `int`.
- `clri` read zero bytes when it checked that an inode could be read:
  `read(f, buf, DEV_BSIZE != DEV_BSIZE)`.
- `badsect`, given a sector out of range, said so in an endless loop.
- `icheck`, `ncheck` and `quot` read the superblock using the size of its
  structure. A raw device here refuses that, since it transfers whole
  sectors only ([disks](disks.md#devices)). They now read the block the
  superblock is in, as `dcheck` does. That also stops `icheck -s` from
  writing whatever follows the structure in its memory over the rest of the
  block.
- `quot` never recorded each user's number, so a user with no name showed as
  `#0`. It sorted users by name, which a user with no name does not have. It
  also put the name of user 300 one past the end of its table of 300. Its
  default file system, used when it is given none, is `/dev/rwd0a` here,
  where it was the PDP-11's `rxp0a` and `rxp0h`.

`fsck` is 4.3BSD's, adapted for 2.11BSD's file system. It had bugs of its
own, on the PDP-11 as well as here:

- 4.3BSD numbers its inodes from 0 to one less than their count, and 2.11BSD
  from 1 to `imax`. `fsck` kept 4.3BSD's bounds, and so left out the last
  inode: its first pass stopped before it, and its check of a directory
  entry treated that inode's number as out of range. The kernel fills the
  superblock's list of free inodes in order and takes from the end. So when
  no more than 100 are free, the next file made gets the highest-numbered
  free inode, which on a new file system is the last. `fsck` then called the
  directory corrupted, and salvaging it threw away the file's entry and
  every entry after it in the same 512 bytes. Those files went to
  `lost+found`, and the file itself was lost: its blocks were put on the
  free list while its inode still had them. `fsck` now uses `imax` for its
  bounds.
- It never corrected the superblock's count of free inodes, which the kernel
  only adds to and takes from, so after a crash or a `clri` the count stayed
  wrong. With `-d` it compared the count, but was wrong by one. Pass 5 now
  counts the inodes that the earlier passes left unallocated, and corrects
  the count as it does the count of free blocks ("FREE INODE COUNT WRONG IN
  SUPERBLOCK").
- When the superblock's list of free inodes named an inode in use, as it can
  after a crash, `fsck` cut the list one entry shorter than it should, and
  to -1 when the first entry was in use. The next time the kernel freed an
  inode, it stored the inode's number over the list's count.

The disk devices belong to the group `operator`, as upstream's `MAKEDEV`
makes them. `disklabel` and `quot` run with that group, as upstream installs
them, so that an operator may run them. The swap areas' block devices belong
to the group `kmem`, for `ps`.

`fstat` lists the files each process has open, its working directory and its
program's text, as upstream's does. It finds a process's user structure the
way `ps` does, in the kernel's slot or at `p_addr`; the PDP-11's `fstat`
read it from the swap device for a process that was swapped out. It finds
the network's sockets in the network's segment, as `netstat` does; the
PDP-11's read them at the click that `_netdata` gives ([programs that read
the kernel](#programs-that-read-the-kernel)). It did not skip a zombie,
which has no user structure: it listed the files of the process before the
zombie, and took the zombie's exit status, which shares a union with
`p_textp`, for its text. It now leaves zombies out.

`makewhatis` is upstream's script. It makes `whatis` with `makewhatis.sed`
from the pages in a directory of manual pages, `/usr/man` unless it is given
another ([nroff and the manual](#nroff-and-the-manual)).

`tests/programs` has a second disk of 3.4 MB, the second drive on the AT
disk controller, with room for a file system in partition `a`, and partition
`e` unused. `disklabel` must print the first disk's label, the same from the
kernel as from the disk, and must be refused when it writes it. On the
second disk, `disklabel` must:

- mark `e` as a file system with `-R`, after which `newfs` makes a file
  system there and `mount` mounts it, which `mount` refused before;
- be refused a label in which `e` runs 7 sectors past the system's PC
  partition, which `disklabel`'s own checks let through;
- give the label a name with `-e`, with a script as the editor;
- write the boot block again after a sector of the kernel has been written
  over it.

`badsect` makes a file of a sector in `e`, which `fsck -y` keeps. `icheck`
must find that sector's block in the file, `ncheck` must name every file,
`dcheck` must find nothing wrong, and `quot` must add up two users' files
and name each file's owner from `ncheck`'s list. In a separate file system
in `a`, `clri` clears the inode of a file; `dcheck` must notice that, and
`fsck` must repair it, along with the count of free inodes. In another file
system there, of 16 inodes, the first file made must get the last of them,
and `fsck` must find nothing wrong once every one is in use. Then the
superblock is put back as it was before the last twelve files were made, and
`fsck -y` must cut its list of free inodes and correct its count. `fstat`
must list the files a `sleep` has open, the processes that have `/etc/motd`
open, `syslogd`'s socket in the UNIX domain and `inetd`'s on the Internet.
Afterwards `tools/fsck.py` must find nothing wrong with the file systems in
`a` and `e`.

## Backups, and the rest of the administrator's

| Where | |
|---|---|
| `/sbin` | `dump`, `rdump`, `dumpdir`, `restor` |
| `/usr/sbin` | `rmt` |
| `/bin` | `chflags` |
| `/usr/ucb` | `gcore`, `window` |
| `/usr/new` | `la` |
| `/etc` | `dumpdates`, writable by the group `operator`, as upstream installs it |

`dump` and `restor` are the Seventh Edition's, as 2.11BSD has them, and use
the format in `protocols/dumprestor.h`: 1K records in blocks of ten, a
header before each file, and a map of the inodes in use and of those in the
dump. `dump` reads a file system through its raw device, which only root and
the group `operator` may do. It copies all of the file system (level 0), or
what has changed since the last dump of a lower level; with `u` it records
the dump in `/etc/dumpdates`. `W` and `w` use that file and `fstab` to say
which dumps are due. A dump goes to a tape, `/dev/rmt8` unless `f` names
another ([tapes](#tapes)); to a file named with `f`; or, with `f -`, to the
standard output, from which `restor rf -` can read it through a pipe, as
`restor(8)` shows for copying a file system. `rdump`, which only root may
run because it uses a privileged port, writes the dump on another machine
through `rsh` and that machine's `rmt`. `rmt` opens a file without creating
it, as 4.3BSD's does, so the file must exist first.

`dump` treats a file as a tape of 2300 feet at 1600 bpi, which holds about
38000 blocks. At that size `dump` asks at the terminal for the next tape and
opens the same name again. `B` gives the number of records a volume holds
instead, and a dump to the standard output has no limit. `dump` reads and
writes with three helper processes, which take turns writing by locking
files in `/tmp` with `flock`, as upstream's do.

`restor r` puts a dump back on a file system, inode by inode: a level 0 dump
on a file system that `newfs` has just made, and each later level on top of
it, removing the files that were deleted in between. `x` extracts the files
it is given from a dump, each into a file named by its inode number in the
current directory. `t` says when the dump was made and from what date.
`dumpdir` lists the files in a dump with their inode numbers, so that the
files can be named for `x`.

These had bugs, on the PDP-11 too:

- `dump` read the superblock using the size of its structure, which a raw
  device here refuses ([disks and file systems](#disks-and-file-systems)),
  and carried on with whatever was in memory. It used a made-up inode
  count, read past the end of the partition, and asked at the terminal
  whether to go on. It now reads the whole block, as `icheck` does. When it
  gave up after that, it printed the disk's name with `%d`.
- A file with a hole where a whole indirect block would be, as `dd seek=300`
  makes, lost its place. `dump` wrote nothing for the missing indirect
  block, and `restor`, counting the file's blocks in order, put everything
  after the hole that much nearer the start: a block written at 300K came
  back at 44K. `dump` now writes a record of no blocks for each indirect
  block that a hole replaces, when the file goes on after the hole. A dump
  made by upstream's `dump` has the fault.
- `B` never worked: with it, `dump` left the tape's length at zero, and
  asked for a new tape after the first block. It now counts the records of
  each volume.
- `restor` wrote the superblock back as a whole block taken from the
  structure, with whatever followed the structure in its memory. It now
  keeps the whole block. `dump`'s message function, `msg`, took five `int`s
  whatever it was given, and now takes a variable argument list.

`chflags` sets the flags the kernel keeps for a file, which `ls -lo` shows:

- `nodump`, which `dump` honours at level 1 and above unless `h` says
  otherwise;
- `uchg` and `uappnd`, which make a file unchangeable or append-only, and
  which its owner may set;
- `schg` and `sappnd`, which do the same, but which only root may set, and
  which nobody can clear in multi-user mode, where the securelevel is 1.

`la` prints the load averages, which it gets with `getloadavg`.

`gcore` writes a core file of a running process without stopping it, or,
with `-s`, stops the process while it writes. Upstream's `gcore` read the
PDP-11's user structure, data and stack at the clicks in the process's
`proc` entry. Here it writes what the kernel's own `core` does: the user
structure and kernel stack, the process's segment table, and each of the
process's own segments, but not the shared code. It finds the user structure
as `ps` does, in the kernel's slot or at `p_addr`, and the segment table in
`pseg` ([programs that read the kernel](#programs-that-read-the-kernel)). It
runs with the group `kmem`. Like upstream's, it will not write a process
that is swapped out. It looked one entry past the end of the process table
before saying a process was not there.

`window` divides a terminal into windows, each with a shell on its own pty.
It is upstream's, which keeps for each window only the lines it shows
(`local.h`). Its screen and its windows take about 15 bytes for each
character position on the screen, and the window it draws frames in and the
one it draws boxes in are each as big as the screen. In 64K of data, that
left room at 80 by 24 for the two windows it starts with and a few more, and
no room at 100 by 30, where it said "Out of memory." and stopped. So it is
the first large-model program ([below](#the-large-model)). Its windows come
from `malloc`, which gets segments from the system, and it runs on a
terminal of 160 by 60. One line of a window must still fit in a segment.
When it would not, `wwalloc` now says there is no memory, where its 16-bit
sum used to wrap around. It used what `sprintf` returns as the name of
`~/.windowrc`. That is the buffer in 4.3BSD's library but a count of
characters in 2.11BSD's, so `window` never read the file. Its `error`
function took eight `int`s, and its command table ended with an initializer
that the compiler refused.

`tests/programs` first checks that a raw disk keeps its device number after
`dd` with `seek` and an open with `O_TRUNC` ([disks](disks.md#devices)).
Then it makes a file system on the second disk's partition `a` holding: a
file of 145K, which needs an indirect block; a file with a hole before its
one block, which needs two; a hard link and a symbolic link; a device; and a
file owned by another user. Then:

- `dump` must copy it to a file, with `u`, and `dump W` must then name it.
- `restor t` and `dumpdir` must list the dump.
- `restor r` must put it on a new file system in `e`, which `fsck` must find
  intact and which must list as the first does, inode for inode, with the
  same files. `dump` and `restor` in a pipe must do the same.
- After a file is changed, a file made and a link removed, a level 1 dump in
  volumes of 1000 records must hold those changes, and restoring it on the
  copy must make the copy the same again.
- A level 2 dump must leave out a file marked `nodump` with `chflags`, which
  a level 0 dump keeps unless `h 0` says otherwise.
- `restor x` must take two files out of the dump.
- `rdump` must write a dump through `rmt` on the same machine, which
  `restor r` puts back intact.
- `gcore` must write a core of a `sleep` that, after the user structure, is
  the same as the core the kernel writes when the `sleep` is then killed
  with signal 6.
- `chflags uchg` must keep a file from being removed or written to until
  `nouchg`.
- `la` must print three averages.

At the terminal, it starts `window`, runs a command in a window on a pty,
and leaves it with ^P `q`.

## Tapes

| Where | |
|---|---|
| `/bin` | `mt` |
| `/usr/ucb` | `tcopy` |
| `/usr/new` | `ansitape`, `vmsprep`, `vmsbackup` |

These programs came with the tape driver, for any SCSI tape drive on the
Adaptec controller ([tapes](disks.md#scsi-tapes-sysi286atstc), `st(4)`). The
programs use drive 0's devices, under upstream's names: `tar` and `dump`
write `/dev/rmt8`, which rewinds when it is closed, and `mt` and `ansitape`
use `/dev/nrmt8` and `/dev/rmt12`, which do not. `mt` moves a tape over
files and records, rewinds it or ejects it, and reports what the driver
knows about it: `SCSI tape drive`, whether the tape is write-protected or
past the early warning near its end, and the last sense data the drive sent.
`tcopy` copies one tape to another, file for file and record for record, or,
given one tape, reports how its records are laid out. `ansitape` writes and
reads tapes with ANSI labels, as VMS uses them, and `vmsprep` lists files
for it to write. Their records have variable lengths, which a fixed-block
drive such as QIC cannot read. `vmsbackup` extracts files from a tape made
by VMS's `BACKUP`.

These had bugs, on the PDP-11 too:

- `tcopy`, given one tape, wrote each record it read to a descriptor it
  never opened. It also read 32K at a time, which `read` returns as -32768
  in a 16-bit `int`, so a fixed-block tape, which fills each read, ended
  after the first read. It now writes only when it copies, and reads 32K
  less a block.
- `ansitape` wrote the second label after each file with the block size
  missing from the call, so whatever was on the stack was used in its place.
- `ansitape c` faulted: its volume label's format asked for a field of 47510
  spaces, in a buffer of 81 bytes, where 4.3BSD's has the owner's `D%C`. It
  has 4.3BSD's format again.
- `ansitape`'s file labels wrote the year as `tm_year` in two digits, but
  `tm_year` has had three digits since 2000, so the year overran the label.
  The year is now two digits, after the character ANSI uses for the century:
  `0` for 20xx, and a space for 19xx.

`tests/tape` has the system read a tape the harness wrote, write tapes with
`tar`, `dump` and `ansitape` on a QIC drive and a DAT drive in 86Box, and
read them back and move over them with `mt` ([building and
testing](development.md#tests)).

## The large model

A large-model program's pointers are all far, and its data may be larger
than one segment ([memory model](memory-model.md) says how it is laid out).
`tools/cc -ml` builds one, and so does the system's own compiler: as
`cc -ml` on the system, and as `tools/cc -ccom -ml` on the machine the
system is built on ([the compiler](toolchain.md#models)). Its C library is
built with the others (`make -C usr/src/lib/libc/i286`), in `obj/nlib/l`,
and with `TOOLS=cross` in `obj/lib/l`. It has the same sources, except that:

- the start-up code, `setjmp`, the signal trampoline, `modf`, `alloca`, the
  byte-order functions and the system call stubs each have a large-model
  form;
- it has its own `malloc` (`gen/lmalloc.c`);
- for the cross compiler, it has helpers for `__huge` pointers
  (`crt/pia.s`).

That `malloc` asks the system for a segment (`segalloc(2)`) and hands out
pieces of it. It grows the segment 8K at a time up to 64K, then asks for
another. So a program can have as much memory as the system gives a process,
2 MB, but no single block larger than 65508 bytes. A freed block is merged
with free neighbours, and `realloc` grows a block in place when the space
after it is free.

What breaks in old C is an argument of the wrong size where no prototype
gives the size: a `0` for a pointer, which supplies two bytes of the four; a
pointer where an `int` is expected; and a function that returns a pointer
and is called with no declaration, so that half of its result is lost.
`tools/lmlint.py FILE...` reports each such call. It compiles each file for
the large model with the compiler's warnings on, and compares the calls
that the warnings name with the definitions in those files, in files named with `-k`, and in
the C library. The library had such calls in `execvp`, `rcmd`, `getmntinfo`,
`daemon`, `ndbm`, `popen`, `scandir` and `strtoimax`; `strtoimax`'s result
was cut to 16 bits in every model. `window` had them where it walks its
variables and aliases. `NULL` is `0L` in this model for the same reason.

`tests/libc` also runs its checks as a large-model program, with more checks
for the model: 400K from `malloc` in blocks, a block of nearly a segment and
one too big, `realloc` in place, and 150,000 bytes reached through a
`__huge` pointer or, with the system's own compiler, which has no `__huge`,
through `SEGADDR`. `tests/ccom` runs, on the system, a large-model program
built by the system's compiler that takes 200K from `malloc`. It also runs
its 1781 checks of the code the compiler generates as a second large-model
program there. By default the system's own compiler builds every program in
the root, so it also builds `window` in the large model.

## less, jove and tip

These are three more of upstream's programs that are used at a terminal.
`less` is from upstream's `local`, so it is installed in `/usr/local`, as
the port's own programs are ([upstream's programs, and newer
ones](#upstreams-programs-and-newer-ones)). Its help file is
`/usr/local/lib/less.help`. Its `h` command shows the file by running
another `less` by name, and `less` is not on the path that root's `.profile`
sets. It is version 61, from 1986, configured by its Makefile as upstream's
is, for BSD's terminal interface and regular expressions. It is a
small-model program with 24K of code. Its notice (`version.c`) lets it be
used and changed freely, but not sold for profit without its author's
written consent.

`jove`, from upstream's `new`, is in `/usr/new`, with `teachjove` beside it.
Its help, the system's `.joverc`, `recover`, which finds what `jove` was
editing when the system went down, and `portsrv` are in `/usr/new/lib/jove`.
It is a medium-model program, where the PDP-11 used six overlays: 88K of
code in two segments, and 27K of data. With its 8K stack, that leaves about
29K for what it allocates. During the build, its Makefile compiles and runs
`setmaps`, which makes its key table from `keymaps.txt`. On the machine the
system is built on, `setmaps` is compiled for that machine
(`tools/build/sh.py`), with `getline` hidden from that machine's `stdio.h`,
which declares a `getline`, while `jove` has its own. Its Makefile set
`SHELL`, the shell that `jove` runs, to `/bin/csh`. The `make` on the
machine the system is built on runs commands with `SHELL`, which the build
sets, so the Makefile now calls `jove`'s shell `JSHELL`.

`tip` and `cu`, one program with two names, are from `usr.bin`. As upstream
installs them, they are set-user-id `uucp`, which owns their lock files in
`/usr/spool/uucp`. `/etc/remote` is this port's own. In it, `com2` is the
second serial port, `tty01`, which `/etc/ttys` leaves free for it, at 9600
baud; `com1` is the first; and `tip -9600 number` dials with a Hayes modem
on the second ([the console](console.md)). `/etc/phones` is upstream's, and
dialling is logged in `/usr/adm/aculog`. `/etc/rc` removes the lock files
left behind when the system went down.

For the cross compiler ([what this compiler
needed](#what-this-compiler-needed)):

- `less`'s `signal.c` undefines the `off_t` that the Makefile defines as
  `long`, before it includes `signal.h`, whose `sys/types.h` declares the
  type.
- `jove`'s `TermError`, called with an argument or without, is variadic, as
  its functions written with `varargs.h` are.
- `tip` casts the null pointer it passes as a `char *`.

`tests/programs` has `less` copy files through, as it does when it is not at
a terminal, and, at the terminal, find a line and show its help. It gives
`jove` a line and has it write the file. It has `tip` take the second serial
port and release it.

## kermit, rn and inews

Upstream's `new` lists these three as optional (`OPTDIR`), so its
Makefile does not build them. Here `new`'s Makefile builds and installs
them after everything else (`OPTINST`).

### kermit

`kermit` is C-Kermit 5A(188), from `new/kermit5.188`. It is built with
the makefile's `bsd211` target, which leaves out the help text, the
script language, UUCP login scripts, character set translation, raw
(unprotocolled) send, and network connections. Without the script
language there is no `-C` option: kermit reads its commands from the
terminal, a file or a pipe.

It is installed as `/usr/new/kermit`, set-user-id `uucp`, like `tip`.
It locks a serial line the way `tip` and UUCP do: with a file such as
`LCK..tty01` in `/usr/spool/uucp` (`uucp.h`'s `LOCKDIR`), which
`/etc/rc` removes after a crash. Upstream locked in a subdirectory,
`LCK`, which neither `tip` nor UUCP checks.

It is a medium-model program with 107K of code in two segments; the
PDP-11 used four overlays. Its data is limited to 64K, as on the
PDP-11, so it keeps the PDP-11's space savings:

- Its messages are in a separate file, `/usr/new/lib/kermit5.sr`
  (11K). `mkstr` and `xstr` take them out of the C source during the
  build (`ckustr.sed`).
- Buffers that are smaller on the PDP-11 (`#ifdef pdp11`) are smaller
  here too (`#if defined(pdp11) || defined(i286)`): the wildcard match
  table (50 files, not 1000), the `connect` input buffer (1.5K, not
  4K), and the file name buffers. At full size, data and the 8K stack
  left only 2.7K for `malloc`, and sending a second file failed. Data
  is now 46K, which leaves about 9K.

Its licence allows using, changing and giving it away, but not selling
it or including it in a product sold for profit without Columbia
University's permission.

### rn and inews

`rn` is version 4.3 with the NNTP patches, from `new/rn`. It is built as
`rrn`: it reads news over NNTP from a news server on another machine,
since this system has no news spool of its own. The server's name is in
`/usr/new/lib/rn/server`, or in the `NNTPSERVER` environment variable.

What is installed:

- In `/usr/new`: `rn`, `rrn` (a link to `rn`), `newsetup`,
  `newsgroups`, `Pnews` and `Rnmail`.
- In `/usr/new/lib/rn`: the help files, `getactive` and the rest, and
  `inews`, the NNTP client from `new/nntp`, which `Pnews` posts with.

NNTP's server programs are in [the NNTP server](#the-nntp-server).

Upstream ships `rn` as `Configure` leaves it, but without `Configure`'s
answers (`config.sh`) or `config.h`. The port adds `config.sh` with this
system's answers, and `config.h`, the `Makefile` and the scripts as
`Configure` generates them from those answers:

- rrn, the NNTP client.
- Portable: the scripts find programs through `PATH` and get the
  machine's name from `hostname` when they run, so one root works on
  any machine.
- The domain `uucp` for a host name that has none, as `Configure`
  suggests.
- The organization from `/usr/new/lib/rn/organization`, which the site
  writes, or from `ORGANIZATION`.

`nntp/common/conf.h` has the same server file and domain; it had
another site's.

Two build details:

- `config.h`'s `#undef` lines have no value after the name. This `cpp`,
  like 2.11BSD's, rejects one.
- `make` does not regenerate the scripts. The `.SH` files that generate
  them read `/etc/passwd`, and a build on another machine
  (`tools/build/sh.py`) would rewrite that to a path on the build
  machine.

`rn` is a medium-model program: 86K of code in two segments (two
overlays on the PDP-11) and 26K of data, which leaves 30K for `malloc`.
It keeps the PDP-11's space savings (`#if defined(pdp11) ||
defined(i286)`), including dropping its subject cache, with one
exception: a group's count of unread articles stays a `long`, not a
`short`, because groups on today's servers have more than 32767
articles.

Upstream's two Makefiles both built `clientlib.o` in `nntp/common`.
`inews` still does, in the small model. `rn` now builds its own
medium-model copy.

### Changes for the compilers

See [what this compiler needed](#what-this-compiler-needed).

- `kermit`: the three functions that format messages from the message
  file use `stdarg.h`. Its own `perror` is declared the way `stdio.h`
  declares it.
- `kermit`: the makefile put `CFLAGS=` in front of the flags for
  `ckudia.c`. `ckustr.sed` took that word as the source file's name, and
  `-DBSD43` was lost. The rule now passes the flags alone.
- `rn`: signal handlers return `void`. `common.h` no longer declares
  `sprintf` as `char *` or `fseek` as `long`. Two files had a semicolon
  after `#ifdef`, which this `cpp` rejects.

### File dates after 1999

C-Kermit 5A sends each file's date with it, and got the year wrong
after 1999: it added 1900 to `tm_year` only when `tm_year` was under
100, so 2026 went out as 0126 and the receiving Kermit dated the file
2032. It now always adds 1900.

### Tests

- `tests/programs` checks that `kermit` prints its version, which it
  reads from its message file, and that it locks the second serial port
  while using it and removes the lock after.
- `tests/programs` also runs two kermits across a pty, as `tests/uucp`
  does with two uucicos. The client sends `/bin/sh` as binary and a
  text file as text to a kermit server, gets the text file back, and
  tells the server to finish. Every copy must match its original byte
  for byte and keep its date.
- `tests/network` runs a small news server on the host
  (`tests/network/nntpd.py`) with one group of two articles. `inews`
  posts to it, `newsetup` makes a `.newsrc`, `rn -c` finds the unread
  articles, and root reads them with `rn` at a terminal.
- On the system, `tests/self/progs.sh new` builds and installs all
  three with `new`'s Makefiles and checks that they match the root. For
  that, `tools/srcmk.py` puts `nntp/inews`, which `new`'s Makefile
  names, and `nntp/common`, which `inews` and `rn` compile from through
  `../`, into the system's `/usr/src`.

## The NNTP server

`nntpd` is the server of NNTP 1.5, from `new/nntp`. With it come
`mkgrdates`, `nntpxmit` and `nntpxfer`. It serves the news that a news
system keeps, to readers such as `rn` and to other servers. Upstream's
tree has no news system, neither B news nor C news. So `nntpd` serves
whatever is in `/usr/spool/news`, however it got there. It hands the
articles that are posted or offered to it to B news's programs, which
must be installed for that.

What is installed:

- `/usr/new/lib/nntpd`, which `inetd` runs. `/etc/inetd.conf` does not
  list it, as upstream's does not. A machine that serves news adds:

  ```
  nntp stream tcp nowait root /usr/new/lib/nntpd nntpd
  ```

- In `/usr/new/lib/news`: `nntpxmit`, which offers a server the
  articles named in a queue file, with `shlock`; `nntpxfer`, which asks
  a server for its new articles and fetches the ones it does not have;
  and `mkgrdates`, which writes the dates of the groups that `nntpd`
  reads for `NEWGROUPS`. Its manual page says that version 1.4 stopped
  using it, but 1.5's server reads the file.
- The manual pages of `nntpd`, `mkgrdates`, `nntpxmit` and `rn`'s
  `getactive`, in `/usr/new/man`.

What `nntpd` reads and runs, all of it B news's (`nntp/common/conf.h`):

- `/usr/lib/news/active`, the groups, and `/usr/spool/news`, the
  articles.
- `/usr/lib/news/history`, with its database, `history.dir` and
  `history.pag`, for message-ids: `ARTICLE` with one, `NEWNEWS`, and
  whether it already has what `IHAVE` offers.
- `/usr/lib/news/nntp_access`: who may read and who may post. With no
  file, no one may. `nntp/support/access_file` is an example.
- `/usr/lib/news/inews` for `POST`, and `/usr/bin/rnews` for `IHAVE`.
  It runs them as the user `news`, and will not post if there is no
  such user. Upstream's `conf.h` named another site's user.

`nntpd` is a small-model program: 48K of code and 22K of data. With the
8K stack, that leaves about 34K for `malloc`. `nntpxfer` is built as
upstream left it, saying what it does as it goes (`DEBUG`).

The manual pages are made from the `.dst` files by `doc/config.sh`,
which upstream's `Makefile` ran. It now has this system's paths, and the
pages it made are kept in `doc`. `make` does not make them again: a
build on another machine (`tools/build/sh.py`) would change the paths in
the script to ones on that machine. `make pages` makes them.

### Dates after 1999

NNTP's dates have two digits for the year: `NEWNEWS` and `NEWGROUPS`
take `YYMMDD`.

- `nntpd` takes a year under 70 to be in the 2000s. It took every year
  to be in the 1900s.
- When it turns a time back into a date, it writes the year's last two
  digits. It wrote 126 for 2026.
- `nntpxfer` sends `NEWNEWS` two digits for the year.

B news's history file has two digits for the year too, and `NEWNEWS`
compares its dates as text. So it cannot order dates from both sides of
2000. That is the file's format, and is left.

### Changes for the compilers

See [what this compiler needed](#what-this-compiler-needed).

- Signal handlers return `void`, in `nntpd` and `nntpxmit`.
- `nntpxmit` set stdio's error flag by its old name. It uses 4.4BSD's,
  `_flags` and `__SERR`.
- `strerror` is declared where `nntpxmit` and `shlock` use it.
- `nntpxfer` had no rule to build it. Its `Makefile` links it with the
  dbm library, and defines `BSD43`, for `fd_set` and `h_addr_list`.

### Bugs fixed

With 16-bit `int`s:

- `NEWGROUPS` compared the dates, ten digits, with `atoi`. It uses
  `atol`.
- `nntpd` took a netmask as an `int`, and lost its high 16 bits: a mask
  of 255.255.0.0 gave a shift of 0.
- `mkgrdates` read and wrote the size of the active file with `%d`.
  `nntpxfer` worked out its dates in `int`s and printed them with
  `%d`.

The others:

- `mkgrdates` put no `/` between the spool directory and the group. So
  every group seemed to have no articles, and none was new. When it
  had no record of its last run, the size it compared was not set.
- `nntpd`'s access check did not set the variable that says a subnet
  matched. If the stack held that value, the `default` line was
  skipped.
- `XHDR` over a range that went past the group's last article read on
  past the group's articles.
- The reply to a bad distribution list in `NEWGROUPS` had no code.
- `nntpxmit` took any header that begins with `M`, such as
  `Mime-Version:`, for the message-id. It compared one character.
- `nntpxfer` never fetched the first article on its list, and its list
  could run one past its end at 4096.
- `nntpxfer` read the host's address list after a failed connect, when
  it had none because the address was given as numbers.
- `support/Makefile`'s install did not say which file to install.

### Tests

`tests/network` gives `nntpd` news as B news would keep it: the files
are written by hand, and a small program, `mkhist`, makes the history
database as B news does. B news's `inews` and `rnews` are stand-ins
that keep what they are given.

- A reader's session: `LIST`, `GROUP`, the article commands with
  numbers and message-ids, `XHDR`, `NEXT` and `LAST`, `NEWNEWS` and
  `NEWGROUPS` with dates after 1999, `IHAVE` for an article it has and
  one it does not, and `POST`, which reaches `inews` as the user
  `news`.
- `nntpxmit` offers it two articles from a queue file. `nntpd` has the
  first and takes the second. Then the queue is removed.
- `nntpxfer` fetches from the news server on the host
  (`tests/network/nntpd.py`). The history database has one of its two
  articles already, so it fetches the other.

That test found a bug in the kernel. `nntpxfer` waits for the server
with `select`, for up to 30 minutes. A `select` of more than 546 seconds
returned at once: `hzto()` kept its count of clock ticks to 16 bits only
on the PDP-11, and on the 286 the count became negative.

## rcs

`rcs` is RCS version 4, from `new/rcs`. Upstream's `new` Makefile lists
it among its default programs (`STDINST`), and so does this one. It
installs `ci`, `co`, `rcs`, `rlog`, `rcsdiff`, `rcsmerge`, `ident`,
`sccstorcs` and the `merge` script in `/usr/new`, and their manual
pages in `/usr/new/man`. As upstream has it, `rcsclean`, `rcsfreeze`
and `snoop` are not installed.

Each program is small-model. On the PDP-11 they used separate
instruction and data space, with no overlays. `ci`, the largest, has
42K of code and 37K of data. With the 8K stack, that leaves about 19K
for `malloc`. The PDP-11's settings are kept: log messages of up to 1K
(`SMALLOG`), and file names of 64 characters and paths of 256
(`#if defined(pdp11) || defined(i286)`). Those are this system's own
limits.

Its author's notice, in each source file, forbids selling or
distributing it without his written permission
([COPYRIGHT](../COPYRIGHT)).

### Dates after 1999

RCS 4 wrote a revision's year as `tm_year`, the years since 1900, with
`%02d`, so 2026 went out as 126. `rlog` and the `$Date$` keyword cut
the date at fixed places, and printed it wrongly. Now:

- A year from 2000 on is written in full: `2026.11.28.12.00.00` in the
  RCS file, and `2026/11/28 12:00:00` from `rlog` and in keywords.
  Years before 2000 keep two digits, so old RCS files read as before.
  RCS 5 writes dates the same way.
- `ci -k` reads a four-digit year back from a file's keywords.
- A `-d` option takes a date as `2026/11/28`, the form `rlog` prints.
  The date parser took four digits before a `/` as a time, HHMM, unless
  the last two digits were over 59. That held only for 1960 to 1999.

RCS compares dates field by field as numbers, so a revision of 2026
comes after one of 1999.

### Changes for the compilers

See [what this compiler needed](#what-this-compiler-needed).

- The message functions use `stdarg.h`: `error`, `faterror` and the
  rest in `rcslex.c`, `rcsdiff`'s `fterror` and `sccstorcs`'s `quit`.
  Callers passed from none to five arguments after the format.
  `rcsbase.h` has their prototypes.
- RCS has its own `fputs` and `fprintf`, which stop the program on a
  write error. They are declared the way `stdio.h` declares them.

One bug fix: `ci -k` read the file name after `$Log:` into a 64-byte
buffer with a limit of 256.

### Tests

- `tests/programs` checks in two revisions, dated 1999 and 2026. It
  runs `co`, `rlog`, `co -d` with a date in 2000, `rcsdiff`, `rcs -n`
  and `ident` on them. A second check runs `rcsmerge`, which runs
  `merge`, `diff3` and `ed`, and `ci -k`.
- On the system, `tests/self/progs.sh new/rcs` builds and installs it
  with its own Makefiles and checks that it matches the root.

## Printers, and the rest of upstream's

Next come the rest of upstream's programs that need nothing the 286 lacks:
the line printer spooler, `rmail`, `error`, `sendbug`, `trpt` and `trsp`,
and, from `local`, in `/usr/local`, `afio`, `cxref`, `ddd`, `mtools`,
`qterm`, `welcome`, and `sz`, `rz` and `crc`. All are small-model programs.

`lpr`, `lpq` and `lprm` queue, list and remove jobs, and `lpd` prints them.
As upstream installs them, they are set-user-id root and set-group-id
`daemon`, which owns `/usr/spool/lpd`. `lpc` stops and starts the queues,
`pac` adds up what each user printed, and `lptest` writes the ripple pattern
of characters that a printer is tested with. The text filters, `lpf` and
`necf`, are in `/usr/libexec/lpr`. The filters' Makefile installs the
filters for Versatec and Varian plotters only when asked (`installv`).

`/etc/printcap` is upstream's. Its `lp` entry writes to `/dev/lp0`, the
first parallel port ([the console](console.md#the-parallel-port)). A printer
on a serial line is set up like the file's second entry, which is commented
out. A printer on another machine is one whose entry names that machine with
`rm`, and `lpd` sends the job there. `/etc/rc` always starts `lpd`, as
upstream's does. First it removes `/dev/printer`, the socket through which
`lpr` tells `lpd` about a job, which an `lpd` that died leaves behind.

`lpd` logs through `syslogd` to `/usr/adm/lpd-errs`, which the distribution
creates. Each printer's daemon writes its filters' error messages to the
file that the printer's `lf` names, which `lpd` opens for each printer as it
starts. Upstream's `lp` entry named `/usr/spool/lpd/errs`, which nothing
creates, and `lpd` complained about it on the console in the middle of
`rc`'s line. It now names `lpd-errs`, as upstream's other entries do.

`lpr` will not print a program or an object file, which it recognised by the
VAX's magic numbers; `lp.local.h` now gives it the 286's (`A_MAGIC` and
`A_OBJECT`). When `lpd` takes a job from another machine, it opens the block
device of the spool's file system to see how much room it has. As in
upstream, the kernel refuses that while the file system is mounted and the
security level is 1. `lpd` says so in `lpd-errs` and takes the job without
checking. The first time a printer printed, its daemon set the mode of the
lock file it had just made from a `stat` that had failed, that is, from
whatever was on the stack (`printjob.c`). So printing could turn off a
printer, or its queue. The daemon now reads the lock's mode from the lock.
Accounting (`af`) goes to a file that must be created first, owned by
`daemon`, the user the filters run as.

`rmail` hands `sendmail` a mail message that came by UUCP, with the address
it came by ([UUCP](#uucp)). `error` reads a compiler's messages and inserts
each into the source file it refers to, as a comment, or says which ones it
could not place. `sendbug` mails a bug report, which the user fills in from
a form in the editor, to the maintainer of the 286 port, `jeff@flitton.dev`;
upstream's mailed `bugs@2BSD.COM`. `bugfiler`, which files the reports where
they are received, and its `unixtomh` are installed with it, as upstream
installs them, with upstream's address.

`trpt` prints what the kernel kept of the latest events on TCP connections
that have `SO_DEBUG` set, as `rsh -d` sets it. On the 286 the kernel keeps
the last two (`TCP_NDEBUG`). Each is a segment sent or received, or a
request from the connection's user, with the state it left the connection
in. The kernel keeps them whether or not it is compiled with `TCPDEBUG`;
that option only makes it print them on the console as well. The trace
belongs to the network code, in the network's own segment ([programs that
read the kernel](#programs-that-read-the-kernel)). `trpt` reads it through
`/dev/kmem` with that segment's number in the high 16 bits of the address,
where upstream's read at the symbol's value alone. `trsp` does the same for
connections of SPP, from the Xerox protocols, which this kernel does not
have: `trsp` says that `/unix` has no names for it. It is installed as
upstream installs it.

From `local`:

- `afio` writes and reads archives in `cpio`'s format, and takes more care
  with a damaged one.
- `cxref` lists where each name and constant in C files is used. Its three
  passes are in `/usr/local/lib/cxref`.
- `ddd` copies as `dd` does, with two processes, one reading while the other
  writes.
- `qterm` asks the terminal what it is, and identifies it by the answers in
  `/usr/local/lib/qtermtab`.
- `welcome` greets the user with the load, the date and the time, drawn with
  `curses`.
- `sz` and `rz` send and receive files over a serial line with ZMODEM,
  YMODEM or XMODEM, and `crc` prints the 32-bit CRC of files.
- `mtools` reads and writes MS-DOS diskettes: `mdir`, `mcopy`, `mformat`,
  `mmd` and the rest. Its drive table (`devices.c`) is set up for the 286:
  `A:` and `B:` are the two drives' raw devices, `/dev/rfl0` and
  `/dev/rfl1`, which it reads and writes a track at a time. It reads the
  diskette's geometry from its boot sector, whatever format the driver has
  found the diskette to be ([disks](disks.md)).

Their licence notices ([COPYRIGHT](../COPYRIGHT)): `afio`, `cxref` and
`qterm` may not be sold, and `ddd` is for non-commercial use. `sz` and `rz`
are free for non-commercial and educational use, and ask a fee for each
serial port used for commercial or administrative work.

What the 16-bit `int` broke ([what the PDP-11 let programs
assume](#what-the-pdp-11-let-programs-assume)):

- `afio` built a time and a size from the two 16-bit halves in an old binary
  header by shifting an `int`, which lost the high half. To print a size in
  megabytes it divided by 1024 * 1024, which is 0.
- `mtools`' `mdir` printed the year minus 1900, 126 for 2026, which is one
  digit more than its buffer has room for. It now prints the last two
  digits.
- `mtools` keeps a cluster of up to 8K on the stack while it writes one, and
  `afio` keeps 8K there while it copies a file into a directory (`-p`). With
  the 8K stack that a program has unless it asks for more (`-stack`,
  [executable format](executable-format.md)), the stack ran over the data
  below it, and `mtools` wrote at the wrong offsets on the diskette. Both
  are now linked with a 16K stack, as `ftpd` and `Mail` are.

Two of `ddd`'s bugs would show on any machine. It opened the file it writes
with `O_CREAT` and no mode, so the file got whatever mode was on the stack.
And it said it had failed after a finished copy when the process that read
the end of the input was not the one the shell waits for; which of the two
processes reads the end is a matter of chance.

`qterm`'s Makefile links it by running `ld` itself, with `crt0.o` and the C
library. On the machine the system is built on, `tools/build/ld.py` stands
in for that `ld`, as the stand-ins for `as` and `cpp` do. That script runs
the system's own `ld` with the root's libraries or, for the cross compiler,
the cross compiler's `cc`, which brings its own libraries.

For the cross compiler ([what this compiler
needed](#what-this-compiler-needed)):

- The functions that pass their arguments on to `printf`, each called with
  different numbers of arguments, are now variadic: `lpr`'s `fatal`, `lpd`'s
  `status` and `frecverr`, `lpq`'s `standout`, `error`'s `error` and
  `inquire`, and `sz` and `rz`'s `vfile` and `zperr`.
- The plotters' filters declare `clear`'s parameter.
- `trpt` and `trsp` cast the address of the control block they pass.
- `trpt` prints the sequence numbers, which are `long`, with `%lx`. It names
  each of a segment's flags with a string of its own, where its macro put
  the flag's name inside a string, as a preprocessor of the time did and the
  system's does not.

`tests/programs` has `lptest` write its ripple, `crc` sum two files, `cxref`
list a program's names, `error` put a compiler's error message into the
source, `afio` write an archive and read it back, `ddd` copy 160,000 bytes,
and `welcome` greet. It has `mtools` format a diskette in the second drive,
copy files to it and from it, and make and remove a directory; the test then
reads the file that `mtools` left there from the diskette's image, as MS-DOS
would. At the terminal, `qterm` asks the terminal what it is.
`tests/network` sets up a printer that is a file, and the same printer
reached through the network (`rm=localhost`, which `/etc/hosts.lpd` lets
in). `lpr` queues jobs to both, `lpq` lists them, `lprm` removes one, `lpc`
stops and starts the printing, and `pac` adds up the pages. `rmail` and
`sendbug` mail a user, and `trpt` shows the trace of an `rsh -d`.

## troff, graph and plot

`troff` is the version of `nroff` for the C/A/T phototypesetter, built from
the same sources (`usr.bin/roff`). It reads its fonts' width tables from
`/usr/share/font`, which `usr/src/share/font` installs as upstream has them.
Each table is a PDP-11 `a.out`. `troff` skips its 16-byte header with
`8 * sizeof (int)`, which is still 16 on the 286, and reads the 224 bytes of
widths after it. `usr/src/share/fontinfo` installs `/usr/share/fontinfo`,
the Versatec's font settings, which nothing here reads. `troff -t` writes
the phototypesetter's codes to the standard output, and `troff -a` writes an
approximation in ASCII. Without either option it opens `/dev/cat`, which the
286 does not have, and says "Typesetter busy." `tc` shows what `troff -t`
wrote on a Tektronix 4015, and `tk` pages `nroff`'s output on a 4014,
waiting for Return at the end of each page and at the end of the output.
`vgrind` formats program listings for `troff`; `vgrind -f` writes what it
would give `troff`. `mkfont`, which makes a width table from a font's widths
(`troff_font`), is built but, like upstream's, not installed.

`graph` draws a graph of pairs of numbers as `plot(5)` commands, and `plot`
gives them to the filter for a terminal or plotter: `tek`, `t4013`, `t300`,
`t300s`, `t450`, `bgplot`, `gigiplot`, `aedplot`, `hp7221plot`, `hpplot`,
`implot`, `crtplot`, which draws with `curses`, and `dumbplot`, which draws
with characters on any terminal. `plottoa` and `atoplot` turn `plot(5)` into
text and back. `libplot` has the `plot(3)` routines for each device, and
`-lplot` for `plot(5)` itself. It is built in the three models, as are
`libmp` (`mp(3)`, integers of any size) and `libvmf` (`vmf(3)`, virtual
memory kept in a file, as 2.11BSD's `ld` used it).

`tn3270` is a `telnet` that acts as a 3270 terminal to an IBM host, and
`mset` prints the keyboard map for `MAP3270`. `tn3270` is built with
`genbsubs.c`, the C version that its Makefile has beside the PDP-11
assembly. Its notice
asks that the documentation say that copying and distribution are by
permission of the University of California and of Gregory Glenn Minshall
([COPYRIGHT](../COPYRIGHT)). `ansitape` and `vmsbackup` came with the tape
driver ([tapes](#tapes)).

What the 16-bit `int` broke ([what the PDP-11 let programs
assume](#what-the-pdp-11-let-programs-assume)):

- `dumbplot` scaled by `LINES * y`, which is more than an `int` holds once
  `y` is past 1365, and `aedplot` scaled by its screen's pixels shifted up
  12 bits. Both now compute in `long`s.
- `libmp` adds into a `long` and takes its two halves through a structure,
  `struct half` in `mp.h`, whose high word came first, as the PDP-11 stores
  a `long`. The 286 stores the low word first, and `mp.h` now gives that
  order for the 286.

Bugs that would show on any machine, and showed on the 286:

- `hpplot`'s macro that scales a point cast only the difference to `int`,
  and passed a `double` to a function that takes an `int` and two pointers,
  which the function then wrote through.
- `dumbplot`, `bgplot`, `gigiplot` and `hp7221plot` declared `closepl` as a
  variable (`sig_t closepl;`), and handed whatever was on the stack to
  `signal` as the interrupt handler.
- `libvmf` called `calloc` with no declaration, which in the large model
  lost the segment of the pointer it returned.

`t300`, `t300s` and `t450`, the filters for DASI's terminals, fall off the
end of `main`, so their exit status is whatever was left, as upstream's is.

For the cross compiler ([what this compiler
needed](#what-this-compiler-needed)):

- `tn3270`'s `call` and `printoption` are changed as `telnet`'s are, its own
  `KS` and `KE` are renamed so that they do not clash with `curses.h`'s, and
  `count - = n` is now `count -= n`.
- `tk`'s `ex` is `void`, as `tc`'s is.
- `plottoa` casts the pattern it passes to `dot`.

`tests/programs` has `libmp` compute 2 to the 100th and other results in
each model, `libvmf` keep 40 segments in 4 buffers in each model, and a
program draw with `libplot` in each model; `plottoa` and `atoplot` turn the
drawing into text and back. It links that program with each device's library
in each model. `graph` draws the squares, `dumbplot` shows the graph, and
each filter draws it. `troff -a` and `troff -t` set a line, which `tc`
shows. `vgrind` formats a program, and `mset` prints a map. At the terminal,
`tk` pages a file and waits for Return.

## ve

`ve` is a screen editor with the modes and the most used commands of `vim`
(`ve(1)` has the list): counts, registers, operators with motions and text
objects, the visual modes, `.`, undo and redo of the last 40 changes,
searches with patterns, and colon commands, among them `:s`, `:g`, filters
and reading from a command. It is this port's own program, in
`usr/src/local/ve`, and compiles with either compiler.

- **The file is not in its data segment, nor all in memory.** The text is in
  4K blocks, each holding whole lines one after another. A table records
  what is known of each block: how full it is, how many lines it holds, and
  its neighbours. To look at or change a line, `ve` copies it to a buffer in
  the program's own data (`text.c`). The blocks in memory, and the table,
  are in segments that `ve` asks the system for (`segalloc(2)`). `ve` is a
  medium-model program with far pointers in one file and five assembly
  routines (`fmem.s`): two that copy through far pointers, one that looks
  for a byte, and `read` and `write` with a far address. `ve` keeps as many
  blocks in memory as the cache holds: 128K unless `:set cache` says
  otherwise, from 32K to 960K. When there are more blocks, those not
  used recently go to a file in `/tmp`, which is unlinked once it is open,
  and are read again when they are needed. So `ve` is no larger with a file
  of several megabytes than with one of 128K. That matters where the kernel
  swaps whole processes and several people are editing. For a file that fits
  in the cache, as most do, the file in `/tmp` is never made. The text can
  be up to 16 MB in total: the file, the registers and what undo keeps.
- **A full `/tmp` is caught where something can be done about it.** A new
  block gets its memory when it is made, moving another block to `/tmp` if
  needed. When that block cannot be written, the text does not grow: a file
  being read is kept as far as it was read and marked read-only, so that it
  is not written back cut short; a change is made without being kept for
  undo; and `ve` says so. Reading a block back never needs room: one place
  in memory is kept free for it, and the block that then goes out takes the
  place in the file of the block that came in, if it has no place of its
  own.
- **A file is read as it is needed.** Enough of it to fill the window is
  read before the window is shown, and the rest while nothing is being
  typed. Movement over the part already read happens at once; a search reads
  as far as it goes; anything else, such as `G` or a change, waits for the
  rest, and ^C ends the wait. `:q`, `:e` and `:n` do not wait.
- **Undo keeps lines, not commands.** A command's change is recorded as one
  run of lines: where it starts, how many lines it is now, and the lines it
  was before. To undo it, the current lines and the saved lines are
  exchanged, a line at a time so that no memory is needed, and the record
  then serves to make the change again (`edit.c`). When there is no memory
  to keep a change, the change is made all the same, and `ve` says that it
  cannot be undone.
- **The screen is its copy of the terminal**, a byte for each character and
  one for whether it is in standout, in two more segments, so a window can
  have up to 65,000 character positions. Each row is built as it should look
  and compared with the copy, and only what differs is written. A line
  inserted or deleted, or the window moving over the file, is done with the
  terminal's scrolling region or its insert line and delete line
  (`screen.c`). It uses termcap, and knows the usual sequences of the cursor
  keys, Home, End, Insert, Delete, Page Up and Page Down, whatever the
  terminal's entry says. A long line is not folded: the window moves
  sideways.
- **It reads `$HOME/.verc`** for `:set` commands, and on a hangup writes
  what was being edited to *file*`.save`.

Timings on the emulated 286, with a file of 20,000 lines and 960K, and the
cache at its default of 128K, so that seven eighths of the file is in
`/tmp`:

- The window appears at once, and `:q` takes half a second.
- Reading the whole file takes 13 seconds: 8 for the file and 5 to put most
  of it in `/tmp`. Writing it takes 13.
- Deleting half its lines and undoing that takes 40 seconds.
- A search that goes through the whole file and finds nothing until the end
  takes up to 25 seconds, when every line begins as the pattern does.
- `:%s/abc/X/g` takes 74 seconds.
- A `:g` that deletes every third line takes 110 seconds.

Each pass over the file reads a megabyte from `/tmp` and writes back what it
changed. A file that fits in the cache has none of that. The editor's own
time for work on such a file is about a tenth more than when all the text
was in memory; that tenth is what finding a block in the cache costs.

`tests/ve` tests `ve` on the machine the system is built on. There `ve` is
built from the same sources, with `tests/ve/host` in place of the 286's
segments and terminal. It runs 115 checks, each of which types keys at `ve`
and compares the file it wrote, or the screen it drew as a terminal would
show it. `tests/programs` runs `ve` on the system.

## Games

The system also has the games of `usr/src/games`: all 38 of upstream's,
which make 41 programs when the programs that go with them are counted.
`games/pdp` is written in PDP-11 assembly.

| Where | |
|---|---|
| `/usr/games` | `adventure`, `arithmetic`, `atc`, `backgammon`, `banner`, `battlestar`, `bcd`, `boggle`, `btlgammon`, `canfield`, `cfscores`, `cribbage`, `factor`, `fish`, `fortune`, `hack`, `hangman`, `hunt`, `mille`, `monop`, `morse`, `number`, `phantasia`, `ppt`, `primes`, `quiz`, `rain`, `robots`, `rogue`, `sail`, `snake`, `snscore`, `teachgammon`, `trek`, `warp`, `worm`, `worms`, `wump`, and the scripts `wargames` and `words` |
| `/usr/games/lib` | `hunt.driver`, which `hunt` starts; `busy`, which `snake` runs to ask how busy the system is; `words1`, which writes the `sed` script that `words` runs; and the games' data, score files and logs |
| `/usr/man/cat6` | the games' manual pages: those of `usr/src/man/man6`, and those of `atc`, `battlestar`, `hack`, `phantasia` and `sail`, which keep their pages with their sources |
| `/usr/dict` | `words`, the word list that `hangman` and `words` use, that `boggle`'s dictionary is made from, and that `look` searches; `connectives`; and the `README` |

`/usr/dict` is not in upstream's source tree. It is on upstream's `/usr`
tape, and was imported from there unchanged as `usr/dict`
([the upstream branch](upstream.md)). The root file system has `words`,
`connectives` and the `README`, with the modes and owners they have on
the tape. It does not have `web2` and `web2a`, Webster's Second and its
phrases, 3.4 MB together: no program reads them unless asked to, and the
root file system on the tests' disks has no room for them. `refer`'s
papers and `spell`'s lists in `/usr/dict` came with their programs
([what documents go through](#what-documents-go-through)).

Each game is installed as its Makefile installs it:

- `fortune`, `hack`, `phantasia`, `robots` and `rogue` run as `daemon`,
  mode 4711;
- `sail` and `snake` run as `daemon`, mode 4755;
- `warp` runs as `bin`;
- `mille` and `rogue` belong to the group `staff`.

The score files and logs of the games that run as another user belong
to that user. All of them are created as their Makefiles create them:
empty where the Makefile copies `/dev/null`, as for `cfscores`, mode
777, and `battlestar.log`, mode 666. `/usr/games/lib` belongs to the
group `staff`, as on upstream's tape, and so do the files put in it,
because a new file takes its directory's group.

`atc`'s Makefile is 4.3BSD's, and 2.11BSD's games Makefile leaves `atc`
out. `atc`'s Makefile installs `atc` as `/usr/games/hide/atc`, mode
4700, for `dm`, the program that decides when games may be played, and
makes `/usr/games/atc` a link to `dm`. 2.11BSD has no `dm`. Here `atc`
is `/usr/games/atc` itself, set-user-id `games` with mode 4711, and its
games and scores are in `/usr/games/lib/atc`, mode 700, as the Makefile
has them. `atc`'s scanner needs `yywrap` from lex's library, `libln`,
which the Makefile now builds.

Four games are medium-model programs, where the PDP-11 had them in
overlays: `hack`, with 141K of code in three segments and 43K of data;
`rogue`, 71K and 25K; `phantasia`, 74K and 24K; and `warp`, 74K and 28K.
The rest are small-model programs; the largest is `sail`, with 51K of
code.

Files that the Makefiles make during the build are made here on the
machine the system is built on. Where a game has its own program that
writes text or C, that program is built for that machine, as `yacc` and
`lex` are. Files that are not text are written by tools of this port's
own, laid out as the 286 has them:

- `fortune`'s `fortunes.dat` is made from `scene` and `obscene` by
  `strfile -r`, and `tools/strfile.py` does that job here. The file
  holds the number of fortunes and the offset of each, as longs, then
  the text. The `-r` puts each section's fortunes in a random order,
  which `fortune` follows, taking the next fortune each time it is run.
  `strfile` seeds its random number generator with the time;
  `tools/strfile.py` shuffles the way `strfile` does, but with the C
  library's `rand()` from its first number, so that each build makes the
  same file. The file is upstream's except for that order.
- `monop`'s cards, `cards.pck`, are packed by `tools/initdeck.py` as
  `initdeck` packs them. The bytes are the same as upstream's file
  except for the order of the words in a long, and a pointer. `monop`
  sets the pointer when it reads the file, and upstream's file has
  whatever `initdeck`'s memory held there; `initdeck` now writes it as
  0.
- `phantasia`'s files are made by its `setfiles` when it is installed;
  here `tools/setfiles.py` makes them. They are its file of characters,
  with the one `<null>` character, the file that records where the grail
  is (both hold structures with doubles), and the empty files.
  `setfiles` never seeds `rand()`, so the places it picks come from the
  library's sequence from its start, which is the same here. Parts of a
  structure that `setfiles` did not set were written with whatever its
  stack held; it now writes them as 0.
  Its help, `phant.help`, is formatted with `tbl` and `nroff -Ttn300`.
  `tbl` kept the pointers that three of its functions return in `int`s,
  so it could not run on the machine the system is built on, whose
  pointers are longer. The functions are declared now, and the help's
  two tables are laid out there as they are on the 286.
- `battlestar` keeps the descriptions of its places and things in
  `/usr/games/lib/battle_strings`. Its own `mkstr` makes that file from
  three of its source files, taking the strings out of them and leaving
  each string's offset in the file. Here the file is the same, byte for
  byte, as upstream's.
- `warp`'s star maps are made by its `sm` from pictures of them,
  `cribbage`'s instructions by `nroff`, and `atc`'s grammar and scanner
  by `yacc` and `lex`. The maps and the instructions are the same as
  upstream's.
- `boggle`'s dictionary, `bogdict`, holds the words of `/usr/dict/words`
  that `boggle` can use, with `qu` written as `q`; `sed`, with
  `boggle`'s `sfile`, picks them. `boggle`'s `comp` writes each word as
  the number of letters it shares with the word before, followed by the
  rest. The dictionary is the same, byte for byte, as upstream's.
- `hack`'s Makefile runs each file through the preprocessor and then
  through `hack`'s own `crypt`, which shortens words in its messages,
  "experienced" to "xprncd", to save room on the PDP-11. The build does
  the same. When the system's own compiler builds the programs, `cc -E`
  is the system's own preprocessor, `/lib/cpp`. The system's headers
  give the cross compiler its conventions in `#pragma` lines with
  instructions in strings, and `crypt` took the "and" in `alloca`'s
  `#pragma` for a word. With `-Di286` it leaves preprocessor lines
  alone. `hack.onames.h`, which `makedefs` writes, is in the tree as
  `makedefs` writes it.
- `hack` and `monop` also run their C through `xstr`, as their Makefiles
  do. `xstr` gathers the strings into one array so that only one copy of
  each is kept. `backgammon`'s Makefile has `ex` put the day it is built
  in `message.c`. Here `message.c` is compiled as the tree has it, with
  the day of upstream's own build.

`adventure` is made on the system, by its users, as it was on the
PDP-11. Its Makefile builds a program that is run once. That run reads
the game's text, `glorkz`, into its tables, saves itself with them as a
new program, `advent`, and puts the messages after the program; the
game reads them from its own file as it plays. The Makefile then
installs `advent` as `/usr/games/adventure`. A player suspends a game
with the same `save`, which writes the game as a program that takes it
up again. The build makes the first program, and the root file system
has it as `/usr/games/lib/adventure/a.out`, with `glorkz` and a Makefile
of this port's own (`tools/build/adventure.mk`). That Makefile does the
rest as upstream's does, with `echo y | ./a.out` and `install -s`. So
the game is there once root has typed

    cd /usr/games/lib/adventure; make install

and answered nothing: the Makefile answers "y" to "got the data.  save
as "advent"?". `strip` leaves `advent` as it is, because it has no
symbols, and so leaves its messages too.

`save` writes an `a.out` for the PDP-11, the VAX or the Z8000, and
`adventure` has an `#ifdef i286` of its own for the 286's. It writes the
header and the code from the program file it was run as, and the data
segment as it is in memory, all of it initialized. On the PDP-11 the
heap follows the BSS, and was saved with it. Here the stack and the
arguments lie between the BSS and the heap, and the heap starts higher
the more room the arguments and the environment take. So:

- the first run moves its break up by the most they can take, 3 times
  `NCARGS` and a click, before it reads `glorkz`;
- `save` writes the heap after the segments;
- when the saved program starts, it reads its heap back to where it
  was. Every run's break starts below that address.

`advent`, and a suspended game, is 99K with the messages, as upstream's
is on the PDP-11.

What the compiler needed:

- `arithmetic`'s `delete` was declared `void` and defined as an `int`.
  `number`'s `cprint` and `atc`'s `yyerror` now declare that they take a
  string.
- `battlestar` used `switch` on a pointer to a function, a signal
  handler; it is an `if` now. `trek` used `switch` on a pointer to a
  function used as a number, which is now cast. 11 of `trek`'s commands
  returned what `printf` or `out` returns in some places and nothing in
  others; they now return nothing.
- `cribbage`'s `msg` and `addmsg`, and `hack`'s `panic`, found their
  arguments by stepping from the address of the first one. They are
  variadic now, with `stdarg.h`.
- `hunt` declares its signal handlers `void` before they are used, and
  casts a null pointer that it passes as a string. `robots`, `atc` and
  `monop` cast handlers that take a `char` or return an `int`.
  `terminal.c` gives `hunt`'s `sendcom` the arguments it used to leave
  off.
- `monop` reached the members of a square's description through a
  `char *`; the pointer now has the structure's type. `teachgammon`
  declared, without a size, an array it never used.
- `libln`'s `reject.c` declared `lex`'s variables inside its first
  function, and PCC let the next function use them. It now declares
  them outside the function, for the 286 as for the PDP-11.

What the 286 needed, each in an `#ifdef i286` where the PDP-11 has code
of its own:

- `battlestar` takes the PDP-11's branch, which reads its descriptions
  from `battle_strings`; they would not fit in its data segment.
- `rain`, `worms`, `wump` and the `hunt` driver take the PDP-11's branch
  for their random numbers. The other branch divided `rand()` by 2^31,
  or shifted a 16-bit `int` right by 16, which gives 0.
- `hangman` chooses a word at a random offset in `/usr/dict/words`. It
  takes the PDP-11's branch, which makes the offset a `long` from two
  `rand()`s. The other branch uses one, which here is at most 32767, a
  sixth of the file, so every word would have come before "ceramic".
- `monop` saves a game by writing all of its data from address 0 to the
  break, and restores a game by reading it back over the same memory.
  On the 286 the stack lies between the BSS and the heap, so reading it
  back would write over the stack `monop` is running on. Now the data
  and BSS, and the heap, are written separately, each with where it
  begins, and only the same `monop` can read them back. `sendmail`
  freezes its configuration the same way ([mail](#mail)).
- `atc` kept 100 scores of 528 bytes each on the stack, 52K. They are
  allocated now, only as many as it keeps, 18.
- `canfield` declares `random()` as a `long`. Undeclared, its result was
  taken from the low word, so it was negative half the time, and it was
  used as an index into the deck.
- `quiz` takes the time as a `long`, and its low word for the step
  between questions. It used to read the second of two `int`s, which is
  the PDP-11's low word and the 286's high word. `adventure` seeds
  `rand()` the same way: with the high word, every game played within
  the same 18 hours went the same way.
- `adventure`'s `ran` declared `rand()` as a `long`. The PDP-11 returns
  a `long`'s high word where an `int` is returned, so there `ran` took
  the number as the high word and something else as the low word, and
  the result was still positive. Here the number is the low word and the
  high word is whatever DX held, so the result was negative half the
  time, and every chance the game takes with `pct` would pass. `rand()`
  is an `int` now.
- `robots` flushed typed-ahead input with `TIOCFLUSH` and a null
  pointer, through which the kernel reads which of the terminal's
  queues to flush. Here the kernel reads 0, which means both queues, so
  the screen `robots` had just drawn was thrown away before it had all
  been sent: there was half a field and no help beside it. It now
  flushes the input queue, `FREAD`, as its comment says and as `mille`
  does.

Bugs, which the PDP-11 has too:

- `arithmetic` took a NUL for the end of its input, as `getchar`
  returned in the Sixth Edition, so once its input had ended it asked
  questions for ever. `arithmetic`, `wump` and `battlestar` left with
  `exit()`, and so with whatever status was on the stack.
- `canfield` and `cfscores` gave `lseek` a user's offset in the score
  file as an `unsigned`, where `lseek` takes a `long`, and printed the
  scores, which are `long`s, with `%d`.
- `backgammon` and `teachgammon` set the terminal's speed for termcap
  from `old.sg_ospeed`, where `old` is an `int` holding the terminal's
  flags. PCC used the member's offset anyway, and so got the flags' high
  byte. They take the speed from the terminal's modes now.
- `btlgammon` read up to five moves into an array of five and ended the
  list with a sixth.
- When a player resigned to the bank, `monop` decided whether to take
  the houses off by looking at a square's type in an element of the
  player's list of property beyond its end. It looks at the square now.
  `monop` also had `stat` write into an array smaller than
  `struct stat`, gave `ctime` a time where `ctime` takes the time's
  address, and gave `wait` nothing where `wait` takes a pointer.
- `hunt` gave `htonl` a user ID as an `int`. It looks for a game by
  broadcasting and waiting a second for an answer, in `recvfrom` with an
  alarm, and takes an interrupted call to mean there is no game. But
  `signal` makes an interrupted call restart, so with no game running
  `hunt` waited for ever and never started one. The alarm now interrupts
  the call (`siginterrupt`).
- `battlestar` buffers its input with `setbuf`. The C library, 4.4BSD's
  since patch 499, writes out pending output before a read only when
  the input is unbuffered or line-buffered, so the prompt did not appear
  until a line had been typed. `battlestar` now writes out its output
  before it reads.
- `adventure`'s first run reads its "y" from a pipe, so the library does
  not write out its question before it reads. The question was still
  waiting when `save` saved the program, and every game began with "got
  the data.  save as "advent"?". Upstream's own `advent`, on its tape,
  has this. A game suspended while its output went to a file or a pipe
  saved its pending output too. `save` now writes out pending output
  before it saves.
- `hack`'s Makefile made its directory and put nothing in it. Without
  `perm`, its lock file, `hack` will not start, and without `data`,
  `help`, `hh` and `rumors` it can tell the player nothing. They are
  installed now, with an empty `record` and the directory `save`, as
  hack's `READ_ME` says.

What upstream does that is left as it is:

- `hack` says "xprncd".
- In its turn, `fortune` reaches the empty string after the last fortune
  of `scene`, and after the last of `obscene`, and prints nothing.
- `rogue` locks its scores by creating `/usr/games/lib/rogue.lock`.
  Running as `daemon`, it cannot, because the directory belongs to root,
  as on upstream's tape. It tries five times, says "cannot lock score
  file" each time, waits for a space after the first, and then goes on
  without the lock.

`tests/programs` has 24 checks that play the games that can be played
from a file:

- `banner`, `bcd`, `ppt` and `morse` must write a message as their
  pictures and sounds; `number` must name a number; `factor` and
  `primes` must give factors and primes; and `arithmetic` must refuse a
  range that is too large.
- `fortune` must give the first two fortunes, in the build's order.
- `quiz` must list its subjects from its index, `wump` must take a "y"
  for its instructions, and `wargames` must answer.
- `cfscores`, `snscore`, `robots`, `hack` and `sail` must read their
  empty score files and logs, and `busy` must find the system idle.
- `atc` must list its games and the scores it comes with.
- `phantasia` must list its monsters from their file, and its
  characters from the file `tools/setfiles.py` made.
- `words` must find the words that can be made from the letters of
  another.
- `boggle` must find every word of its dictionary, all 113, on a board
  it is given.

`adventure` must be made and installed by `make install` in
`/usr/games/lib/adventure`, take a few moves and say its score, and
suspend a game, which must start again as a program and tell the player
to wait. `look` must find words in `/usr/dict/words`, which it searches
when it is given no file.

At the terminal:

- `battlestar` must describe where it starts, from `battle_strings`,
  and leave when told to quit;
- `hack` must ask whether the player is experienced, and leave at the
  end of its input;
- `rogue` must show its scores, after it has failed to lock them;
- `robots` must draw its field with its help beside it, and `hangman`
  its board, and each must leave when it is interrupted.

`tests/network` has `hunt` look for a game on the Ethernet, and find
none.

## The compiler

`cc` and the programs it runs are on the system, with `ar`, `ranlib`,
`nm`, `size` and `lorder`, `/usr/include`, and the libraries for each
model. [The compiler, the assembler and the linker](toolchain.md)
describes each one and where it comes from. `cc`, `/lib/cpp`, `ar`,
`ranlib`, `nm`, `size` and `lorder` are upstream's. What they needed:

- `cc` has `-ms`, `-mm` and `-ml` to choose the model. It tells the
  compiler passes, the assembler and the linker which model it is,
  takes the start-up code from `/lib`, `/lib/m` or `/lib/l`, and runs
  the assembler without the PDP-11's `-V` and `-u`. In the large model
  it defines `__LARGE__` for the preprocessor, and `NULL` as `0L`; in
  the medium model, `__MEDIUM__`.
- `/lib/cpp` defines `i286` and no other name of its own, which is what
  the system's programs were compiled with. It keeps its macros in
  memory, not in a file through `libvmf` as on the PDP-11. `#if`
  arithmetic is done in a `long`, as it is when the PDP-11's compiler
  compiles `cpp`; the cross compiler would make it 64 bits and call
  routines the library does not have. A macro's kind, a number up to 9,
  is kept in a four-bit field that is now declared unsigned. The
  PDP-11's compiler and the system's own treat a bit field as unsigned,
  whatever its declared type. To the cross compiler a four-bit `char` or
  `int` field is signed, so 8 was -8, and a macro without arguments was
  never found again. No other bit field in the tree holds more than a
  signed one can. An `#if` whose value was not 0 but whose low 16 bits
  were all zero, such as `#if 0x10000`, was false, because the `long`
  was converted to an `int`. A file's name with its directory was
  copied into 256 bytes, whatever its length. And `cpp` now reads the
  lines it writes to say where it is, such as `# 12 "file"`, as
  `#line`. hack's Makefile needs this, because it compiles the output
  of `cc -E`.
- `/lib/cpp` is a small-model program. It keeps the text and names of
  its macros in two segments it gets from the system (`segalloc`). Each
  segment grows 4K at a time up to 64K; going past that is an error.
  Its own data segment holds the table of names, its buffers, and its
  list of macros that must not be expanded again. Upstream's `cpp` kept
  all of this in its data segment, with the table as a patricia tree,
  and ran out of memory on eight of tcsh's files, the kernel's
  `machdep.c`, and files of `top`, `ntpd` and `rwhod`. tcsh's headers
  and the system's give it 1,221 macros, whose names, text and tree
  nodes took 57K where the small model leaves about 52K. The table is a
  hash table now, at 14 bytes per name in the program's data; the worst
  of those files uses about 30K of the 47K there is. `cpp` reads a file
  1K at a time and writes 2K at a time, where it read 246 bytes and
  wrote 256. It skips over comments, text that `#if` leaves out, and
  identifiers a stretch of the buffer at a time, where it fetched each
  character through a function. A `\r` in the text is kept wherever it
  falls; one at the start of a read used to be dropped. Given on the
  286 the same files and flags as on the machine the system is built
  on, it writes the same output, byte for byte.
- `size` adds up the segments. The text is the sum of the code
  segments, the data is the part of the last segment that is in the
  file, and the bss is the rest of that segment. For a medium-model
  program it also gives each text segment, as it gives the PDP-11's
  overlays.
- `ranlib` reads the segment table as well as the header to find an
  object file's symbols.
- `ar` copied a member through an 8K buffer on its stack, which is all
  the stack the 286 gives a small-model program. What it read ran over
  the end of its data, and `libI77` was not built ("temporary file: Bad
  file descriptor"). It now uses the PDP-11's 2K.
- `nm` needed nothing more than the headers
  ([programs that read the kernel](#programs-that-read-the-kernel)), and
  is given `ar`'s headers for a library. In a program it shows a
  symbol's segment after its name, as it shows the PDP-11's overlay.

`tests/programs` compiles a program of two files on the system and runs
each build: with and without `-O`, through a library that `ar` and
`ranlib` made there, by way of `cc -S` and the assembler, and for the
medium and large models. `tests/ccom/self.sh` has the system build the
compiler itself, and everything that goes with it, from source, twice
([the system makes its own
compiler](toolchain.md#the-system-makes-its-own-compiler)).

These came with the compiler, because they needed it:

- `liby`, for a parser with no `main` or `yyerror` of its own, in both
  models, with the other libraries; and `libl.a`, a link to `lex`'s
  `libln.a` as upstream installs it, so that `-ll` finds it.
- `mkdep`, a script that has `cc -M` write a Makefile's dependencies,
  and `lint`, upstream's script that says why there is no `lint`.
- `calendar`: a program in `/usr/libexec` that writes patterns for
  today's and tomorrow's dates, and a script that passes the user's
  `calendar` file through `/lib/cpp` and `egrep`. `/usr/adm/daily` runs
  it for every user each night, as upstream's does.
- `learn`, with the lessons from `share/learn` in `/usr/share/learn`:
  files, the editor, `vi`, more about files, the `-ms` macros, `eqn`
  and C. A C lesson has `cc` compile what the user types, and runs it.
  Two of the C lessons link it with `getline.o` or `getnum.o`. Upstream
  compiles those when the lessons are installed; here the build has the
  system's compiler make them (`tools/ncc`). For the cross compiler,
  `learn` needed three declarations fixed: a `FILE *` that was given as
  `NULL`, a signal handler that returned nothing and was not `void`, and
  its own `system`, whose argument is `const` in `stdlib.h`.

The manual has the pages for `cc`, `cpp`, `ar`, `ranlib`, `nm`, `size`,
`lorder`, `mkdep`, `calendar` and `learn` as upstream wrote them, with a
paragraph in `cc`'s page for `-ms` and `-mm`. `as(1)`, `ld(1)` and
`a.out(5)` are written for the 286 (`bin/as/i286`, `bin/ld/i286`);
upstream's describe the PDP-11's assembler, its overlays and its
format. The Makefiles of `bin/as` and `bin/ld` install them, with
`a.out(5)` installed with `ld` as `ar(5)` is with `ar`, and `man`'s
Makefiles do not have upstream's pages.

## Fortran

`f77` is on the system, with its libraries `libF77`, `libI77` (and
`libI66`, for Fortran 66's way of input and output) and `libU77`, and
the three programs that write Fortran: `ratfor`, `efl` and `struct`.
[Fortran in the toolchain](toolchain.md#fortran) describes how `f77`
makes a program. `f77`, `f77pass1` and `efl` are medium-model programs,
where the PDP-11 had overlays. `ratfor`, and `struct`'s two passes,
`structure` and `beautify`, are small-model programs. What they needed:

- `f77pass1` writes `c1`'s trees with the 286's types, whose modifiers
  take three bits where the PDP-11's took two. It writes the space and
  the initial values of the data as `c1`'s own lines of assembly, which
  `as` takes as defined where it has seen them declared.
- `f77` reported that a program was made when `ld` had failed: it
  exited with the compiler's status, not with `ld`'s.
- `libF77` does not set up the PDP-11's floating point unit (`ldfps`) at
  the start. `flmax`, `dflmin` and the rest give IEEE's values. `rand`,
  `irand` and `abort` use the PDP-11's code, whose `int` is 16 bits as
  the 286's is. `libI77` keeps a format in 300 bytes, as on the PDP-11,
  and does not look for `'EOF'`, a constant of three letters.
- When reading a namelist, `libI77` gave `l_read` each variable's count,
  length and type as `int`s, where `l_read` takes `long`s, as on the
  PDP-11. This `f77` has no `NAMELIST`; the library has it for a later
  one.
- The libraries that programs built by the cross compiler are linked
  with (`TOOLS=cross`) do not include these three. No program is linked
  with them on the machine the system is built on, and their calls pass
  a `char *` where something else is declared, which the cross compiler
  stops at.
- The libraries are built for the small model only, as Fortran programs
  are. Their Makefiles make no profiled library, which `f77 -p` does not
  link a program with. They do not join each object file with
  `ld -x -r`, which the system does not have.
- `struct`'s first pass, `structure`, handed out each block of its
  memory starting two bytes into the block's own header. The first
  thing stored in the block wrote over the header, and what came after
  went anywhere: `structure` ran to the end and printed nothing. A block
  now starts after its header.
- `efl` keeps its messages in `/usr/share/efl/efl_errorstrings`, as on
  the PDP-11, where its Makefile has `mkstr` put them. `efl` uses the
  PDP-11's code in `error.c` and `dcl.c`, where each message is a string
  that `mkstr` can find. The Makefile does not run `catastrophe`, which
  said how close `efl`'s overlays were to being too big. A message about
  a declaration put the name after the fault, and the message about
  attributes that disagree named no attribute, but whatever was past the
  end of `"x"`.

`tests/fortran` has the system compile and run five programs, and
checks what each prints. They cover:

- control flow: the arithmetic `IF` of each type, the assigned and
  computed `GO TO`, the block `IF` and `DO`, with a register variable
  and without;
- arithmetic and the intrinsic functions;
- subprograms in two files, with `ENTRY`, `COMMON`, `BLOCK DATA`,
  `EQUIVALENCE` and functions of each type;
- characters, an internal file, the standard input, and formatted,
  unformatted and direct-access files;
- and one in Ratfor.

A program of `GO TO`s is run as it is and as `struct` rewrites it, and
`efl` translates upstream's three tests into the output those tests
expect.

The manual has `f77`, `efl`, `ratfor` and `struct` as upstream wrote
them, and section 3f, the libraries' pages.

## Pascal

Berkeley Pascal is on the system:

- `pi` translates a program into code for an interpreter, in `obj`;
- `px` is the interpreter;
- `pix` does both in one step;
- `pxp` pretty-prints a program, and with `-z`, after `pi -z`, shows how
  often each part of it ran.

These programs, and `eyacc`, the yacc their grammars are made with, are
in `ucb/pascal`, and are small-model programs. What they needed:

- `px` is mostly assembly, rewritten for the 286 in `px/i286`, file for
  file and routine for routine after the PDP-11's. `i286/as.s` says what
  on the 286 stands for each of the PDP-11's registers. The
  interpreter's stack is the machine's stack, as on the PDP-11, and
  values on it are laid out as in memory, with a long's low word on top.
  A real is the 287's double. It is converted to an integer as the
  PDP-11 converted one, by truncating toward 0. A real too large for a
  double gives the error that the PDP-11's overflow gave.
- An object file starts with `/usr/share/pascal/npx_header`, 1024 bytes,
  a 286 program that runs `px` on what follows it (`pi/px_header.c`).
  `pi` gives the header the data it needs and the length of the code.
  When `px` is given the object file, it knows it by its magic number
  (`px/int.c`).
- `px`'s stack is 16K, below the memory it allocates for the program;
  the PDP-11's stack grew down toward that memory (`px/palloc.c`). A
  program that goes past the stack stops with `Runtime stack overflow`.
- `px` and `pxp` have their own copies of the V6 library's `getc` and
  `putc`, as on the PDP-11; the 286 versions are in `px/i286`. There
  their `fflush` is named `v6flush`, and `px`'s `free` (which does
  nothing) is named `pfree`, because the C library has both names, in
  the code that its `ctime` brings in with `sprintf`. `pxp`'s `printf`,
  `tree1` to `tree5` and `OYcopy` are written in C in `pxp/i286`, in
  place of the PDP-11's assembly.
- Bugs fixed along the way:
  - `write(i:n hex)` of a short integer gave `pwrite` 0267 for
    `O_WRHEX2`, and 0267 is not one of `pwrite`'s operations.
  - `remove` pushed `unlink`'s argument over the last two characters of
    a name that filled its string, before `unlink` read it.
  - Reading a number at the end of a file that does not end in a
    newline read its last digit again, and then read past the end.
  - `pwrite`'s octal and hexadecimal output took a long's words in the
    PDP-11's order.
  - `pi(1)` gave the wrong name for its file of messages.
- `pxp -c` takes the counts from a core dump of `px`, but finds none
  there: `px`'s data does not have the structure `pxp` looks for, and
  the PDP-11's did not either. When `px` ends with an error, it writes
  `pmon.out` where it would have left a core dump.
- `eyacc` runs on the machine the system is built on, for `pi`'s and
  `pxp`'s grammars. It kept pointers in `int`s, which on a 64-bit
  machine are too small for them, and its tables are larger there
  (`-DHUGE`). The scripts that edit its output, `gram.ex` and `px`'s
  `Emake.ed`, are run by `tools/build/ex.py`, which does what `ex` and
  `ed` would do with them.

`tests/pascal` has the system translate and run six programs, and checks
what each prints. They cover:

- control flow, with a `goto` out of six calls;
- arithmetic of each width, the standard functions, and numbers written
  in each format;
- sets, arrays, records, strings, `pack` and `unpack`, and pointers;
- text files, files of records, a file the program's heading names, a
  temporary file with a number at its end and no newline, and the
  standard input;
- Berkeley Pascal's own routines: `argv`, the clocks, `random` and
  `message`;
- each error `px` finds, with the calls it was in.

`pxp` pretty-prints one of the programs, both plain and with its
profile.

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

It is upstream's, with what the 286 needed:

- It works for the small model only. The kernel's record of where a
  program is, `profil(2)`, records IP, which does not say which code
  segment. `cc -p` with `-mm` or `-ml` says so and does nothing, and the
  second pass refuses it too.
- A function compiled with `-p` calls `mcount` once it has set up its
  frame, passing the address of its counter. The counter is two words of
  data: where the function's count is, which `mcount` finds for it on
  the first call, and the function's address (`lib/ccom/i286/c15.c`,
  `lib/libc/i286/csu/mcount.s`). The counter's address is pushed, as an
  argument is, where the PDP-11 passed it in r0, because `c2` takes a
  register loaded before a call to be dead. `prof` finds a count's
  function at its exact address, as the PDP-11's `prof` did.
- The C code in `libc_p.a` is compiled with `-p`, and its system call
  stubs count their calls (`mkstubs -p`). Its other assembly code is the
  small model's. The time a system call takes in the kernel is counted
  where the program made the call, in its stub.
- `mon.c` is upstream's. `mcount` is in a file of its own, where
  upstream put it after `mon.c`'s assembly. Both are in `libc.a` too, as
  upstream's `mon.o` is, for `f77 -p`, which links with it. `mcrt0.o` is
  `crt0.s` built with `MCRT0` only: upstream joined `mon.o` to it with
  `ld -r`, which the 286's `ld` does not have. `crt0.o` has an `mcount`
  that does nothing, for a program that has a file compiled with `-p`
  but is not linked for profiling.
- `f77 -p` gave the second pass a procedure's name without the `_` that
  its label has, so the counter named nothing, as upstream's `pdp11.c`
  does. `usr.bin/f77/i286.c` gives it the label's name.

`tests/prof` has the system compile a program with `cc -p` and run it.
It checks:

- what `prof` counts for the program's functions, one of them static,
  for the library's `abs`, and for the `getpid` stub;
- that the program's longest function had time;
- that the same object files linked without `-p` write no `mon.out`;
- that `-mm` is refused;
- `f77 -p`.

## The root file system

The root file system holds what upstream's Makefiles install, made the
way 2.11BSD's is made ([the system makes itself](self-hosting.md)):

- first `etc`'s `distribution` (`usr/src/etc/Makefile`), which makes the
  root's directories as `usr/src/etc/dirs` lists them, with their modes,
  owners and groups, then `/etc`, and then the devices with
  `MAKEDEV all`;
- then what `make build` and `make installsrc` in `/usr/src` install;
- and the kernel and `/boot`, as their Makefiles install them.

`/etc` has upstream's `gettytab`, `master.passwd`, `group` and `shells`,
and this port's own `rc`, `rc.conf`, `netstart`, `ttys`, `fstab` and
`motd`, which are in `usr/src/etc` in place of upstream's. Root's
`.profile`, `.cshrc` and `.login`, and the short `/.profile` for the
single-user shell, are upstream's (`usr/src/etc/root`), except for the
erase character: `.profile` and `.login` make it ^H, but only on the
console's screens ([the console](console.md)). Root's `.exrc` is this
port's own, and `etc/root`'s Makefile installs it too. `/etc` also has
the files the Makefiles make: `syserrlst`, the terminal capabilities,
and `passwd` with the password database. As upstream has them, the
capabilities are in `/usr/share/misc/termcap`, and `/etc/termcap` is a
symbolic link to that file. `fstab` names the disk the root file system
is to be on: `wd0`, the first disk on the AT disk controller, unless
`make root ROOTDISK=sd0` makes it the first SCSI disk.

`getpwnam` and the other lookup routines look users up in the password
database, `passwd.dir` and `passwd.pag`. Without it they read
`master.passwd`, which only root may read, so no other user can tell who
owns a file. Upstream makes the database and `passwd` with
`mkpasswd -p master.passwd`, as `distribution` does. On the machine the
system is built on, `tools/mkpasswd.py` makes them, and writes the same
bytes as `mkpasswd` on the 286; `tests/system` checks this.
`/var/run/utmp` exists from the start and is readable by everyone, as
upstream installs it. Otherwise `init` creates it under the kernel's
umask, 026, and only root can run `who`. The root file system has a
`lost+found`, as every file system that `mkfs` makes does, a `/mnt`,
and a `/home` for users.

`/usr/skel` has a new user's `.profile`, `.cshrc` and `.login`, which
`adduser` copies. Upstream's `adduser(8)` names the directory, but
upstream's tree has nothing in it, so these files are this port's own.
`adduser`'s Makefile installs them with `adduser`
(`usr/src/local/adduser`). They are root's files without root's prompt
and paths, and with the same erase character on the console's screens.
Under `tcsh`, `.cshrc` sets the prompt to the user, the machine and the
directory, as in `guest@pc286:~% `. Root's `.cshrc` and `.login` do the
same with `#` at the end. The C shell knows nothing of these `%`
escapes, so it keeps the prompts it had.

Upstream's `rc` is written for the PDP-11, with its buses and network
interfaces. This port's `rc` checks the file systems as upstream's does.
At an automatic boot `fsck -p` checks each file system in `fstab` that
was not unmounted cleanly, the root first and by itself. If `fsck` had
to change the root, which is mounted, `rc` restarts the system with
`reboot -n`, so that nothing the kernel held from before is written over
what `fsck` wrote. Coming up from single-user mode, `rc` checks nothing,
because that was done by hand. Then:

- `mount -a` mounts the rest of `fstab`;
- `quotacheck -a` and `quotaon -a` count and turn on the quotas of the
  file systems that `fstab` marks `rq` ([quotas](#quotas));
- `dev_mkdb` and `ps -U` make the databases of devices and of the
  kernel's symbols that `ps` reads
  ([programs that read the kernel](#programs-that-read-the-kernel));
- the locks that `tip` and `uucp` leave in `/usr/spool/uucp`, and
  `uucico`'s notes of each call, are removed.

Then `rc` reads `/etc/rc.conf`, which names the machine and gives the
Ethernet interface's address, netmask and gateway. It runs
`/etc/netstart`, which sets up the loopback interface and, if `rc.conf`
gives an address, the Ethernet interface and the default route, as
upstream's `rc.conf` and `netstart` do for the PDP-11's interfaces. As
shipped there is no address; it has to be set for the machine. `rc`
makes uucp's two spool directories for the machine's name, if they are
missing ([UUCP](#uucp)). Then, in upstream's order, it:

- starts `syslogd`;
- has `savecore` save the dump a panic left, if `/etc/crash` is a
  directory ([crash dumps](#crash-dumps));
- has `expreserve` save the files `ex` was editing when the system went
  down;
- clears `/tmp`;
- starts `update`, which every 30 seconds has the kernel write the disk
  blocks it holds, and `cron`;
- turns accounting on
  ([the log, and what the clock runs](#the-log-and-what-the-clock-runs));
- starts `inetd`, `lpd` ([printers](#printers-and-the-rest-of-upstreams)),
  and the daemons `rc.conf` asks for
  ([the network's programs](#the-networks-programs)). Among them are
  `named`, which it starts before `inetd` as upstream's does, and
  `sendmail`'s daemon ([mail](#mail)); both are off as shipped.

`inetd.conf`, `hosts.allow` and `hosts.equiv` are this port's own, and
so is a `hosts` file that names only `localhost`. `services`,
`protocols`, `hosts.deny`, `ftpusers` and `ntp.conf` are upstream's
([the network](network.md)).

The programs are:

- `init`, `getty`, `login`, `sh`, `csh`, `ls`, `cat`, `cp`, `mv`, `rm`,
  `ln`, `mkdir`, `rmdir`, `chmod`, `chgrp`, `cmp`, `dd`, `df`, `du`,
  `echo`, `ed`, `grep`, `kill`, `nice`, `od`, `pr`, `pwd`, `stty`,
  `sync`, `tee`, `test` (and `[`), `time`, `who`, `wall`, `write`,
  `date`, `hostname`, `hostid`, `pagesize`, `passwd`, `chpass` (and
  `chfn` and `chsh`), `ps`, `sysctl`, `tcsh`, `expr`, `awk` and `make`;
- in `/usr/bin`: `sleep`, `iostat`, `find`, `crontab`, `at`, `atq`,
  `atrm`, `egrep`, `bc`, `dc`, `yacc` and `lex`;
- in `/sbin`: `mount`, `umount`, `mknod`, `fsck`, `mkfs`, `newfs`,
  `mkpasswd`, `dmesg`, `reboot` and `halt`;
- in `/usr/ucb`: `ex`, `vi` and `view`, one file under three names, as
  upstream has them; `w` and `uptime`, one file under two names;
  `vmstat`, `top`, `logger` and `lastcomm`;
- in `/usr/sbin`: `update`, `vipw`, `chown`, `dev_mkdb`, `pstat`,
  `tracebuf`, `syslogd`, `cron`, `accton`, `sa`, `zic`, `zdump`,
  `exrecover` and `expreserve`;
- in `/usr/libexec`: `atrun` and `acctd`, and in its `find` directory
  `updatedb` and the `bigram` and `code` that `updatedb` runs;
- in `/usr/adm`: `daily`, `weekly` and `monthly`
  ([the log, and what the clock runs](#the-log-and-what-the-clock-runs));
- in `/usr/local`: the port's own `adduser`, `bench` and `ve`.

For the network there are `ifconfig`, `ping`, `route`, `slattach` and
`testnet` in `/sbin`, `inetd` and `arp` in `/usr/sbin`, `telnetd` in
`/usr/libexec`, and `telnet` and `netstat` in `/usr/ucb`. The Makefiles
make the extra names above as links, and also `[` and `halt`. They
install everything as root's unless they say otherwise, as they do for
`at`, `atq`, `atrm` and their queue, which belong to `daemon`, and for
the programs that run with the group `kmem`.

Other sections list the rest:

- the programs that work on text and files
  [above](#programs-that-work-on-text-and-files);
- the other network programs [after them](#the-networks-programs);
- mail's programs [after those](#mail), with mail's files:
  `/etc/sendmail.cf`, `/etc/aliases` and its database, an empty
  `/etc/sendmail.fc` and `/var/log/sendmail.st`, `/etc/Mail.rc`, the
  help files of `sendmail` and `Mail` in `/usr/share/misc`, and the
  directories `/usr/spool/mail` and `/usr/msgs`;
- `nroff`'s macros, its printer tables and the manual
  [after those](#nroff-and-the-manual), and the zone files in
  `/usr/share/zoneinfo` ([time zones](#time-zones));
- the programs for disks and file systems
  [after the manual](#disks-and-file-systems);
- those for backups and the rest of the administrator's programs
  [after those](#backups-and-the-rest-of-the-administrators);
- the games [after those](#games).

The programs are installed without their symbol tables, as upstream's
`install -s` leaves them. `obj/nbuild/syms`, or `obj/build/syms` for
the cross compiler's build, has each program as it was linked, with its
symbols, under the name it is installed as. That is where to look up
the address a program faulted at. On the machine the system is built
on, `install -s` keeps that copy before it strips the copy on the root
file system (`tools/build/install.py`). The kernel loads neither the
symbols nor their names (`kern_exec.c` reads the header, the segment
table and the segments), so a stripped program takes the same memory
and starts the same way. Stripping saves an eighth of the file.
`make root STRIP=no` installs the programs unstripped, for when the
symbols are wanted on the system itself. `/unix` always keeps its
symbols, because `ps` and the rest look them up there
([programs that read the kernel](#programs-that-read-the-kernel)). The
system's own `strip` makes the same file from a program as
`tools/strip.py` does, which `tests/programs` checks on the kernel.

The file system is 24000 blocks of 1K, of which the system uses 16334:

- the programs take 6.3 MB, or 7.4 MB with their symbols;
- the manual pages take 2.5 MB, in about 2750 blocks;
- the games and their files take about 3300 blocks, 1600 of them for
  `fortune`;
- `/usr/include` and the libraries take about 1080;
- `learn`'s lessons take 830;
- `/usr/dict/words` takes 206.

The file system was 8000 blocks until the manual was added, 12000 until
the games were, and 15000 until the compiler was. It was 16400, all that
the tests' 20 MB disks had room for, until `learn`'s lessons were added.
The free space left was then less than the system writes in a night:
the accounting files that `/usr/adm/daily` keeps take 832 blocks by
themselves (`tests/programs`). The tests' disks are 40 MB now. A
machine's own disk is given as many blocks as it has room for
(`make root ROOTSIZE=...`, or `tools/mkfs.py -s`).

## adb

`adb` is upstream's, with its PDP-11 parts rewritten for the 286:

- the disassembler (`opset.c`). It prints the 286's and the 287's
  instructions in `as`'s syntax, which is NASM's, and was compared with
  `ndisasm` over every opcode with each form of operand.
- the registers, from the trap frame at the top of the process's user
  structure (`machine/frame.h`), and the 287's registers, which `$f`
  prints.
- breakpoints: an INT 3 in place of an instruction's first byte.
- the stack. `$c` follows it by BP, the frame pointer that every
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
for `core`, and so does this one, so give the name:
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
(`machine/machdep.c`). `adb -k` reads a crash dump as well, and there
`$c` starts where the dump was taken ([crash dumps](#crash-dumps)). The
`callout.next` script ends its list with `#`, logical negation, as
4.3BSD's `adb` has it. 2.11BSD's `adb` did not have that operator, so
the script printed only the first callout. `#` before anything but a
hexadecimal digit is now negation.

In the kernel, `ptrace` takes the address in the traced process as a
far pointer, whatever the caller's model (`syscalls.tab`). Before it
reads or writes the 287's registers in the user structure, it has the
287 save them there (`fpsync`), as a core dump does.

## Crash dumps

Upstream's `savecore` saves the dump that a panic leaves in the swap
area ([disks](disks.md#crash-dumps)), with the kernel that took it.
`/etc/rc` runs `savecore` at the next start if `/etc/crash` is a
directory or a link to one, as upstream's `rc` does:

```sh
mkdir /usr/crash
ln -s /usr/crash /etc/crash
```

`savecore` copies `/unix` to `unix.N` and the dump to `core.N`, where N
is the number in the file `bounds` there, and then adds one to that
number. It writes in `/usr/adm/shutdownlog`, which `etc`'s Makefile
installs as upstream's does, when the system started again and after
which panic. It then clears the time in the dump, so that the next start
does not save the dump again. A dump is as big as memory, including the
hole from 640K to 1M: 4.4 MB on a machine with 4 MB. If there is a
number in `minfree`, `savecore` saves nothing when the file system has
fewer kilobytes free than that.

Upstream's `savecore` found what it reads in the dump (the time, the
panic message and the kernel version) at the addresses of their
symbols, because the PDP-11 kernel's data is at the start of memory.
This one finds them through the kernel's segments, whose locations are
in the global descriptor table saved in the dump. It takes the dump's
length from the dump's header (`machine/seg.h`), where upstream's took
the size of memory.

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
the process table. On the PDP-11 a dump has the kernel's data at its
start, where `/dev/kmem` has it. Here `adb`, `ps` and `pstat` recognise
a dump by its header, and read each of the kernel's segments from where
the descriptors saved in the dump say it is. `crash(8)` is upstream's,
with the PDP-11's traps, registers and console switches rewritten for
the 286.

## Quotas

The kernel has upstream's quotas, which come from Melbourne. For each
user on each file system that has a quota file, there is a soft and a
hard limit on the kilobytes the user's files may hold, and on how many
files the user may have. A file system has quotas when `/etc/fstab` says
`rq` for it where it would otherwise say `rw`:

```
/dev/wd0d	/home	ufs	rq		1	2
```

At each start, `/etc/rc` has `quotacheck -a` count what each user has on
those file systems, creating the quota file, `quotas` at the top of the
file system, where there is none. Then `quotaon -a` turns their quotas
on, as upstream's `rc` does. After that:

```
edquota quser		quser's limits, in an editor ($EDITOR, or vi)
edquota -p quser a b	a's and b's the same as quser's
quota -v quser		what quser has and may have (anyone, of themselves)
repquota /home		what everyone has there
quotaoff /home		the kernel stops counting there, until quotacheck and quotaon
```

When a process goes past a soft limit, the kernel says so on the
process's terminal and lets it go on up to the hard limit. There a write
or a new file fails with EDQUOT, "Disc quota exceeded". A user over a
soft limit has three warnings. Each login uses one, and `login` has the
kernel print it. With none left, the soft limit acts as a hard
limit until the user is under it again. Root is never stopped. What is
counted is a file's size, as 2.11BSD's kernel counts it, not the blocks
it holds. `quota` and `repquota` show it in kilobytes.

The PDP-11 kernel keeps the quota tables in 8K of their own, which it
maps in at SEG5 to use them (`QUOTAMAP`). This kernel keeps them in far
data, 9K in `param.c`, linked by far pointers. Elsewhere it does as the
PDP-11 kernel does: sizes are in bytes, and each inode's quota is in
`ix_dquot` beside the inode table rather than in it. The kernel's own
data segment holds only the quotas' few pointers and messages. Room for
those was made by leaving out `syscallnames`, which nothing reads and
which the PDP-11 kernel leaves out too. `QUOTA` in `conf/PC` is on as
shipped. A kernel without it fails the quota calls with EINVAL, as
upstream's does, and `login` checks for that.

Upstream's quotas had bugs on the PDP-11 too, which only someone who
used quotas would have met:

- Removing a file gave none of its bytes back. `irele` released the
  inode's quota before `itrunc` freed the blocks, so `itrunc` found no
  quota to give them back to. 4.3BSD frees the blocks first, and so does
  this kernel.
- Freeing more than had been counted, as when quotas were turned on
  without `quotacheck`, wrapped the count around to 4G and put the user
  far over the limit. The count is unsigned, and the test that it would
  not go below 0 was always true.
- The `UNDER DISC QUOTA` message passed a `long` to `%d`, which on the
  PDP-11 prints its high word, 0.
- `qsync` required root, for the sake of the `quota` call, but the
  kernel also calls `qsync` itself when it syncs a file system, so
  `sync` failed with EPERM for anyone else. The `quota` call checks for
  root now.
- Turning quotas off released the quota file's dquots held by every
  user's quota except the quotas that count nothing, root's among them.
  `edquota root` gives root a quota as it does anyone, and then the
  kernel found root's dquot still held and panicked: "closedq: stray
  dquot".
- `edquota` is 4.4BSD's, adapted for these quotas, which have warnings
  where 4.4BSD's have grace times. It never set the warnings, so a user
  given limits had none, and the soft limit on files was a hard limit
  from the start. Now a user under a soft limit is given all of its
  warnings, as a login gives them. `edquota -p` gave each user the
  prototype user's counts along with its limits, because the `quota`
  call sets both. It now gives the limits only.
- `quotacheck` never looked at the last inode, and printed "creating
  quota file" with the error from the open before it. `edquota` and
  `quota` read a user's entry at the uid times the entry's size,
  computed in 16 bits, and so at the wrong place past uid 3276.
  `edquota -p` took an unknown user for uid 65535 and wrote its limits
  there. `quota`'s exit status was whatever `main` left. `quota` passed
  its `printf`'s arguments as `int`s, which the compiler rejects for
  pointers; it uses `stdarg` now.
- `dd` counted a record it could not write as written, and added the -1
  the write returned to the byte count. After "Disc quota exceeded" it
  reported one record too many, and 64K too many bytes.

The `quota` call passes kilobytes both ways, but the kernel and the
quota file count bytes. So when `edquota` sets the usage back, whatever
is over a whole kilobyte is lost until `quotacheck` next counts, as on
the PDP-11.

`tests/quota` boots a system with `/home` on a file system of its own,
gives a user limits there and fills them, logs in as the user until the
warnings are used up, counts again with `quotacheck`, and restarts the
system.

## UUCP

UUCP is upstream's: 4.3BSD's with 2.11BSD's changes (`usr.bin/uucp`).
It is installed as upstream installs it, set-user-id `uucp` and group
`daemon`:

- `uucp`, `uux`, `uulog`, `uuname`, `uusnap`, `uupoll`, `uuq`, `uusend`
  and `ruusend` in `/usr/bin`;
- `uucico` and `uuclean` in `/usr/sbin`;
- `uuxqt` and `uucpd` in `/usr/libexec`;
- `uuencode` and `uudecode`, whose sources are part of UUCP's, in
  `/usr/bin`.

`acucntrl` is not included. It switches a DZ11 or DH11 serial line
between dial-in and dial-out through `/dev/kmem`, and `uucico` runs it
only when `uucp.h` sets `DIALINOUT`, which it does not
([what main leaves out](upstream.md#what-main-leaves-out)). All the
UUCP programs are medium-model programs, where the PDP-11 had `uucico`
in overlays. `uucico`'s code is 63K in the small model with the cross
compiler, and a tenth more with the system's own compiler. The other
programs are linked with the same library of its object files,
`uulib.a`.

Which systems UUCP calls, and how, is set in `/etc/uucp`. The files
there are upstream's, and their examples are meant to be replaced:

```
L.sys		each system: its name, when to call, and how: TCP, a
		direct line (DIR) or a modem (ACU), and what to say to log in
L-devices	the lines and modems: a Hayes modem on tty01, COM2, which
		tip and cu use too, is ACU tty01 unused 2400 hayestone
USERFILE	which files each login and system may read and write; as
		shipped, everyone /usr/spool/uucppublic alone
L.cmds		what another system may run here: rmail, who, uucp, uucico
```

A system that calls this one logs in as a user of its own, whose shell
is `/usr/sbin/uucico`:
`Uname:...:/usr/spool/uucppublic:/usr/sbin/uucico` in `master.passwd`.
It logs in on a serial line through `getty` and `login`, or by TCP
through `uucpd`. `inetd` starts `uucpd` when the `uucpd` line of
`/etc/inetd.conf` is not commented out. As in upstream's file, the line
is commented out.

```
uucp -r file 'sys!~/file'	queue a file for sys's uucppublic
echo hi | uux - 'sys!rmail' user	a letter, by sys's rmail
/usr/sbin/uucico -r1 -ssys	call sys now and do what is queued
uusnap; uuq -l; uulog -ssys	what is queued, and what was done
```

Without `-r`, `uucp` and `uux` start a `uucico` to call at once. The
spool, `/usr/spool/uucp`, keeps what this system sends in two
directories, `D.name` and `D.nameX`, named from the first seven
characters of the system's name as `uuname -l` gives it. uucp's Makefile
makes them when it installs. On the machine the system is built on, that
name is not known: the build's `uuname` prints uucp's own default,
`example`, which is the system's name until `/etc/rc.conf` gives it one.
`/etc/rc` makes the two directories for whatever name the system has
when it starts. `rc` also removes the locks on lines and systems, and
`uucico`'s notes of each call, as upstream's does. `sendmail.cf` is
upstream's, which has no mailer for UUCP. `rmail` accepts a letter that
arrives by UUCP, and a site that sends mail by UUCP makes a `.cf` with
the mailer from upstream's `cf.hosttable/uucpm.m4`.

`/usr/adm/daily` cleans the spool with `/etc/uucp/clean.daily` and
shows the queue with `uusnap`, as upstream's does, but it runs the
script directly. Upstream's uses `su` to run it as `uucp`, and `su` runs
`uucp`'s shell, `uucico`, so the script never ran. The uucp programs
switch to the user `uucp` when root runs them. `weekly` does not have
upstream's report of the week's calls, because upstream's tree does not
have its awk script, `/etc/uucp/sys_awk`.

Fixed:

- `clean.daily` made its archive of the logs in the directory it was run
  from, and then moved the logs into an archive in the spool that was
  never made. It rotated copies that a new system does not have yet,
  with an error for each. It named this system's spool directories by
  the whole of its name. All of these now match the rest of uucp.
- Three of `uucico`'s signal handlers, and one of `uuname`'s, were
  declared `void` and defined `int`, and `uucp` gave a string the
  initial value 0. The cross compiler treats these as errors.

Not fixed: a `uucico` that answers a call by TCP is meant to look up the
caller's address and refuse a system that is not where `L.sys` says it
is. But it treats every call as coming in on a terminal, because the
test is `isatty(0) < 0`, which is never true. So it does not check the
address, and neither does upstream's.

`tests/uucp` has the system call itself both ways:

- by TCP, to `uucpd`, where the two `uucico`s talk the `t` protocol;
- by a direct line that is a pty, `ptyp7`, with a `uucico` at `ttyp7`,
  where they talk `g`, the protocol for serial lines.

By TCP it sends a file, copied to the spool first, a program, and a
letter by `uux`, which `uuxqt` passes to `rmail` and `sendmail`
delivers. By the pty it sends a program and fetches a file. Then
`clean.daily` archives the logs, as `daily` runs it, and `uucp` writes a
new log. By TCP `/bin/sh`, 19K, takes a fraction of a second. By the pty
`/bin/csh`, 80K, takes 75 seconds, as on a line at 9600 baud, the speed
`L.sys` gives it, because `g` waits before each read for as long as the
data would take to arrive at that speed.

## Following a program

The kernel's `sctrace`, set with `tools/kpatch.py obj/PC/unix sctrace=1`,
prints on the console each system call that fails, each call that this
kernel does not have, each program executed, each exit and each fault,
in the form `login[7]: call 149: error 22`. Set to 2, it prints every
call.

The Bourne shell faults on purpose. As in the Seventh Edition, it
catches the segmentation violation it gets when it runs past its break,
moves the break up and carries on (`bin/sh/fault.c`). So each shell
shows a fault or two, such as `sh[2]: trap 13 at F:12D`, and these are
among the last exceptions the harness lists when a test fails.

## Tested, and not

`tests/libc` boots the kernel with a test program as `/etc/init` on a
RAM disk. The program is built for each model. The small-model build is
`init`. When it is done it runs the medium-model build, whose code is
packed into 8K segments so that it has four of them, and then the
large-model build, which has ten more checks
([the large model](#the-large-model)). Each build makes 74 checks, of:

- printf and scanf with integers, strings and floating point;
- files through stdio, with seeks;
- the string routines;
- `atoi`, `strtol`, `atof`, `modf`, `ldexp`, `frexp`, `qsort`;
- `malloc`, `realloc`, `calloc` and the break;
- `setjmp` and `longjmp`, out of a deep call and out of a signal
  handler;
- `sigaction`, blocked signals, `alarm` and `pause`, `select` and
  `sleep`;
- `fork`, `wait`, `execl` of a second program of the same model through
  a pipe, and `vfork`;
- `readv` and `writev`;
- the password and group files, `gmtime` and `ctime`, directories,
  `errno` and `strerror`, `setenv`, `getopt`, `isatty` and `ttyname`,
  and `rand`.

`tests/system` builds everything as for a real machine. It puts the root
file system, a swap area and room for another file system on an IDE
disk divided by a partition table, and boots from it with no diskette.
The root's superblock is not marked clean, as a power cut leaves it, so
`/etc/rc` has `fsck` check it. `fsck` must mark it clean, and `rc`
restarts the system. The second time the root must be clean, and `rc`
must start `syslogd`, clear `/tmp`, and start `update`, `cron`,
accounting, `inetd` and `lpd`, as the console's screen shows.

The system goes multi-user and runs `getty`. The test logs in as root on
the first serial port. In the shell it makes a directory, copies and
compares a file, runs a loop, a second shell and a pipeline, expands a
pattern, and lists `/etc`. Then in `csh` it sets variables and a list
and does arithmetic, runs a `foreach` typed a line at a time, repeats a
command from the history, defines and uses an alias, tests files, reads
`$status`, makes an error, uses `pushd`, puts a job in the background
and kills it by its number, and times a command. Back in the shell it
edits a new file with `ex`: it appends two lines, makes a substitution
in one, gives a bad regular expression, which must produce the message
from `exstrings`, and writes the file. It has `ex -r` (`exrecover`) list
the saved files, of which there must be none. In `vi`, on the serial
port as a VT100, it opens a line at the end and types into it, deletes
the first line, and writes the file, whose words the shell then prints.
In `tcsh` it prints `$HOSTTYPE`, edits a line with the line editor,
completes a file name, repeats the last command from the history with
^P, lists `/usr/ucb` with `ls-F`, and puts a job in the background,
lists it and kills it. Then it logs in on two of the console's screens
with the keyboard and uses `vi` there ([the console](console.md)).

Back on the serial port it makes the password database from
`master.passwd` with `mkpasswd`, and the result must be the same as the
database on the disk. It adds a user with `adduser`, accepting its
defaults except for the group, and gives the user a password. It lists
the user's home directory, where the files from `/usr/skel` must belong
to the user. It makes a file system in the spare partition with `newfs`,
checks it with `fsck`, mounts it, copies files to it, unmounts it, and
checks it twice more: `fsck -p` must leave it alone because it is clean,
and `fsck -f` must find the files. `ps axl` must show `inetd` waiting in
`select`, and `vmstat -s`, `iostat` and `pstat -T` must print their
counts. `dmesg` must show the kernel's three lines about memory.
`/usr/adm/messages` must have them too, from when `syslogd` started,
and also the line that `logger` sends, which must be in `debuglog` as
well. It makes a file system in a 100K partition and copies the kernel
into it, which does not fit. The kernel's error message must reach
`/usr/adm/messages` once another message has woken `syslogd`. `find`
must list the directories of `/usr/spool` and run a command on a file it
finds by name, `lastcomm` must list the `stty` of root's login, and
`sa -m` must have a line for root. `expr` must add, match a pattern and
take part of a string. `egrep` must count the lines that begin with
either of two names. `bc -l` must give 2 to the 64th power and pi to ten
places, which `dc` computes for it, and `dc` must write 255 in base 16.
`awk` must format numbers, call the mathematical functions, pick a line
of `fstab` by one of its fields, count words in an array and split a
string. `make` must make a file from another by a rule that uses `$@`
and `$?`, and the second time find it up to date. The system's `yacc`
and `lex`, given `awk`'s grammar and scanner on a file system the test
puts them on, must produce the same C as the build's own did
([grammars](#grammars-yacc-and-lex)).

It shows the loopback interface with `ifconfig`, pings it, and logs in
over it with `telnet` as the new user, first with a wrong password,
which must be refused. The user's shell is `csh`, which runs the
`.cshrc` and `.login` from `/usr/skel`. `who` must show the login on
`ttyp0` from `localhost`. The user must be able to see who owns
`/etc/passwd`, and must not be able to read `master.passwd`. The user
puts `sleep` in the background, and `ps axu` must show it as the user's,
on `ttyp0`, with its arguments. `w` must show the user there, and
`netstat` must show the connection twice, once from each end. The user
has no `cron` table, and makes one with `crontab` that writes the date
to a file every minute. The user queues a job with `at`, which `atq`
must list as the user's. The user changes the full name with `chfn`,
editing with `ed`, and `/etc/passwd` must then show it. The user changes
the password, which `passwd` must first ask for, and logs out with ^D;
`telnet` must report the connection closed. Then the user logs in again
with the new password, and out with ^D. Root's telnet session over the
loopback interface also logs out with ^D, because `exit` in an
interactive Bourne shell goes back to its prompt, as in upstream's shell
(`exitsh` in `bin/sh/error.c`).

It sets up the Ethernet interface, an NE2000 in the emulator on a
network of its own, by reading `/etc/rc.conf` and running
`/etc/netstart` with an address and a gateway given. It pings the
gateway, and adds the default route again, which `route` must refuse
because `netstart` has already added it. It has `arp` show the gateway's
address, and `route -f` flush the default route. Root then renames the
user's job in `at`'s queue so that its name says its time has come, and
runs `atrun`, as `cron` does every quarter of an hour. The file the job
writes must belong to the user, and so must the file that `cron` has
written for the user by then; the test waits up to a minute for it.
Meanwhile the host logs in over telnet through that network, and `who`
must show the login as coming from the gateway. The host sends
`/etc/services` three times into `cat`, which must produce a file the
same as the system's copies. Then the system sends the first 20K of
`/etc/termcap` back, which must arrive unchanged
([the network](network.md)). That telnet client says its terminal is an
`xterm-ghostty` in a window 200 columns by 80 lines. `TERM` must be
`xterm`, and root's `.profile` must leave DEL as the erase character,
which the shell and then `vi`'s insert mode must obey. `vi` must draw
its last line on the window's last line, and in `vi` Home, End and
Delete must go to the top line, go to the bottom line and delete a
character. Last it runs `who`, and halts the machine with `reboot -h`.
Afterwards `tools/fsck.py` must find nothing wrong with the root or with
either of the file systems the test mounted and wrote on, and must find
the copied files.

`tests/programs` boots the same system from a disk with the root, a swap
area and a small file system of checks. It logs in as root on the first
serial port, mounts that file system and runs its `check.sh`. For each
of the 189 checks in `tests/programs/checks`, it runs the check's lines
with the shell in an empty directory, compares their output with the
output the check expects, and prints `ok` or shows the output. A check
covers either one program, and has its name, or one use of a program.
For example:

- `sort` has one check for its options, and one that sorts 6000 lines,
  more than it holds in memory, so that it merges files;
- `diff` has four, among them one of directories and one against an
  empty file;
- `nroff` formats three of the manual's pages and must produce for each
  what the build produced ([nroff and the manual](#nroff-and-the-manual));
- `zic` must make the zone files the build made
  ([time zones](#time-zones));
- `daily`, `weekly` and `monthly` are run, and must rotate the logs and
  make `whatis` and `find`'s list;
- `disklabel` and the programs that read a file system directly work on
  a second disk ([disks and file systems](#disks-and-file-systems)), and
  `dump` and `restor` copy a file system there to a file and back to
  another file system
  ([backups](#backups-and-the-rest-of-the-administrators));
- the games that can be played from a file are played ([games](#games)).

The test fails unless all 189 say `ok`. Then, at the terminal, it:

- runs `tty` and `mesg`;
- pages through a file and through a pipe with `more`, and through
  `ls`'s page with `man`;
- records a shell with `script`, leaves it with ^D, and finds the
  command it typed in the file;
- locks the terminal with `lock`, and gives it a wrong key and then the
  right one;
- has `tset` name the terminal, and `clear` write the sequence that
  clears a VT100;
- starts five games and leaves each ([games](#games));
- runs a command in a window of `window`'s and leaves it;
- stops the system with `shutdown -h now` and a message, which must be
  shown before the system halts.

Afterwards `tools/fsck.py` must find nothing wrong with the root.

`tests/network` boots the same system with the Ethernet card, logs in as
root on the serial port, adds the users `guest` and `ftp`, and runs the
37 checks in `tests/network/checks` the same way. The first check names
the machine, brings its interface up at the address the emulator's
network expects, and has `inetd` reread its table with `rexecd`,
`tftpd`, `ntalkd` and `identd` turned on. The rest use each program
against its daemon on the machine itself:

- `finger` through `fingerd`;
- `tcpdmatch` and `tcpdchk` on the rules; `try-from`, run by `rsh`, to
  show what `tcpd` knows about a client, including its user, which
  `identd` reports; and an `ftp` that `tcpd` refuses and logs once the
  rules leave `ftpd` out;
- `rsh` with a command's output, its errors and its input, and with a
  user who has no `.rhosts`;
- `rcp` each way, and of a directory;
- `rexecd`;
- `tftp` with a file each way, the 146K termcap, and a file it may not
  read;
- `ftp` as a user, with files each way in both modes, a directory made
  and removed, and a file renamed, appended to and deleted; then as root
  and with a wrong password, which are refused; and as `anonymous`, who
  may read and list but not write;
- `nc` both ways over TCP, to `inetd`'s own `tcpmux` and `echo`, and
  scanning two ports;
- `whois` against an `nc` that listens;
- `traceroute` to the machine and to the gateway;
- `rwhod` with `rwho` and `ruptime`;
- `timed`, which makes itself the network's master, with `timedc`;
- `ntpd` with `ntpdc` and `ntp`, and `ntest`, in which `ntp` checks its
  arithmetic;
- `routed` with its trace;
- `hunt -q`, which must broadcast for a game on the Ethernet, wait, and
  find none ([games](#games));
- `named`, `identd` and `rdist` ([above](#named-identd-and-rdist));
- the 14 checks of mail ([mail](#mail)).

Then root uses `rlogin` to log in as the user, with `.rhosts` and then
with a password. From there it uses `rsh` and a second `rlogin`, which
`hosts.equiv` lets through, and leaves with `~.`. The host logs the user
in with `telnet`, which now goes through `tcpd`. The user gives
`biff y`, and `comsat` must show the letter that root then sends. Root
asks for the user with `talk`, and the user answers with what the
daemon wrote on the terminal. Each sees what the other types, and an
interrupt ends the conversation for both.

`tests/bench` boots the system and runs `bench`, and is run for the
numbers it measures ([performance](performance.md)). As a test, it
checks the tools for measuring:

- each of `bench`'s 18 tests gives a result, with the same time by the
  emulator's clock as by the system's;
- the profile taken during the run puts the sieve's time in `bench`'s
  `sieve`, and the smallest system call's time in the kernel's
  `syscall`;
- `bench` takes tests by name, and does twice the work when asked;
- `tracebuf` prints its counts, `sysctl` prints four values by name and
  the whole list, and `top` shows a screen with its own process on it,
  which `q` ends.

Not done, or not tested:

- `window` is the only large-model program. A program moved to the
  large model needs checking first (`tools/lmlint.py`), and so does each
  library it uses except the C library, which has been checked. A
  program that reads kernel structures with pointers in them, as `top`,
  `ps` and `w` do, cannot be moved, because the kernel's pointers are
  two bytes.
- The medium-model programs so far are `csh`, `ex`, `tcsh`, `sendmail`,
  `jove`, `kermit`, `rn`, `hack`, `phantasia`, `rogue`, `warp` and
  UUCP's programs, with Fortran's ([Fortran](#fortran)). `csh`'s file
  name completion, and `tcsh` as a login shell, have not been tried.
- `kermit` has sent and received files across a pty, but not yet across
  a serial line. `rn` and `inews` have had no news server except
  `tests/network`'s.
- `ex` saving the file it was editing when its terminal hangs up has not
  been tried. Only its `preserve` command has, which runs the same
  `expreserve`.
- For the network programs, `tests/network` has only the machine itself
  to talk to, and the emulator's gateway for one hop of `traceroute`.
  Nothing has been tried against another system's `ftpd`, `rlogind` or
  `rwhod`, and no name has been looked up with another machine's name
  server. In the test, `rwhod`, `timed` and `routed` hear only their own
  broadcasts, and `ntpd` has a peer that never answers. `rexecd` is
  given its request by `nc`, because there is no client for it except
  the library's `rexec`. These have not been tried: `ftp`'s macros, its
  `.netrc` and its transfers between two other machines; `tftpd` writing
  anywhere except to a file prepared for it; and `talk` with another
  machine. No letter has been sent to another machine (`sendmail.cf`
  sends such letters to a relay, which has to be named for the network),
  and none has arrived from any machine but this one.
- `tests/programs` gives each program that works on text and files one
  check or a few, not one for every option. `su` is tried only from
  root, which is not asked for a password; `lock` only with a key typed
  for it, not with the user's password; and `shutdown` only to halt at
  once. `more` is not asked to search or to start `vi`. `tar` is tried
  with files and a diskette (`tests/floppy`), not with a tape.
- These have not been tried: `lex -r`, for Ratfor; `awk` saving and
  restoring itself (`-S` and `-R`); and `make` with archives, with its
  built-in rules, or with anything but the simplest description file.
- The games that can be played from a file are given a move or two, and
  five are started at a terminal and left; none is played to the end.
  `hunt` has not had a player, `sail` has not had two ships, and `monop`
  has not had a game saved and restored.
- `/usr/adm/daily`, `weekly` and `monthly` have been run by hand, not by
  `cron` at their times. `zic -l` and `TZ` have been tried only with
  zone names. `acctd` stops when the file system is nearly full;
  `syslogd` does not, and the logs are trimmed only as often as the
  scripts run.
- `iostat`'s seek times (`msps`) are 0. An IDE or SCSI drive seeks by
  itself, so its driver counts no seeks, as upstream's MSCP driver
  counts none. Upstream's drivers count seeks where they give the drive
  a seek to do.
- `newfs -i 65536`, which its manual allows, passes `-i 0` to `mkfs`,
  because 65536 does not fit in a 16-bit `unsigned int`. `mkfs` prints
  its usage message and makes nothing. This bug is upstream's, and has
  not been fixed.
- `fsck` keeps its tables in what is left of 56K of data, as on the
  PDP-11: an eighth of a byte for each block and two and a quarter
  bytes for each inode. That is room for a 24 MB file system with an
  inode for each 4K, `newfs`'s default, or for a 48 MB one with 6000
  inodes but not with 6848. A bigger file system needs a scratch file,
  `fsck -t`, which `/etc/rc` puts on the root, so the root file system
  cannot be that big.
- A program that overflows its stack runs into its data without a fault
  ([processes](processes.md)).
- With every call printed (`sctrace=2`), the kernel's printing can stall
  the serial port's interrupt-driven output, and the terminal stops.
- Most of this has run only in the emulator. The system has also booted
  on a real machine, been logged in to over the network, and made
  diskettes there (`flformat`, `newfs`, `fsck`).
