# Booting, and the kernel's first instructions

This page explains how the kernel gets into memory and into protected
mode, from a diskette or a hard disk. Read it before you change the boot
programs or the code that starts the kernel. `tests/pm`, `tests/kernel`
and every test that boots the system run the code this page describes.
What can be typed at `/boot`'s prompt is in
[boot(8)](../usr/src/man/man8/boot.8).

The boot programs are in `sys/i286stand`.
`make -C usr/src/sys/i286stand` builds them with the system's own
assembler, compiler and linker, and puts them in `obj/nstand`. With
`TOOLS=cross`, `make` builds them with NASM and the cross compiler, and
puts them in `obj/stand` ([the compiler](toolchain.md#the-assembler)).
The boot sectors from the two builds are the same to the byte, but the
two copies of `/boot` differ, because a different compiler made each
one.

## From the boot program to the kernel

A boot program loads each segment of the kernel ([executable
format](executable-format.md)) somewhere below 640K, and clears the part
of each segment that the file does not fill. It then jumps to the
kernel's entry point in real mode. DS holds the kernel's data segment,
DL holds the number of the BIOS drive booted from, and ES:SI points to a
table that says where each segment was loaded and where any RAM disk
image is (`struct bootinfo`,
[`sys/i286/boot.h`](../usr/src/sys/i286/boot.h)). The table ends with
the options that were typed, as the `RB_` flags of `sys/reboot.h`, and
the complement of that word. The PDP-11's boot program passes its flags
with their complement too. The kernel ignores the flags if the
complement is wrong, as it is when an older `/boot`, whose table ends
sooner, starts a newer kernel. An older kernel does not read that far.

The BIOS is still usable at that point. The kernel uses the BIOS to find
out how much memory there is and, if the table names a RAM disk image,
to load that image. A RAM disk loaded this way becomes the root file
system. Without one, the root is on a hard disk ([disks](disks.md)).

### The diskette boot sector

`sys/i286stand/fdboot.s` is one sector that holds the `bootinfo` table
at offset 3. `tools/mkfd.py` writes a 1.44 MB image and fills in the
table. The image holds the boot sector, then each segment starting on a
sector boundary, then a file system image if one was given (`--rd`). The
segments are loaded one after another from 1000:0, each at a multiple of
512 bytes. The diskette controller needs that alignment, because its DMA
cannot cross a 64K boundary within one transfer, and whole sectors read
to such addresses never do.

The same sector also starts the real-mode test programs of
`tests/harness`. `mkfd.py --spread` places the test programs' segments
64K apart, where `ne2aout.py --real` assumed they would be.

### From a hard disk

Three programs run in turn, and each one loads the next:

| | where it is | what it does |
|---|---|---|
| `mbr.s` | the disk's first sector, if a partition table shares the disk with other systems | loads the first sector of the PC partition marked active |
| `hdboot.s` | the first sector of the system's PC partition, which is the first sector of the file system in partition `a` | finds `/boot` in that file system and loads it |
| `boot.c`, `srt0.s` | the file `/boot` | asks what to load, loads the kernel from the file system, builds the table and starts the kernel |

The BIOS starts `mbr.s`. On a disk used entirely by the system, the BIOS
starts `hdboot.s` instead. The BIOS passes the drive's number in DL,
except that the PS/2 Model 50's BIOS passes 0. Every hard disk's number
has its high bit set, so both programs set that bit in DL. `mbr.s` does
what every PC operating system expects of the disk's first sector, so
another system's first sector works in its place, and `mbr.s` can start
another system's PC partition.

`hdboot.s` has to fit in 446 bytes, which is what the sector holds
besides a partition table. The partition table's space must stay empty
on a disk used entirely by the system ([disks](disks.md)). `hdboot.s`
works out where the system's PC partition is, in the same way the kernel
does. It then searches the root directory for `boot`, and reads `/boot`
through that file's four direct blocks and its first indirect block. It
reads one sector at a time through the BIOS, and tries each sector up to
three times. To put `hdboot.s` and `mbr.s` on a disk image, give them to
`tools/mkdisk.py` with `-b` and `-m`.

### From a diskette with a file system

`flboot.s` is the diskette version of `hdboot.s`, and the system has it
as `/mdec/fluboot`. It goes in the first sector of a diskette that holds
a single file system, with `/boot` and a kernel in its root directory
([making one](configuring.md#a-boot-diskette)).

A diskette has no partition table to look in, and the BIOS reports what
the drive can hold, not what the diskette in it holds. So the boot block
looks for sectors numbered 18, 15 and 9 on the first track, and takes
the largest one it finds as the number of sectors per track. `/boot`
does the same. `/boot` reads a track's sectors with one call of the BIOS
and keeps them, because the diskette turns once for each call.

`/boot` then prompts as it does from a hard disk, and shows `wd(0,0)`.
The kernel it loads from the diskette uses the first hard disk's first
partition as its root unless another device is typed, such as
`sd(0,3)unix`. `/boot` passes the typed device, partition included, to
the kernel as its root, and still reads the kernel file from the
diskette. `tests/floppy` boots the system from a 1.44 MB and a 1.2 MB
diskette that the system made. For the 1.44 MB diskette, the test types
`wd(0,3)unix`, for a root on partition `d` of the hard disk.

If the diskette has a file `miniroot` in its root directory, `/boot`
loads the miniroot too, one block at a time through the BIOS, into
memory from 1M up. `/boot` puts the file's size in sectors in the table,
with no first sector. The kernel then uses the file as its RAM disk and
its root, as it does with an image that it loads itself.

`/boot` loads the miniroot only with the kernel, which is a medium-model
program (one with several code segments). It loads a small-model program
without the miniroot. `/memtest`, the memory test, is a small-model
program (`sys/i286stand/memtest.s`). It is on the system's disk and on
the install diskette, and typing `memtest` at the prompt starts it.
memtest enters protected mode itself, with a descriptor table of its
own, and its code and data are linked as that table's slots 1 and 2
(`ld -ms -gdt 1`). It tests the memory below 640K that INT 12h reports
and the memory above 1M that INT 15h reports, except the memory memtest
itself occupies. memtest moves itself after each pass, so that the next
pass tests the memory it occupied before. Esc restarts the machine.

The miniroot is an 800K root file system with the programs that install
the system, over the network or from diskettes ([installing](install.md)).
`sys/i286stand/buildmini` makes it, as 4.3BSD makes its miniroot.
`install` can also copy the diskette's own `/unix` and `/boot` to the
hard disk. The kernel mounts any diskette as if it held a file system, so
`install` first reads the diskette's second sector, where `buildmini`
writes the line `2.11BSD-286 install diskette`.
2.11BSD installed itself with standalone programs from tape, which had
drivers of their own (`sys/pdpstand`). The miniroot has the system's own
programs instead, and they use the kernel's drivers. Its device files
are made by `/dev/MAKEDEV`, which is upstream's with the 286's devices
in place of the PDP-11's (`usr/src/etc/MAKEDEV`). The same `MAKEDEV`
makes the installed root's device files when `etc`'s `distribution`
target runs it.

The miniroot's swap area is 256K of memory (`rdswap`, `sys/i286/rd.c`).
When the code of programs that ran before fills that swap area, the
kernel says `lo swap`, frees that code and goes on, as 2.11BSD does.
`install` adds the disk's swap partition (`swapon`) before it installs,
because on a machine with less than 4 MB `pkg` needs more swap.

This is how memory is used while the boot programs run:

| from | |
|------|---|
| 0x00600 | the boot block, which moves itself there, and above it two block buffers that it reads into |
| 0x01000 | `/boot`: its code and data as one segment, 0100:0000 |
| below 0x10000 | the stack: first the boot block's, then `/boot`'s |
| 0x10000 | the kernel's segments, one after another, each at a multiple of 512 bytes |

`/boot` is a file of code and data exactly as they are in memory, linked
as one segment (`wlink`'s "DOS .COM", or `ld -b`). It must fit in 56K,
including the memory it uses that is not in the file. When the kernel
starts, it gives all memory from 4K up to its own first segment to
processes, so nothing of the boot programs is kept.

`/boot` writes to the display and reads the keyboard through the BIOS.
It does the same with the first serial port, if there is one, and sets
that port up as the kernel does. This is what `/boot` shows:

```
Boot from sd(0,0)
:
sd(0,0)unix: 64322+23002+57232+41288
```

- The first line shows the device that `/boot` takes to be the disk it
  was booted from. It gives the driver, the drive and the partition,
  numbered as the kernel numbers them.
- At the colon you can type the name of the file to load, which is
  `unix` by default. The name is a path from the root of the file
  system. A device in the same form can come before the name, as in
  `wd(0,0)unix.old`. If nothing is typed for five seconds, `/boot` loads
  the default. If `/boot` cannot do what was typed, it says why and asks
  again, with no time limit.
- Options can follow the name, as in `unix -s`, or stand alone, which
  loads the default. They are typed as for upstream's `/boot`. `-s`
  starts the system in single-user mode. `-h` makes COM1 the console on
  a machine that has a display adapter ([the
  console](console.md#the-console-on-a-serial-port)).
- The last line shows the file being loaded, and the size in memory of
  each of its segments as it is loaded. Then the kernel starts.

`/boot` reads only the disk it came from, through the BIOS. The device
is passed to the kernel as its root. When `/boot` was started from a
hard disk, the partition also picks which file system on that hard disk
`/boot` reads the kernel file from. The drive number is only passed to
the kernel. When `/boot` was started from a diskette, the partition too
is only passed to the kernel.

The BIOS says nothing about what its drives are connected to, so
`/boot` works out the device it shows like this:

- The driver is `sd` if the disk's label says the disk is a SCSI disk,
  and `wd` if not. `python3 tools/mkdisk.py -t` sets the disk's type in
  the label. The label that the kernel makes up for a disk without a
  label has the type right.
- The drive is the BIOS drive number for the disk, minus 80h.

This is right when all the hard disks the BIOS has are of one kind. When
they are not, as with a SCSI disk that the BIOS numbers after an IDE
disk, the drive number is wrong and the device has to be typed each
time. Nothing remembers the typed device.

The boot programs have these limits:

- The BIOS reads only the first 1024 cylinders, as the BIOS counts
  them. `/boot` and the kernel must be within them, and so must the
  start of the system's PC partition.
- `/boot` reads a kernel file through up to two levels of indirect
  blocks, which covers 64 MB. The first level reaches 260K. The kernel
  file is larger, whichever compiler built the kernel, so loading the
  kernel uses the second level.
- The swap area is partition `b` of the root's drive, whatever the
  root's partition. Upstream 2.11BSD took the root's partition number
  with its low bit set, which is `b` only for a root on `a`. For a root
  on another partition, such as `sd0d`, the line for `/` in
  `/etc/fstab` must name that partition. Otherwise at start-up `fsck`
  checks partition `a` instead of the root, and `mount -a` reports an
  error for `/`.
- `-h` and `-s` are the only options. Upstream's `/boot` also has `-D`,
  `-m`, `-r` and `-R`. Nothing remembers the options for the next start,
  and `reboot` cannot set them.

### Another system's disk

A device with a drive and no partition, such as `sd(1)`, names a disk to
start as the BIOS would have started it. Use it to start another system
on a second disk, such as DOS:

```
Boot from sd(0,0)
: sd(1)
sd(1) is drive 81, swapped with 80
```

`/boot` reads the disk's first sector to 0:7C00 and jumps to that sector
with DL set to 80h. PC operating systems expect to have been started
from the BIOS's first hard disk, 80h. So for any other disk, `/boot`
first takes the last 1K of memory below 640K away from the amount the
BIOS reports (the word at 40:13h, which INT 12h returns). `/boot` puts
an INT 13h handler in that 1K (`swap13` in `srt0.s`) that swaps the two
drives' numbers from then on. The disk being started becomes 80h, and
the first disk gets the other disk's number. Nothing else of `/boot` is
kept. The drive typed is the BIOS drive number minus 80h, as in the
first line `/boot` prints, whichever driver is named. `/boot` does not
start a sector that lacks 55h AAh at its end.

A system that reads its disks through the BIOS, as DOS does, sees the
two disks as swapped the whole time. A system that drives its disks
itself once it has started, as Xenix and this system do, numbers its
disks in its own order. That order follows the SCSI IDs, not the BIOS
numbers. Such a system's kernel must be told, or must find out, that its
root is on its second disk.

## The kernel's start

[`sys/i286/mch_start.s`](../usr/src/sys/i286/mch_start.s) starts in real
mode and does these things there:

- It asks the BIOS for the memory size, what display the machine has,
  whether the BIOS found a PS/2 mouse, and whether the machine has
  [Micro Channel](#micro-channel).
- It copies the BIOS's tables for the AT disk controller's two drives.
- It loads any RAM disk image above 1M.
- It enables address line 20, and moves the interrupt controllers'
  vectors clear of the processor's exceptions.

Then `mch_start.s` enters protected mode and calls `main`, which creates
the first process and becomes the swapper. The options typed at
`/boot`'s prompt are kept in `boothowto`, and `init` gets them as its
argument, a decimal number. `mch_start.s`'s comments go through each
step. The kernel uses the memory below 16 MB, which is all a 286 can
address. If a later machine has more, the kernel leaves the rest unused.

### Micro Channel

Micro Channel is the bus that the PS/2 Model 50 and many later PS/2s have
in place of the AT's. The kernel's `mcabus` is 1 on such a machine, and
three things are different there:

- A card has registers in place of jumpers. A driver reads them with
  `mcapos` (`machdep.c`) to find its card and the card's settings.
- An interrupt request is level-triggered, so it lasts until the device
  drops it. `intr` keeps a request's line masked until the handler
  returns, and each handler has its device drop the request. The clock
  has no register for that, so its handler does it through port 0x61.
- An adapter that moves its own data competes for the bus itself. So the
  driver for the AHA-1640 leaves the DMA controller alone.

The tests start the system on 86Box's Model 50. 86Box drops the clock's
request by itself, and does not check how the DMA controller is set. So
only a real machine can show that those two parts are right. Linux and
NetBSD drop the clock's request in the same way. NetBSD's driver for the
AHA-1640 leaves the DMA controller alone too, but Linux 2.4's sets up the
DMA channel that the adapter reports, if it reports one.

The global descriptor table's slots are in
[`sys/i286/seg.h`](../usr/src/sys/i286/seg.h). The kernel's own segments
have fixed slots, from `GDT_KERNEL`, because the linker writes their
selectors into the kernel (`ld -gdt 16`, `ne2aout.py --gdt 16`). The
kernel hands out the slots above those as it starts (`gdtalloc`). They
go to the display's memory, to each 64K of the buffer pool's data, and
to the segment used to move a pipe's data (`pipemove`). A descriptor's
limit is the segment's exact size, so the kernel faults if it reads or
writes past the end of its data or jumps past the end of a code segment.

## Exceptions and interrupts (`sys/i286/mch_trap.s`)

The interrupt descriptor table has 49 gates. The processor's exceptions
are at 0 to 16, the 16 interrupt requests at 32 to 47, and the system
call at 48. The table is assembled complete, so no code runs to fill it
in. It is in the assembly's code segment and not in the kernel's data
segment, which has no room to spare: nothing writes the table, and the
processor finds it by its physical address. Every gate except the system
call's turns interrupts off.

The code for each vector pushes the vector's number, plus an error code
of 0 if the processor pushed none. It then joins a common path, which
saves the registers and loads DS and ES with the kernel's data segment.
That path calls `trap(frame)` for an exception, and `syscall(frame)` for
the system call. For an interrupt request it calls `intr(frame)`, on a
stack kept for interrupts ([processes](processes.md)).

The frame, `struct trapframe` in `sys/i286/frame.h`, is on the kernel
stack. Because that stack is inside the kernel's data segment, `frame`
is an ordinary near pointer. Whatever `trap` changes in the frame is
what the interrupted code resumes with.

## Not done yet

On a real machine, the system has started from a SCSI disk through a
1542CF's BIOS, from a 1.44 MB diskette that the system made, and from
the install diskette's `miniroot`. `/boot` has also started DOS on a
second SCSI disk (`sd(1)`) on a real machine.

A RAM disk image has started the system only in the emulator. The
emulator's BIOS is the PS/2 Model 30 286's own, but its drives are not
real drives. The kernel retries reads of a RAM disk image three times,
and the boot programs retry their reads three times. In the emulator
neither has ever had to.
