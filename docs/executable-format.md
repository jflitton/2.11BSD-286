# Executable format

Programs and the kernel are files in one format, which this page
describes, along with the reasons for its design. Read it before you
change the linker, `execve`, or a tool that reads programs.

The system's linker writes the format (`usr/src/bin/ld/i286`), and
`tools/ne2aout.py` writes it for code built with the cross compiler. The
kernel's `execve` reads it (`sys/h/exec.h`, `sys/sys/kern_exec.c`), and
so does `tools/mkfd.py`, to make a diskette that the boot sector can load
([booting](boot.md)). A program built on version 1.0 must run on the
kernel of every 1.x release, so a change to the layout has to leave those
programs working ([contributing](../CONTRIBUTING.md#what-goes-where)).

An object file uses the same format, with relocation entries added. The
object format is described in [the compiler, the assembler and the
linker](toolchain.md#object-files).

## How an executable is made

These commands make a large-model program from `a.c` and `b.c` with the
cross compiler, and then print what is in it:

```sh
. tools/env.sh
tools/cc286 -ml -o a.o a.c                     # one object per source file
nasm -f obj -DSIZE=8192 -o stack.o tools/stack.asm   # the stack, 8K
wlink op q format os2 name prog.ne \
      op nodefaultlibs,stack=0,map=prog.map \
      file obj/lib/l/crt0.o,stack.o,a.o,b.o library obj/lib/l/libc.lib
tools/ne2aout.py --model l --stack 8192 --map prog.map prog.ne prog
tools/ne2aout.py --dump prog
```

wlink, the cross compiler's linker, writes a segmented "new executable",
the format of OS/2 1.x. The converter, `ne2aout.py`, reads that file's
segment table and fixups and writes the system's own format. The system's
own linker reads the system's own object files and writes the same format
directly ([toolchain](toolchain.md#the-linker)). The kernel cannot tell
which of the two linkers made a program.

ELKS, a small Linux for 16-bit PCs, loads wlink's output directly. This
system does not, because that output has no a.out symbol table. Programs
in the tree (`ps`, `pstat`, `netstat`, `dmesg` and others) need the
symbol table, because they use `nlist` to find kernel variables.

## Selectors are fixed when the file is made

A far pointer or far call in a 286 program holds a selector, the number
that names a segment. Most systems fill in selectors when the program is
loaded. On this system every process has its own local descriptor table
(LDT), so every program can use the same selector numbers:

| | selector of segment N, counting from 1 |
|---|---|
| a program | `(N << 3) \| 7`: slot N of the process's LDT, ring 3 |
| the kernel | `(FIRST + N - 1) << 3`: GDT slots starting at FIRST, ring 0 (`--gdt FIRST`; for the kernel, FIRST is 16, which is `GDT_KERNEL` in `sys/i286/seg.h`) |
| the real-mode test harness | `BASE + (N - 1) * 0x1000`: a real-mode segment (`--real BASE`) |

So segment 1 of any program is selector 0x0F, segment 2 is 0x17, and so
on. The converter writes these values into the image. Loading a program
then only means filling in a descriptor table from the segment table.
Nothing in the image is modified, and a code segment is identical for
every process that runs it, both in memory and on the swap device.

## Layout

[`sys/h/exec.h`](../usr/src/sys/h/exec.h) defines the layout. A file
starts with a 24-byte header (`struct exec`) and a table with a 12-byte
entry for each segment (`struct exseg`). Then come each segment's
contents, padded to an even length, the symbol table and the string
table. All fields are little-endian. The segment table takes the place of
2.11BSD's table of overlay sizes.

The sizes are 32 bits because a full segment is 65,536 bytes, one more
than 16 bits can hold. A data segment's uninitialized data is left out
of the file, and the converter leaves out its trailing zeros too, so a
far array that starts out all zeros takes no space in the file.

In a program, the data segment that the header names starts with the
stack. That segment's sizes in the table leave the stack out, and the
segment's contents go above the stack, so a symbol's offset in that
segment counts from the bottom of the stack.

The PDP-11 puts the stack at the top of the address space, with free
space below it, but a 286 segment cannot have holes. With the stack at
the bottom of the segment, a stack that grows too far wraps past offset 0
to the top of the segment, beyond the segment's end. The processor then
faults, and the stack does not overwrite the data
([processes](processes.md)).

The system's own `ld` leaves room for the stack below the data. The cross
compiler's linker, `wlink`, cannot, so `tools/cc` links `tools/stack.asm`
after the start-up code to reserve the stack, and `ne2aout.py` leaves the
stack out of the file. The kernel does not run a program whose header
lacks `A_LOWSTACK`, because such a program was made before the stack
moved below the data.

## Symbols

Each symbol is a `struct nlist`, unchanged from 2.11BSD. It is 8 bytes
long and holds a 4-byte offset into the string table, a type byte, the
overlay number, and a 16-bit value. Here the overlay number field holds
the segment number, and the value is the offset within that segment. As
in 2.11BSD, the string table begins with its own length in 4 bytes.

`nlist` reads the symbols (`lib/libc/gen/nlist.c`). It reads the header
and the segment table as a `struct xexec` (`sys/exec.h`). `/dev/kmem`
accepts a kernel symbol's segment and offset as its file offset, with
the segment in the high 16 bits ([programs that read the
kernel](porting.md#programs-that-read-the-kernel)).

## Not settled

There may be a better way to split the code of a medium- or large-model
program into segments. The linker packs the code into segments of nearly
64K, in the order the files are linked, and `tools/cc -packcode N` makes
the segments smaller. Functions that call each other often would be
better in one segment, where the linker makes their calls near
([the linker](toolchain.md#the-linker)).
