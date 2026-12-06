# Booting, and the kernel's first instructions

How the kernel gets into memory and into protected mode, from a
diskette or from the hard disk that has the root file system. This runs
under `tests/pm`, `tests/kernel` and every test that boots the system.

The boot programs are in `sys/i286stand`.
`make -C usr/src/sys/i286stand` builds them with the system's own
assembler, compiler and linker, and puts them in `obj/nstand`. With
`TOOLS=cross` it builds them with NASM and the cross compiler, and puts
them in `obj/stand` ([the compiler](toolchain.md#the-assembler)). The
boot sectors from the two builds are the same to the byte. Each build's
`/boot` is made by a different compiler.

## From the boot program to the kernel

A boot program loads each segment of the kernel
([executable format](executable-format.md)) somewhere below 640K, and
clears the part of each segment that the file does not fill. It then
jumps to the entry point in real mode with:

| | |
|---|---|
| CS:IP | the entry point, where its segment was loaded |
| DS | where the kernel's data segment was loaded |
| ES:SI | a table of where every segment was loaded (below) |
| DL | the BIOS drive number of the drive booted from |
| SS:SP | a small stack belonging to the boot program; interrupts on |

The BIOS is still usable at that point. The kernel uses it to find out
how much memory there is and, if the table names a RAM disk image, to
load that image. If there is a RAM disk image, it is the root file
system. If not, the root is on a hard disk ([disks](disks.md)).

The table is `struct bootinfo` in `sys/i286/boot.h`. Every field is a
16-bit word:

| offset | |
|--------|---|
| 0 | magic number, 0x0286 |
| 2 | number of segments, at most 16 |
| 4 | entry point: segment number, counting from 1 |
| 6 | entry point: offset |
| 8 | the data segment's number, counting from 1 |
| 10 | the BIOS drive number |
| 12 | first sector of a RAM disk image on that drive, |
| 14 | and its size in sectors; 0 if there is none |
| 16 | the device the kernel was loaded from, in the kernel's device numbering; 0 if the boot program cannot tell |
| 18 | then for each segment, 8 bytes: |
| +0 | where it was loaded, as a real-mode segment |
| +2 | sectors read from the diskette |
| +4 | its size in memory, minus one |
| +6 | 1 for code, 2 for data |

### The diskette boot sector

`sys/i286stand/fdboot.s` is one sector that holds that table at offset 3.
`tools/mkfd.py` writes a 1.44 MB image and fills in the table. The image
holds the boot sector, then each segment starting on a sector boundary,
then a file system image if one was given (`--rd`). The segments are
loaded one after another from 1000:0, each at a multiple of 512 bytes.
The multiple of 512 is for the diskette controller: its DMA cannot cross
a 64K boundary within one transfer, and whole sectors read to such
addresses never do.

The same sector also starts the real-mode test programs of
`tests/harness`. `mkfd.py --spread` places their segments 64K apart,
where `ne2aout.py --real` assumed they would be.

### From a hard disk

Three programs, each loaded by the one before:

| | where it is | what it does |
|---|---|---|
| `mbr.s` | the disk's first sector, if a partition table shares the disk with other systems | loads the first sector of the PC partition marked active |
| `hdboot.s` | the first sector of the system's PC partition, which is the first sector of the file system in partition `a` | finds `/boot` in that file system and loads it |
| `boot.c`, `srt0.s` | the file `/boot` | asks what to load, loads the kernel from the file system, builds the table and starts the kernel |

The BIOS starts `mbr.s`. On a disk used entirely by the system, the
BIOS starts `hdboot.s` instead. `mbr.s` does what every PC operating
system expects of the disk's first sector, so another system's first
sector works in its place, and `mbr.s` can start another system's PC
partition.

`hdboot.s` has 446 bytes: the sector minus the space for a partition
table. That space must stay empty on a disk used entirely by the system
([disks](disks.md)). In those bytes `hdboot.s` works out where the
system's PC partition is, in the same way the kernel does. It then
searches the root directory for `boot`, and reads the file through its
four direct blocks and its first indirect block. It reads one sector at
a time through the BIOS, with three tries for each.
`tools/mkdisk.py -b` and `-m` put the two sectors on a disk image.

### From a diskette with a file system

`flboot.s` is the diskette version of `hdboot.s`. On the system it is
`/mdec/fluboot`. It is the first sector of a diskette that holds a
single file system, with `/boot` and a kernel in its root directory. It
has no partition table to look in. The BIOS reports what the drive can
hold, not what the diskette in it holds. So the boot block takes the
number of sectors per track to be the largest of 18, 15 or 9 that the
first track has a sector numbered, and `/boot` does the same. `/boot`
then prompts as it does from a hard disk, and shows `wd(0,0)`: the
kernel it loads from the diskette uses the first hard disk's first
partition as its root unless another device is typed. `tests/floppy`
boots the system this way from 1.44 MB and 1.2 MB diskettes that the
system made.

To make one, on a 1.44 MB or 1.2 MB diskette:

```
flformat /dev/rfl0
newfs /dev/rfl0
mount /dev/fl0 /mnt
cp /boot /unix /mnt
umount /mnt
dd if=/mdec/fluboot of=/dev/rfl0 count=1
```

If the diskette has a file `miniroot` in its root directory, `/boot`
loads it too, one block at a time through the BIOS, to 1M and up. It
puts the file's size in sectors in the table, with no first sector. The
kernel then uses the file as its RAM disk and its root, as it does with
an image that it loads itself.

The miniroot is an 800K root with the programs that install the system
([installing](install.md#over-the-network)), made by
`sys/i286stand/buildmini` as 4.3BSD's is made. They are the system's
own programs, on the kernel's drivers, where 2.11BSD ran standalone
programs from tape with drivers of their own (`sys/pdpstand`). The
device files are made by `/dev/MAKEDEV`, upstream's with the 286's
devices in place of the PDP-11's (`usr/src/etc/MAKEDEV`), which also
makes the root's when `etc`'s `distribution` runs it. Its swap area is
256K of memory (`rdswap`, `sys/i286/rd.c`). When that fills with the
texts of programs run before, the kernel says `lo swap`, frees them and
goes on, as 2.11BSD does.

Memory while the boot programs run:

| from | |
|------|---|
| 0x00600 | the boot block, which moves itself there, and above it two block buffers that it reads into |
| 0x01000 | `/boot`: its code and data as one segment, 0100:0000 |
| below 0x10000 | the stack: first the boot block's, then `/boot`'s |
| 0x10000 | the kernel's segments, one after another, each at a multiple of 512 bytes |

`/boot` is a file of code and data exactly as they are in memory,
linked as one segment (`wlink`'s "DOS .COM", or `ld -b`). It must fit in
56K, including the memory it uses that the file does not hold. When the
kernel starts, it gives all memory from 4K up to its own first segment
to processes, so nothing of the boot programs is kept.

`/boot` writes to the display and reads the keyboard through the BIOS.
It does the same with the first serial port, if there is one, with the
port set up as the kernel sets it up:

```
Boot from sd(0,0)
:
sd(0,0)unix: 64322+23002+57232+41288
```

- The first line shows the device that `/boot` takes to be the disk it
  was booted from: the driver, the drive and the partition, numbered as
  the kernel numbers them.
- At the colon a file can be named, by default `unix`. The name is a
  path from the root of the file system. A device in the same form can
  come before the name, as in `wd(0,0)unix.old`. If nothing is typed
  for five seconds, the default is loaded. If a line cannot be carried
  out, `/boot` says why and asks again, with no time limit.
- The last line shows the file being loaded, and the size in memory of
  each of its segments as it is loaded. Then the kernel starts.

`/boot` reads only the disk it came from, through the BIOS. The device
is passed to the kernel as its root. The partition also selects which
file system the file is read from. The drive number is only passed on
to the kernel.

The BIOS says nothing about what its drives are connected to, so
`/boot` works out the device it shows like this:

- The driver is `sd` if the disk's label says it is a SCSI disk, and
  `wd` if not. `tools/mkdisk.py -t` sets that in the label. The label
  that the kernel makes up for a disk without one has it right.
- The drive is the BIOS drive number for the disk, minus 80h.

This is right when all the hard disks the BIOS has are of one kind.
When they are not, as with a SCSI disk that the BIOS numbers after an
IDE disk, the drive number is wrong and the device has to be typed each
time. Nothing remembers it.

Limits:

- The BIOS reads only the first 1024 cylinders, as the BIOS counts
  them. `/boot` and the kernel must be within them, and so must the
  start of the system's PC partition.
- `/boot` reads a kernel file through up to two levels of indirect
  blocks, which covers 64 MB. The first level reaches 260K. The kernel
  built by the system's own compiler fits within it. The cross
  compiler's kernel, at about 270K, does not, so booting it uses the
  second level.
- A root on a partition other than `a` is passed on to the kernel. The
  kernel takes the swap area to be the partition whose number is the
  root's with the low bit set, as 2.11BSD always has. That is right
  only for `a`, and nothing else has been tried.
- Only the device is passed to the kernel: no single-user or other
  flags.

### Another system's disk

A device with a drive and no partition, such as `sd(1)`, names a disk
to start as the BIOS would have started it. This is how another system
on a second disk, such as DOS, is started:

```
Boot from sd(0,0)
: sd(1)
sd(1) is drive 81, swapped with 80
```

`/boot` reads the disk's first sector to 0:7C00 and jumps to it with DL
set to 80h. PC operating systems expect to have been started from the
BIOS's first hard disk, 80h. So for any other disk, `/boot` first takes
the last 1K of memory below 640K away from the amount the BIOS reports
(the word at 40:13h, which INT 12h returns). It puts an INT 13h handler
there (`swap13` in `srt0.s`) that swaps the two drives' numbers from
then on: the disk started becomes 80h, and the first disk gets the
other disk's number. Nothing else of `/boot` is kept. The drive is the
BIOS drive number minus 80h, as in the first line, whichever driver is
named. A sector without 55h AAh at its end is not started.

A system that reads its disks through the BIOS, as DOS does, sees them
as swapped the whole time. A system that drives its disks itself once
it has started, as Xenix and this system do, numbers them in its own
order. That order follows the SCSI IDs, not the BIOS numbers. Such a
system's kernel must be told, or must find out, that its root is on its
second disk.

## The kernel's start (`sys/i286/mch_start.s`)

1. Copy the boot program's table into the kernel's data. From here on
   the boot program's memory is not needed, except its stack, which is
   used until step 4.
2. Ask the BIOS for the size of memory below 640K (interrupt 12h) and
   above 1M (interrupt 15h, function 88h).
3. If the table names a RAM disk image, read it from the boot drive one
   track at a time into a buffer at 512K, and have the BIOS copy each
   track to 1M and up (interrupt 15h, function 87h), because real mode
   cannot reach that memory itself. Then stop the diskette drive's
   motor. The BIOS would have done this from its clock interrupt.
4. Turn interrupts off until the kernel has its clock running. Move to
   the kernel stack of the first slot ([processes](processes.md)),
   which becomes the swapper's.
5. Enable address line 20. A PS/2 does this with bit 1 of port 92h, and
   an AT through the keyboard controller. Each method is tried in turn
   until memory at 1M stops being the same memory as at 0. The test
   writes a word 7DFEh past 1M, which is the end of the boot sector
   when the line is off, and then puts back what was there. With the
   line on, that word belongs to the RAM disk.
6. Write a descriptor for each kernel segment into the global
   descriptor table, using the table of where the segments were loaded:
   base, limit, and ring 0 code or data.
7. Reinitialise the two interrupt controllers with their vectors at 32
   to 47 and every request masked. The BIOS puts the first controller
   at 8 to 15, which on a 286 are exceptions.
8. Load the descriptor table registers, set the protected-mode bit, and
   make a far jump, which loads CS with a selector for the first time.
9. Load DS, ES and SS with the data segment's selector, load the task
   register, put the 287 into protected mode, and call `main`.

The kernel's `main` does not return: it creates the first process and
becomes the swapper. Some tests link their own `main` with this
start-up code. Their `main` makes a frame at the top of the stack and
returns, and the start-up code resumes that frame.

Everything up to step 8 is written with near jumps and calls only. Far
addresses inside the kernel are protected-mode selectors, filled in
when the kernel was linked, and mean nothing in real mode.

## The global descriptor table (`sys/i286/seg.h`)

| slot | selector | |
|------|----------|---|
| 0 | | empty, as the processor requires |
| 1 | 0x08 | the task state segment |
| 2 | 0x10 | the running process's local descriptor table |
| 3, 4 | 0x18, 0x20 | set to point at whatever memory is being copied or cleared by physical address |
| 5 | 0x28 | set to point at the memory a disk driver is moving sectors to or from |
| 6 to 15 | | reserved for later use |
| 16 to 31 | 0x80 up | the kernel's segments, in the executable's order |
| 32 to 63 | 0x100 up | allocated as the kernel starts (`gdtalloc`): the display's memory, and one for each 64K of the buffer pool's data |

The kernel's segments have fixed slots because `ne2aout.py --gdt 16`
writes their selectors into the kernel when it is linked. For the
kernel that the system's own tools build, `ld -gdt 16` does this. A
descriptor's limit is the segment's exact size, so the kernel faults if
it reads or writes past the end of its data or jumps past the end of a
code segment.

There is one task state segment. The kernel never uses it to switch
tasks. The processor reads the kernel stack pointer from it when a
process traps into the kernel.

## Exceptions and interrupts (`sys/i286/mch_trap.s`)

The interrupt descriptor table has 49 gates: the processor's exceptions
at 0 to 16, the 16 interrupt requests at 32 to 47, and the system call
at 48. It is assembled complete, as data, so no code runs to fill it
in. Every gate except the system call's turns interrupts off.

Each vector pushes its number, plus an error code of 0 if the processor
pushed none. It then joins a common path, which saves the registers,
loads DS and ES with the kernel's data segment, and calls one of:

- `trap(frame)` for an exception;
- `syscall(frame)` for the system call;
- `intr(frame)` for an interrupt request, on a stack kept for
  interrupts ([processes](processes.md)).

The frame, `struct trapframe` in `sys/i286/frame.h`, is on the kernel
stack. Because that stack is inside the kernel's data segment, `frame`
is an ordinary near pointer. Whatever `trap` changes in the frame is
what the interrupted code resumes with.

## Not done yet

- On a real machine, the system has started from a SCSI disk through a
  1542CF's BIOS, and from a 1.44 MB diskette that the system made.
  `/boot` has also started DOS on a second SCSI disk (`sd(1)`) on a
  real machine. A 1.2 MB diskette, a RAM disk image and a `miniroot`
  have started the system only in the emulator. The emulator's BIOS is
  the PS/2 Model 30 286's own, but its drives are not real drives. The
  kernel retries reads of a RAM disk image three times, and the boot
  programs retry their reads three times. In the emulator neither has
  ever had to.
