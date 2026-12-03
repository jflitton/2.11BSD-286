# Executable format

This is the format of programs and of the kernel image. The system's
linker writes it (`usr/src/bin/ld/i286`). For code built with the cross
compiler, `tools/ne2aout.py` writes it. The kernel's `execve` reads it
(`sys/h/exec.h`, `sys/sys/kern_exec.c`). `tools/mkfd.py` reads it too,
to make a diskette that the boot sector can load ([booting](boot.md)).
Nothing outside this tree depends on the format, so the layout can still
change.

An object file uses the same format, with relocation entries added. It
is described in [the compiler, the assembler and the
linker](toolchain.md#object-files).

## How an executable is made

```sh
. tools/env.sh
tools/cc286 -ml -o a.o a.c                     # one object per source file
wlink op q format os2 name prog.ne \
      op nodefaultlibs,start=_start,map=prog.map file a.o,b.o
tools/ne2aout.py --model l --map prog.map prog.ne prog
tools/ne2aout.py --dump prog
```

wlink writes a segmented "new executable", the format of OS/2 1.x. The
converter reads that file's segment table and fixups and writes the
system's own format. This is how the cross compiler's object files
become programs. The system's own linker reads the system's own object
files and writes the same format directly
([toolchain](toolchain.md#the-linker)). The kernel cannot tell which of
the two made a program.

ELKS loads wlink's output directly. This system does not, because that
output has no a.out symbol table, and programs in the tree (`ps`,
`pstat`, `netstat`, `dmesg` and others) use `nlist` to find kernel
variables.

## Selectors are fixed when the file is made

A far pointer or far call in a 286 program holds a selector. Most systems
fill in selectors when the program is loaded. Here every process has its
own local descriptor table (LDT), so every program can use the same
selector numbers:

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

All fields are little-endian.

Header, 24 bytes:

| offset | size | |
|--------|------|---|
| 0 | 2 | magic, 0x0286 |
| 2 | 2 | memory model: 1 small, 2 medium, 3 large |
| 4 | 2 | number of segments |
| 6 | 2 | entry point: segment |
| 8 | 2 | entry point: offset |
| 10 | 2 | the data segment that DS and SS hold when the program starts |
| 12 | 2 | stack size: in a program, the first this many bytes of that segment are the stack, and the segment's contents go above it |
| 14 | 2 | flags: 1, `A_LOWSTACK`, in a program; 0 in the kernel and in a real-mode test program |
| 16 | 4 | size of the symbol table in bytes |
| 20 | 4 | size of the string table in bytes |

Then one 12-byte entry per segment:

| offset | size | |
|--------|------|---|
| 0 | 2 | type: 1 code, 2 data |
| 2 | 2 | zero; in an object file, the number of relocation entries for the segment |
| 4 | 4 | number of bytes in the file |
| 8 | 4 | number of bytes in memory; the bytes beyond those in the file are filled with zeros |

The sizes are 32 bits because a full segment is 65,536 bytes, one more
than 16 bits can hold. A data segment's uninitialized data is left out
of the file, and the converter leaves out its trailing zeros too, so a
far array that starts out all zeros takes no space in the file.

In a program, the data segment that the header names starts with the
stack. That segment's sizes in the table leave the stack out, and its
contents go above it, so a symbol's offset there counts from the bottom
of the stack. The PDP-11 puts the stack at the top of the address
space, with free space below it, but a 286 segment cannot have holes.
At the bottom, a stack that grows too far wraps past offset 0 to the top
of the segment, beyond its end, and the processor faults instead of the
stack overwriting the data ([processes](processes.md)). The system's
own `ld` leaves room for the stack below the data. The cross compiler's
linker, `wlink`, cannot, so `tools/cc` links `tools/stack.asm` after the
start-up code to reserve it, and `ne2aout.py` leaves it out of the file.
The kernel does not run a program without `A_LOWSTACK`, which was made
before the stack moved there.

Next come the contents of each segment in order, each padded to an even
length, then the symbol table, then the string table.

In 2.11BSD, the header is followed by a table of up to 15 overlay sizes
(`struct ovlhdr`). The segment table generalises that idea.

## Symbols

Each entry is the tree's existing `struct nlist`, unchanged, 8 bytes: a
4-byte offset into the string table, a type byte, the overlay number, and
a 16-bit value. The overlay number field holds the segment number, and
the value is the offset within that segment. As in 2.11BSD, the string
table begins with its own length in 4 bytes.

`nlist` reads the symbols (`lib/libc/gen/nlist.c`). It reads the header
and the segment table as a `struct xexec` (`sys/exec.h`). `/dev/kmem`
accepts a kernel symbol's segment and offset as its file offset, with
the segment in the high 16 bits ([programs that read the
kernel](userland.md#programs-that-read-the-kernel)).

## Not settled

- How the code of a medium- or large-model program is split into
  segments. The linker packs the code into segments of nearly 64K, in
  the order the files are linked, and `tools/cc -packcode N` makes the
  segments smaller. Code that calls itself often would be better in one
  segment, where the calls could be near calls.
