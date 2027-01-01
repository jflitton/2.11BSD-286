# Disks and tapes

This page explains how the kernel sees a disk on a PC, and what each of
the disk, diskette and tape drivers does. Read it before you change one
of those drivers. `tests/kernel` runs the disk drivers, booting from a
hard disk that holds the root and the swap area, and `tests/tape` runs
the tape driver. The manual pages [wd(4)](../usr/src/man/man4/wd.4),
[sd(4)](../usr/src/man/man4/sd.4) and
[aha(4)](../usr/src/man/man4/aha.4) say what someone using the disks
needs to know, and what each driver's messages mean.

## Devices

The table gives each driver's major numbers, as a block device and as a
character device.

| block | character | devices | driver |
|-------|-----------|---|--------|
| 0 | 7 | RAM disks: 0 is the image the boot program loaded, 1 is a swap area | `sys/i286/rd.c` |
| 1 | 8 | hard disks on the AT disk controller, or an XT-IDE or XT-CF card | `sys/i286at/wd.c` |
| 2 | 9 | SCSI disks on an Adaptec AHA-1540 or 1542 | `sys/i286at/sd.c`, `aha.c` |
| 3 | 11 | diskettes on the AT diskette controller | `sys/i286at/fl.c` |
| | 13 | SCSI tapes on the same Adaptec as the SCSI disks | `sys/i286at/st.c`, `aha.c` |

A hard disk's minor number holds the drive number in bits 3 and up, and
the partition (`a` to `h`) in the low three bits, so `wd0a` is 0 and
`wd1c` is 10. Add 64 for the character device of the
[whole drive](#the-whole-drive), so `rwd0` is 64 and `rwd1` is 72. A
diskette's minor number is the drive number, so `fl1` is 1.

The character device transfers whole sectors only. A count that is not a
multiple of 512 is refused (`EINVAL`). Upstream's programs that read a
file system directly read the superblock with a count equal to the size
of its structure, which the PDP-11's disk controllers allow. On the 286
these programs read the whole 1K block that holds the superblock.

A device's inode holds the device number where a file's inode holds the
addresses of its blocks. A device inode has no size, and truncating a
device inode does nothing (`itrunc`), as in 4.4BSD. So the device number
is left alone by `dd` with `seek`, and by an open with `O_TRUNC`, which
is how `mkfs` opens a disk. `tests/programs` checks that the device
number survives both.

The disk devices belong to the group `operator`, as upstream's `MAKEDEV`
makes them. `disklabel` and `quot` run with that group, as upstream installs
them, so that an operator may run them. The swap areas' block devices belong
to the group `kmem`, for `ps`.

## PC partitions

A PC hard disk can be shared between operating systems through the
partition table at the end of its first sector. The table gives each of
up to four systems a range of sectors, and a type number on each range
says which system owns it. The hard disk drivers read that sector when a
drive is first opened, with code they share (`sys/i286at/pcdisk.c`).

- If the table has an entry with 2.11BSD's type number, 0xB9
  (`PCP_2BSD`), the system uses only that range of sectors.
- If there is no table, or no entry for 2.11BSD, the system uses the
  whole disk.

A drive is read this way again each time it is opened after all its
partitions were closed. So when the last of a drive's partitions is
closed, the close waits until the driver has done every transfer it
holds for the drive (`pcdkclose`), as the close of 2.11BSD's `ra`
driver does. A driver adds a partition's start to a block's number
when it starts the transfer, and while the table and the label are
being read the drive has no partitions. A block still waiting then
would be written at the same number counted from the drive's first
sector.

Either way, the disk label (`sys/h/disklabel.h`) is the second sector of
the system's PC partition, and the partitions in the label are counted
from the start of the PC partition. So the code that reads, checks and
writes labels, which all 2.11BSD disk drivers share, is unchanged. Only
the driver knows where the system's PC partition begins on the drive,
and the driver adds that offset to every sector number.

A label with a partition that runs past the end of the system's PC
partition is refused, the same as a damaged label. A partition that
overlaps another system's sectors would let a file system be written on
that system's sectors. The same check applies when `disklabel` gives
such a label to the kernel to use or to write (`DIOCSDINFO`,
`DIOCWDINFO`). The drivers' `ioctl` routine is `pcdkioctl`, which
refuses the label with `ENOSPC` before the label code that all 2.11BSD
drivers share (`ioctldisklabel`) sees it. This check needs the size of
the system's PC partition, which is saved at the drive's first open
(`pg_part`).

A drive with no label, or with a refused label, gets a single partition
`a` that covers the system's PC partition. That is enough to read the
drive but not to boot from it: the swap area is partition `b` of the
root drive, and the label must mark partition `b` as swap.

There are two more things to know about the partition table:

- The type number 0xB9 is not registered anywhere, because there is
  nobody to register these numbers with. 0xB9 was picked because it was
  not known to be in use, but it has not been checked against the lists
  of type numbers that people maintain.
- A disk that belongs entirely to the system must still leave the
  partition table's area in its first sector empty. Otherwise a boot
  program there could be read as a table. The system's boot block leaves
  that area empty.

### The whole drive

`fdisk` changes the partition table from inside the system
([fdisk(8)](../usr/src/sbin/fdisk/fdisk.8)). Its commands and what it
prints are those of Linux's `fdisk`. `install` runs `fdisk` when it is
told to edit the table ([sharing a disk](install.md#sharing-a-disk)).

`fdisk` reads and writes the first sector through the character device
of the whole drive, `/dev/rwd0` or `/dev/rsd0`, which FreeBSD 2.2 has
under the same names. That device begins at the drive's first sector
whatever the table says, and ends where the drive ends
(`PCD_WHOLE`, `pcdkfirst` and `pcdkcheck` in `sys/i286at/pcdisk.c`). The
drive has no label for it. `DIOCGDINFO` returns a label that the driver
makes up, with the drive's size and the geometry that the BIOS has for
the drive, and the calls that set a label are refused. Opening the whole
drive does not count as opening a partition. So after `fdisk` writes a
table, the kernel reads it when a partition of the drive is next opened
with no other open. While a partition is open, the kernel goes on using
the table it read. `PCDIOCRRPART` on the whole drive then fails with
`EBUSY` if the table on the drive gives the system another part of the
drive than the kernel is using. `fdisk` makes that call after it writes
a table, and with `-l`, and says to reboot as Linux's `fdisk` does when
its `BLKRRPART` fails. `partition` and `install` stop there, because the
label and the system would go where the old table has the 2.11BSD
partition.

The BIOS's geometry matters because each entry of the table also gives
its partition's first and last sector as a cylinder, a head and a
sector, and the program in the first sector reads the bootable
partition through the BIOS with those. An IDE drive's own geometry,
which the `wd` driver uses, can be another. The kernel asks the BIOS for
the geometry of its first four hard disks before it leaves real mode
(INT 13h, function 8, in `sys/i286/mch_start.s`). The BIOS numbers the
drives of the AT disk controller first, so a SCSI drive's number there
is its own plus the number of `wd` drives. If the BIOS does not know a
drive, the label has the driver's geometry.

When `fdisk` writes the table of a disk that had no partitions, it also
writes the program of `mbr.s`, which is the file `/mdec/mbr`
([booting](boot.md#from-a-hard-disk)). A disk that has partitions keeps
the program it has. `partition -w`, which `install` runs for the whole
disk, has `fdisk` empty the table before it writes the label.

On a disk that belongs entirely to the system, the table stays empty and
the drive's second sector has the 2.11BSD label. `fdisk` looks for that
label when the table is empty, and prints `2.11BSD uses the entire disk.`
below the table. Adding a partition to such a disk replaces the system's
boot block with the program of `mbr.s`, and the system no longer starts.
So `fdisk` asks before it writes a table with partitions there.

## The largest file system

A partition can be at most 2047 MB, because a file system must be smaller
than 2 GB. To use the rest of a bigger disk, add partitions with
`disklabel`.

## Where the root is

If the boot program loaded a RAM disk image, or named one for the
kernel to load, that image is the root, and the swap area is the second
RAM disk. Otherwise the root is the device that the boot program says
it loaded the kernel from, and the swap area is partition `b` of the
same drive. `swapon` adds more swap partitions once the system has
started ([`swapon(8)`](../usr/src/sbin/swapon/swapon.8)).

`/boot`, which loads the kernel from a hard disk, does say which device
it used. [Booting](boot.md) describes how `/boot` decides. Its first
test is whether the disk's label marks the disk as a SCSI disk. The
diskette's boot sector (`fdboot.s`) does not say. In that case the root
is `diskroot` (`sys/i286/conf.c`), which is partition `a` of `wd0`
unless the kernel file is changed with `tools/kpatch.py`. A `diskroot`
of 512, which is major number 2 and minor number 0, puts the root on
partition `a` of the first SCSI disk.

A crash dump also goes to the swap area on the root's drive, if that
drive's driver can write a dump ([crash dumps](#crash-dumps)).

## The AT disk controller (`sys/i286at/wd.c`)

The PC/AT's disk controller was a WD1003, which runs ST-506 drives, also
called MFM drives. The WD1006 is the same controller for RLL drives. IDE
drives respond at the same ports and accept the same commands. The
driver handles that controller, at 0x1F0 with interrupt request 14, and
its two drives. A McIDE, an IDE controller for Micro Channel, uses the
same ports and interrupt request, so the driver runs it in the same way.
The driver also handles the two drives of an 8-bit XT-IDE or XT-CF card
([below](#xt-ide-and-xt-cf-cards)). It does not look for the second IDE
channel of a later PC, at 0x170 with interrupt request 15. If the root's
disk is there, the kernel finds no disk to swap on and stops with
`panic: swsiz`.

- The driver looks for all its drives at start-up, before the network's
  drivers look for their cards, or when the root's drive is opened, if
  that is sooner. The driver claims the ports it finds a controller at,
  as the SCSI driver claims the adapter's, so that no other driver's
  probe touches those ports. The drives are numbered in the order the
  BIOS numbers them, with the controller's two drives first and the
  card's drives after them. So a drive on a card is `wd0` if the
  controller has none. An IDE drive answers the identify command with
  its size and geometry, which the driver prints:

  ```
  wd0: 86B_HD00, 20 MB: 615 cylinders, 4 heads, 17 sectors
  wd0: CHS addressing, 16-sector transfers
  ```

- Before the driver gives a drive any command, it reads the drive's
  status, as NetBSD's `wdc.c` does. There is no drive if the status is
  0xFF, or is the byte just written to the drive and head register,
  which an empty bus can give back. A drive that is not ready is given
  no command, as in Linux 2.0's `ide.c`. A drive is busy from the
  identify command until its answer is ready. A drive that is never
  seen busy, and neither answers nor reports an error, did not take the
  command. The driver gives up on such a drive after 2,000 reads of its
  status, which take a few hundredths of a second. This is how the
  driver finds that a second drive is missing when an old drive, alone
  on its cable, gives its own status for the second drive.

- An ST-506 drive cannot answer the identify command, so the driver
  takes the drive's geometry from the BIOS. The BIOS has a table for the
  drive type set in its setup, and keeps the type in the CMOS memory.
  The INT 41h vector holds the address of drive 0's table, and the INT
  46h vector that of drive 1's. The kernel copies both tables as it
  starts, while the BIOS is still there (`sys/i286/mch_start.s`). A
  drive with no type is taken to be absent, and so is a drive that then
  fails to recalibrate. Linux's `hd.c` and NetBSD's `wdc.c` decide the
  same way. An IDE drive too old to answer the identify command is
  treated as an ST-506 drive.

  ```
  wd0: BIOS type 9, 112 MB: 900 cylinders, 15 heads, 17 sectors
  wd0: CHS addressing, 1-sector transfers
  ```

- The WD1007, for ESDI drives, answers the identify command as an IDE
  drive does. No WD1007 has been tried.
- Sectors are addressed by number if the drive supports it, and by
  cylinder, head and sector if not. A drive with more than 8 heads has
  the controller's fourth head line turned on, which a WD1003 needs.
- Writes to an ST-506 drive use write precompensation from the cylinder
  that the BIOS's table gives.
- A drive that can transfer several sectors per interrupt is set to do
  so, up to 16 (`wdmulti`). A file system block then takes one command
  and one interrupt. An ST-506 drive transfers one sector per interrupt.
- A transfer is one command, however long it is. The queue is sorted by
  cylinder (`disksort`), with reads before writes.
- A failed transfer is tried four times in all, and then reported. The
  count starts again whenever part of the transfer succeeds. Before the
  transfer is tried again, the drive recalibrates, in case its heads are
  not on the cylinder it thinks, and the driver prints the error, as in
  `wd0: sector 61: error=10<noid>, recalibrating`. A sector that was
  marked bad when the drive was formatted is reported at once, without
  being tried again. `badsect` keeps a file system from using such a
  sector.
- Once a second the driver checks the transfer in progress. If the
  drive has finished but its interrupt was lost, the driver carries on
  and reports this once. If the drive has not answered for longer than
  its time limit, 30 seconds (`wdtimeout`), the controller and both
  drives are reset, and the transfer is tried again, as after an error.
  After the reset each drive is given its geometry again, and an ST-506
  drive recalibrates. If a drive is not ready after the reset, every
  transfer fails from then on.
- The processor waits at most 10 to 20 ms for a busy drive. The
  transfer then waits for the next check.
- When the system stops (`boot` in `sys/i286/machdep.c`), after its last
  write, a drive with a write cache is told to write its cache to the
  disk (FLUSH CACHE), as NetBSD does. A drive has the command if its
  identify data says so, or says the drive meets ATA-4 or later. When
  the system halts, an ST-506 drive's heads are moved to the landing
  zone in the BIOS's table, as DOS's PARK programs did (`wd0: parked`).
  IDE drives park their heads themselves.

Data moves between the controller's port and memory with a single string
instruction, in `pinsw` and `poutsw` (`sys/i286/mch_copy.s`). These
routines take a physical address and point a descriptor reserved for
this purpose at that address. So the driver treats a buffer from the
buffer pool, a process's memory during raw I/O, and a segment being
swapped all the same way, and none of them is copied on the way.

### XT-IDE and XT-CF cards

These are 8-bit cards for IDE drives and CompactFlash cards. They were
made for the PC/XT. People fit them in an AT for the BIOS in their ROM,
the XTIDE Universal BIOS, which starts drives that the AT's own BIOS
does not know. A card only passes the drive's registers through, at
ports of its own, so the drive takes the same commands, and the kernel
does not use the card's BIOS. The cards differ in where the registers
are and in how the drive's 16 data lines cross the 8-bit bus:

| card | registers | data |
|---|---|---|
| XT-IDE rev 1 | eight ports in a row, as on the AT's controller | the high byte is held in a latch, 8 ports from the low byte |
| XT-IDE rev 2 and later, and a rev 1 with the "Chuck mod" | the same with address lines 0 and 3 swapped | the latch is at the next port, so a single string instruction reads a sector |
| XT-CF, XT-CF-lite | two ports apart | only 8 of the 16 lines reach the bus, so the CompactFlash card is put in its 8-bit mode and gives a byte at a time |
| Lo-tech 8-bit IDE adapter | as the XT-CF | all 16, the low byte at one port and the high byte at the next |

The driver takes these layouts, and the way to tell the cards apart,
from the XTIDE Universal BIOS.

- The driver looks for one card at the ports in `wdxtport`: 0x300 and
  every 0x10 up to 0x3A0, then 0x3E0, then every 0x10 from 0x200 to
  0x2E0. A card's switches can set any of those ports. The list leaves
  out 0x2F0 (COM2) and 0x3B0 to 0x3D0 (the display). A
  card has no registers of its own, so what the driver finds is the
  card's drive. The drive's status can be read at two ports, and which
  two tells an XT-CF from an XT-IDE. The driver only reads until the
  status has shown at both. An XT-IDE is a rev 2 if a value written to
  rev 2's port for the sector number reads back. The driver reports the
  card it found:

  ```
  wd: XT-IDE rev 2 at 0x300
  wd0: 86B_HD00, 20 MB: 615 cylinders, 4 heads, 17 sectors
  wd0: CHS addressing, 16-sector transfers
  ```

- The XT-CF and the Lo-tech adapter are at the same ports. The driver
  reads the drive's answer to the identify command 16 bits at a time. If
  the drive's name in that answer is not text, the card reaches only 8
  of the data lines, and is an XT-CF. A Lo-tech adapter is reported as
  `8-bit IDE adapter`.
- If the driver mistakes one kind of card for another, set `wdxttype` to
  the card's real type, which is 1 for an XT-IDE rev 1, 2 for a rev 2, 3
  for an XT-CF and 4 for a Lo-tech adapter. With 5 the card is one of
  the last two, and the driver finds out which. The driver then uses the
  card at the first port in `wdxtport`, and does not search for one.
  `tools/kpatch.py` sets both variables in a kernel file.
- A card's drives must answer the identify command.
- The driver does not use a card's interrupt line, because many cards
  have none, and an 8-bit slot has only the lines that a 286's other
  cards use. The driver reads the drive's status instead. A CompactFlash
  card answers a read almost at once, and the processor waits for that,
  for 1 or 2 ms at most. If the drive takes longer, the driver looks
  again at each tick of the clock, 60 times a second.
- A card is slower than the AT's controller. An XT-IDE moves each word
  as two bytes, and each byte takes instructions of its own, except when
  a rev 2 reads. The processor does nothing else while it waits for the
  drive. In the emulator, the disk test's work took 63 seconds on a
  rev 1 card and 47 on the AT's controller.
- A reset puts a CompactFlash card back in its 16-bit mode. After the
  driver resets an XT-CF card's drives, the driver puts the drives in
  the 8-bit mode again.
- `/dev` has `wd0` and `wd1`. On a machine with more than two drives on
  the two controllers, make the devices for the others with
  `cd /dev; sh MAKEDEV wd2 wd3`.

## The Adaptec SCSI adapter (`sys/i286at/aha.c`, `sd.c`)

The driver supports the AHA-1540 and 1542, models B, C, CF and CP, and
the AHA-1640, which is a 1540 for Micro Channel.
`aha.c` drives the adapter, `sd.c` the disks on it, and `st.c` the tapes
([below](#scsi-tapes-sysi286atstc)). The comment at the top of
[`aha.c`](../usr/src/sys/i286at/aha.c) says how the driver finds the
adapter, which needs no settings in the kernel, and why no data is
copied.

- The driver looks for the adapter at 0x330, 0x334, 0x230, 0x234, 0x130
  and 0x134, in that order (`ahaports`). At each address the driver
  first reads the adapter's status and interrupt flags. Only if they
  could be an idle adapter's does the driver reset the adapter there and
  wait for it, which takes up to 17 s on a 25 MHz 286 when no adapter
  answers. So the driver passes at once over another card's ports, and
  over empty ports on a machine where they do not read 0xFF.
- The machine's Reference Diskette sets up an AHA-1640. The number that
  the driver prints as its `dma` is its place in the competition for the
  bus, and not a DMA channel ([booting](boot.md#micro-channel)).
- A C, CF or CP whose BIOS is set for disks over 1 GB locks its
  mailboxes against drivers that do not know about that setting. The
  driver unlocks the mailboxes.
- The driver scans the SCSI bus at start-up, or when the root's disk is
  opened, if that is sooner. The disks the driver finds become `sd0`,
  `sd1` and so on, in order of SCSI ID, up to four disks. Only logical
  unit 0 of each target is used, and only disks with 512-byte sectors.
- A SCSI disk has no cylinders or heads of its own. The disk's label
  gets the geometry that the adapter's BIOS invents: 64 heads and 32
  sectors per track, or 255 and 63 on a disk over 1 GB when the adapter
  is set for that. The label uses this geometry because the partition
  table and whatever boots the machine count in this geometry.
- A disk's speed depends on how data is passed on two buses, the AT bus
  and the SCSI bus. When the driver finds the adapter and the disks, it
  prints how each bus is set, as the adapter reports it. There is one
  line for the adapter and one for each disk:

  ```
  aha: AHA-1542CF at 0x334 irq 10 dma 5 id 7, bus on 11 off 4 us, 5.0 MB/s
  sd0: 86Box 86B_HD00 3.50, 64 MB, id 0, async
  ```

  `bus on` is how long the adapter holds the AT bus, and `off` is how
  long the adapter then releases the bus for. The speed after them is
  the adapter's own rate on the AT bus, with two figures if it reads and
  writes at different rates. A disk that negotiated synchronous transfer
  with the adapter shows `sync 5.0 MB/s`, the negotiated rate. The
  emulator's disk shows `async`.
- The adapter holds the AT bus for 11 microseconds at a time and
  releases it for 4, which is its factory setting. Other drivers for the
  adapter set 7 and 5, so that a diskette drive's DMA is not kept
  waiting. At 11 and 4, the system has formatted and written diskettes
  on a real machine whose root is on a SCSI disk.
- Holding the AT bus longer reads a disk faster. On a real machine a
  disk read at 2.0 MB/s with 7 and 5, at 2.4 with 11 and 4, and at 2.8
  with 15 and 1, which are the most and the least the adapter allows.
  But at 15 and 1 the processor has the bus only a sixteenth of the time
  while a transfer lasts, up to 14 ms for 64K. Interrupts are served
  that much later, a serial port with no FIFO can lose characters, and
  memory refresh has no room.
- The adapter's three settings can be read and changed while the system
  runs, between commands, with `sysctl machdep.aha_buson`, `aha_busoff`
  (both in microseconds) and `aha_speed` (50, 57, 67, 80 or 100, in
  tenths of a megabyte per second). A speed that the machine's memory
  cannot keep up with corrupts the data that is read and written,
  including the file system's own blocks.
- A command is described to the adapter in a command control block
  (CCB). The disks have one command outstanding at a time, in a CCB of
  their own. The tapes have another CCB, whose command can be
  outstanding at the same time, because a target disconnects from the
  bus while it works. So a tape rewinding for a minute does not hold up
  the disks. The disks' command covers the transfer at the head of the
  queue, plus as many of the transfers after it as go in the same
  direction and each begin on the disk where the one before ends, up to
  16 transfers and 32K in all. The adapter is given a scatter-gather
  list of where each transfer's data is, and fills or empties those
  areas in turn, so still nothing is copied. Joining transfers saves
  time because a file is a series of 1K transfers, and a command costs
  the processor and the disk as much for 1K as for 16K. The transfers in
  the outstanding command are kept off the queue until the command ends,
  so that `disksort` cannot put another transfer among them.
- Transfers can be joined only if they are in the queue together. Blocks
  written to a file are queued together when the disk is slower than the
  program writing them. Blocks read from a file would arrive one at a
  time, each when it was needed. So when a file on this disk is read in
  order, the kernel reads ahead up to 16 blocks that are contiguous on
  the disk. The kernel starts those reads together eight blocks before
  the reader reaches them, and holds the driver back until all of them
  are in the driver's queue (`breadrun` in `sys/sys/ufs_bio.c`,
  `bioplug`). The variable `ramax` holds the 16. Patching `ramax` to 1
  leaves upstream's single block of read-ahead. `wd` does not join
  transfers. On its disks a file is read ahead by one block, because
  more read-ahead would only make the queue longer.
- A failed command is tried four times, unless the target understood it
  and refused it, or the target is not there. If a command for several
  transfers still fails, the driver sends each transfer by itself, so
  that each one succeeds or gets its own error, and prints a message
  saying so.
- Once a second the driver checks the commands that are still
  outstanding. If the adapter says a command has finished, the command's
  interrupt was lost. The driver then carries on and reports this once.
  If a command has been outstanding longer than its time limit, 30
  seconds for a disk command (`ahatimeout`), the adapter and the SCSI
  bus are reset. Each command that was outstanding is then sent again or
  failed, as its driver decides.

## SCSI tapes (`sys/i286at/st.c`)

The tape driver runs any SCSI tape drive on the Adaptec, alongside the
disks, through upstream's tape interface (`mtio.h`). The driver asks a
drive what it can do, not what model it is.
[`st(4)`](../usr/src/man/man4/st.4) says how a program sees the tape
driver, with the device names, the two kinds of record, the tape marks
and the `ioctl` calls. The rest of this section is about what the driver
does behind that interface.

- A read can stop short at a tape mark, at the end of the written data,
  or at a shorter record. The drive reports in its sense data how much
  it did not transfer, and the driver uses that. A drive that returns a
  short record with no error, as 86Box's drives do, leaves only the
  adapter's count to go by. A C, CF or CP gives that count when the
  command asks for it (CCB opcode 3). The driver uses the adapter's
  count only when there is no sense data, because 86Box's adapter leaves
  0 in the count when there is.
- 86Box's tape drives differ from real ones in two ways that
  `tests/tape` works around. First, a fixed-block read that reaches a
  mark after some blocks reports that it read the whole length, so the
  test reads whole files. Second, 86Box's HP C5683A reports block limits
  of 512 bytes to 32K, so the driver runs the C5683A as a drive with
  512-byte blocks. The test's DAT drive is the Archive Python, which
  takes variable-length records, as a real DAT drive does.
- A tape that was written gets one tape mark when it is closed.
  Upstream's drivers write two, which marks the end of a nine-track
  tape, and then back up over the second. A QIC drive writes only at
  the end of the data on the tape, so a mark there could not be written
  over. Closing a tape waits for the rewind, though closing a disk does
  not wait.
- A read or a write may take 15 minutes before the adapter is reset. A
  command that may move the whole tape (a rewind, a skip over files, or
  writing a tape mark) may take 4 hours.
- There is no block device for tapes. Upstream has one, for reading 1K
  blocks through the buffer cache, but nothing here reads a tape that
  way.

On a real machine the driver has run an HP C1533A, a DDS-2 DAT drive, on
a 1542CF. `tar` wrote two archives on one tape, `mt fsf 1` moved over
the first, and `tar` listed the second. `tcopy` found each record still
the 10K that `tar` wrote, though `tcopy` reads 31.5K at a time, so the
drive took variable-length records, as a DAT drive does. `dump` wrote
the 34 MB file system of `/usr/src` to the tape, and `restor x` took two
files back from the tape, which `cmp` found the same as the originals.

### The tape programs

`mt`, `tcopy`, `ansitape`, `vmsprep` and `vmsbackup` work with any of
these drives. The programs use upstream's device names for drive 0.
`tar` and `dump` write `/dev/rmt8`, and `mt` and `ansitape` use
`/dev/nrmt8` and `/dev/rmt12`. `ansitape`, `vmsprep` and `vmsbackup` are
in the package `vmstape`. The tapes `ansitape` makes, as VMS writes
them, have records of variable length, which a fixed-block drive such as
QIC cannot read ([the notes on
`ansitape`](../usr/src/new/ansi/README.286)).

## The diskette controller (`sys/i286at/fl.c`)

The PC/AT's diskette controller is an NEC 765 at 0x3F0, with interrupt
request 6, DMA channel 2 and two drives.
[`fl(4)`](../usr/src/man/man4/fl.4) describes the diskette formats and
`flformat`. Like upstream's driver for the PDP-11's RX02 diskettes, this
driver has no label or partitions of its own. The RX02 driver has a
device for each density, but this driver has one device for each drive,
`fl0` and `fl1`, and finds out for itself which format the diskette in
the drive has:

- The driver reads the drive types from the clock chip's CMOS memory,
  where the machine's setup program stored them. A 5.25 inch double
  density drive takes 360K diskettes, with 40 cylinders. A 360K
  diskette in a 1.2 MB drive is not supported, because the drive would
  have to step its head two tracks for each cylinder.
- At the first transfer after the drive was last closed, the driver
  reads the header of whichever sector passes under the head (the 765's
  READ ID), at the data rate of each format the drive takes, largest
  first. A 720K diskette read at the 1.44 MB rate has no readable
  header, so the next rate is tried.

DMA cannot cross a 64K boundary in memory. A transfer is split at the
boundary, and a sector that straddles a boundary goes through a 512-byte
kernel buffer that crosses none. If an interrupt has not come within
three seconds, as happens when there is no diskette in the drive, the
controller is reset and the transfer fails. The motor is stopped three
seconds after the last transfer.

The driver holds the controller in reset for ten reads of port 0x80,
which no device uses for input. It must not read the controller's own
status register to pass the time. In QEMU, that read ends the reset, and
the interrupt that the driver waits for never comes.

`mtools` reads and writes MS-DOS diskettes through the raw device
([mtools](../usr/src/local/mtools/README.286)). `mount` refuses such a
diskette. A hard disk's label says which partitions hold a file system,
and a diskette has no label, so `mount` checks the superblock itself: it
takes no device whose superblock has sizes or counts that no file system
has. A diskette that holds a
file system with `/boot` and a kernel, and has the boot block
`/mdec/fluboot` in its first sector, can boot the system
([booting](boot.md#from-a-diskette-with-a-file-system)). The root file
system is then on a hard disk, or is a file `miniroot` on the diskette
that `/boot` loads into memory. A diskette has no room for a root and a
swap area, as upstream's documentation says of its own diskettes.

On a real machine the system has formatted 1.44 MB and 720K diskettes,
made file systems on them and copied files to them. It has also booted
from the 1.44 MB diskette with the `/boot` and kernel that were copied
to it. `tools/fsck.py` then found nothing wrong with the diskettes.

## Crash dumps

After a panic the kernel syncs the disks, writes its memory to the swap
area and restarts the machine, as upstream's kernel does (`dumpsys`,
`sys/i286/machdep.c`). Before restarting, the kernel waits 15 seconds,
as FreeBSD's does, so the message can be read on the screen
([console](console.md)). `reboot -d` does the same without a panic. At
the next boot `/etc/rc` runs `savecore` to save the dump ([crash
dumps](debugging.md#crash-dumps)).

- The dump starts 512 sectors into the swap area (`dumplo`,
  `sys/i286/conf.c`), so that processes swapped out as the system
  restarts do not overwrite the dump before `savecore` has saved it.
  Upstream sets the dump device in the kernel configuration (`DUMPDEV`).
  This kernel finds its disks as it starts, and uses the swap area of
  the disk it booted from, if that disk's driver can write a dump. The
  driver's `d_dump` entry in `bdevsw` says whether the driver can
  (`sys/sys/init_main.c`). The RAM disk driver cannot, so the system on
  the [install diskette](install.md#over-the-network) takes no dump.
- The dump holds memory from address 0 to the end, including the hole
  from 640K to 1M, so that a byte's offset in the dump is its address.
  That is 4,587,520 bytes on the emulator's 4 MB machine. Whatever does
  not fit in the swap area is left out, but the kernel is in the first
  640K, which is written first.
- Before dumping, the kernel writes a header into the first bytes of
  memory, where the real-mode interrupt vectors were, as the PDP-11
  kernel puts its registers in low memory for a dump. The header gives
  `savecore` and `adb` the descriptor table, the size and the registers
  (`struct dumphdr`, [`sys/i286/seg.h`](../usr/src/sys/i286/seg.h)).
- The driver writes the dump 32K at a time, driven by the processor,
  with interrupts off and the controller in whatever state the panic
  left it. `wd` first resets the controller, sets the drive's geometry
  again, and transfers each sector when the drive asks for it. `sd`
  resets the adapter and the SCSI bus, which clears any command that was
  outstanding. `sd` then sends each 32K piece as one command and waits
  for that command (`ahapoll`). The disk refuses the first command after
  the reset, and each command is tried four times.
- The disks' interrupts must be able to come in while the buffers are
  written after a panic. An exception in the kernel arrives with
  interrupts off. `boot` turns interrupts on, and `tsleep` lowers the
  priority level so the disks' interrupts can come in ([interrupts and
  their priority](processes.md#interrupts-and-their-priority)).

## Quotas

[Configuring](configuring.md#disk-quotas) explains how to set quotas up.
This section is about the kernel's part.

The kernel keeps the quota tables in far data (`param.c`), linked by far
pointers. As on the PDP-11, sizes are in bytes, and each inode's quota
is in `ix_dquot` beside the inode table rather than in it. `QUOTA` in
`conf/PC` is off as shipped. A kernel without `QUOTA` fails the quota
calls with EINVAL, as upstream's does, and `login` checks for that.

The `quota` call passes kilobytes both ways, but the kernel and the
quota file count bytes. So when `edquota` sets the usage back, whatever
is over a whole kilobyte is lost until `quotacheck` next counts, as on
the PDP-11.

## Tools

`tools/mkdisk.py` makes a disk image with the geometry it is given, a
label and, if asked, a PC partition table. `mkdisk.py` fills partitions
from file system images, or leaves them for `newfs` to make a file
system on, and writes the sectors that boot the disk. `tools/fsck.py`
checks a file system in an image, or in a partition of a disk image,
without changing the image. `fsck.py` can also print a file from the
file system or list the file system's contents. The tests use `fsck.py`
to see what the kernel left on a disk. On the running system, a bootable
disk is made the way upstream makes one, with `disklabel`, `newfs`,
`dump`, `restor` and `tar`.

### Copying the system to another disk

As root, label the second disk with a sources partition
(`partition wd1`, [partitioning](install.md#partitioning-a-disk)), then:

```sh
newfs wd1a                      # make its root file system
dump 0f - /dev/rwd0a | restor rf - /dev/rwd1a   # copy this system's root to it
fsck -y /dev/rwd1a              # check it
disklabel -B wd1                # make the disk bootable

newfs wd1d                      # make its sources file system
mount /dev/wd1d /mnt            # attach it at /mnt
cd /usr/src; tar cf - . | (cd /mnt; tar xpf -)   # copy the sources
cd /; umount /mnt               # detach it
fsck -y /dev/rwd1d              # check it
```

The copy takes about 20 minutes on a 10 MHz 286. If the new disk will
boot as `sd0`, change `wd0` to `sd0` in the new root's `/etc/fstab`.

## Tested, and not

`tests/kernel` runs the kernel on a hard disk fifteen times. Nine of
the runs boot from the disk with no diskette in the machine. The 2.6 GB
disks have the system beyond the part of the disk that any BIOS can
read, so those runs load the kernel from a diskette. So does the run
with a missing drive, whose BIOS then starts nothing else, and so do the
runs with an 8-bit card that has no ROM.

| kind | disk | system's PC partition | controller, transfers and test settings | kernel loaded from |
|---|---|---|---|---|
| IDE | 20 MB | starts at the second track, set by a partition table | sectors addressed by cylinder, head and sector, 16 per interrupt | the disk; `/boot` uses its default |
| IDE | 17 MB | the whole disk | sectors addressed by number, one per interrupt; `forkswap` makes every new process on the swap device | the disk; `/boot` is given a name that is not a file, then `wd(0,0)sys/unix` |
| IDE | 2.6 GB | starts at sector 5,000,000 | sectors addressed by number, 16 per interrupt; `wdtest` ignores one interrupt, never gives one command, and sends FLUSH CACHE at the halt, with the time limit set to 5 seconds | a diskette |
| MFM | 112 MB, drive type 9, and a second of 20 MB, type 2, with nothing on it | starts at the second track | a WD1003 in the AT clone; sectors addressed by cylinder, head and sector, one per interrupt; `wdtest` ignores one interrupt, never gives one command, asks once for a sector past the end of a track, and sends FLUSH CACHE at the halt, with the time limit set to 5 seconds | the disk, through the BIOS; `/boot` uses its default |
| MFM | 40 MB, drive type 17, which the CMOS memory gives in a byte of its own; the CMOS memory also gives drive 1 a type, but there is no drive 1 | starts at the second track | a WD1003 in the AT clone; sectors addressed by cylinder, head and sector, one per interrupt; the BIOS stops to report the missing drive, and F1 is pressed | a diskette |
| XT-IDE rev 1 | 20 MB | starts at the second track | the card at 0x300, and no AT disk controller; sectors addressed by cylinder, head and sector, 16 at a time | the disk, through the card's BIOS; `/boot` uses its default |
| XT-IDE rev 1 | 20 MB | starts at the second track | the card at 0x380, past the ports the driver tries first, with the card's BIOS set to look there | the disk, through the card's BIOS; `/boot` uses its default |
| MFM and XT-IDE rev 1 | 112 MB, drive type 9, on a WD1003, and a second of 20 MB on the card, with nothing on it | starts at the second track | the AT clone, with both controllers | the disk, through the BIOS; `/boot` uses its default |
| XT-IDE rev 2 | 17 MB | starts at the second track | sectors addressed by number, 16 at a time | a diskette |
| XT-CF | 20 MB, and a second of 20 MB with nothing on it | starts at the second track | both drives in the 8-bit mode; `wdtest` never gives one command, with the time limit set to 5 seconds | a diskette |
| Lo-tech 8-bit IDE adapter | 17 MB | the whole disk | sectors addressed by number, one at a time | a diskette |
| SCSI | 20 MB, ID 0 | starts at the second track | adapter at 0x330, interrupt request 11, DMA channel 5 | the disk, through the adapter's BIOS; `/boot` uses its default |
| SCSI | 20 MB, ID 0, with a swap area of 8 MB | starts at the second track | the same adapter; `ahatest` delays the end of each command, and the test program runs a process that forks 240 times | the disk, through the adapter's BIOS; `/boot` uses its default |
| SCSI | 20 MB, ID 0, with a swap area of 8 MB | starts at the second track | the same adapter; `ahatest` delays the end of each command, `expandswap` has the swapper asked for each process that needs new memory, and the test program runs 200 processes that each execute two programs | the disk, through the adapter's BIOS; `/boot` uses its default |
| SCSI | 2.6 GB, ID 5 | starts at sector 5,000,000 | adapter at 0x334, interrupt request 10, DMA channel 6, adapter BIOS off; `ahatest` ignores one interrupt, never sends one command, and fails one command for several transfers, with the time limit set to 5 seconds | a diskette, with `diskroot` changed |

In each run the test program:

- reads the label;
- writes and reads 20K directly to a partition, from an odd address in
  its memory;
- reads the same data through the buffer pool;
- reads and writes across the end of the partition;
- writes, reads and removes files of 300K.

The test program runs 24 processes, which do not all fit in memory, and
the kernel swaps them to the disk. After the kernel has halted,
`fsck.py` must find nothing wrong with the file system and must find the
last file the test wrote. Some boots check more:

- On the 2.6 GB IDE boot, the first MFM boot and the 2.6 GB SCSI boot,
  `wdtest` or `ahatest` makes the driver ignore an interrupt and never
  give a command. The driver must have reported that an interrupt was
  lost and that a command timed out.
- On the first MFM boot the driver must have found both drives with the
  BIOS's geometry. The driver must also have reported the sector it
  could not find, and recalibrated the drive. The test writes the second
  drive's last sector, which must then be the last in the second drive's
  image, and at the halt both drives park.
- On the second MFM boot the driver must find no drive 1.
- On each boot with a card the driver must have reported the card that
  the machine has. With a WD1003 beside the card, the card's drive must
  be `wd1`, and the test writes the card drive's last sector.
- On the XT-CF boot the driver must have reported the command that timed
  out. The driver then resets the drives, and must put both in the 8-bit
  mode again.
- On the last SCSI boot the driver's first command for several transfers
  is made to fail each time it is tried. The driver must have reported
  that it then tried the transfers one at a time.

The disk boots use 64 buffers, as on a machine with 1 MB, except the
first SCSI boot, which has 128 so that some buffers hold file data
(docs/performance.md). The first SCSI boot also makes the driver see
each command's end only at the next clock tick (`ahatest`), as if the
disk were slow, because the emulator's own disk answers before a second
transfer can be queued. Without `ahatest`, no write is ever joined to
another, and nothing arrives while a command for several transfers is
outstanding.

The second SCSI boot is for the swap area
([swapping](processes.md#swapping)). The test program runs a process of
about 100K that forks 240 times, thirty children at once, on a machine
with room for about four of them. Each child checks that its memory is
its parent's as it was at the `fork`. With `ahatest` the parent spends
much of its time writing a child to the swap area, and the swapper,
which puts out the process longest in memory, must not put the parent
out until the child is written.

The third SCSI boot is for a process that needs more memory while the
machine is short of it. The test program runs 200 processes, twenty at
once, on a machine with room for about nine of them. Each process
executes a small program, which at once executes a larger one, as a
shell's `gzip -dc` executes `gzip` and then `gunzip`. The larger program
takes 30,000 bytes more, marks all its memory, and holds the processor
for a second or two. Its arguments and its marks must be as they were
left, at the start and at the end. `expandswap` makes each process that
needs new memory for a segment ask the swapper to put it out, at the
moment when the segment has its new size and still has its old memory.
The swapper must refuse every time. A process put out at that moment
has memory freed that belongs to another process, and the kernel soon
stops with a panic or programs quietly get wrong data.

Two more boots have the root on the RAM disk and a hard disk beside it,
SCSI on one and IDE on the other, so that nothing has the hard disk open
but the test program. The test program writes 24K through the buffers to
a partition, closes it, opens the drive again at once, and reads the
24K back directly, six times. `ahatest` and `wdtest` delay each
interrupt to the next clock tick, so the blocks are still in the
driver's queue at the close. What is read must be what was written, and
afterwards the first 100K of the drive, which is before that partition,
must be unchanged.

The emulated PS/2's BIOS, as the tests set it up, does not boot from a
drive on an IDE controller. So for the IDE boots the emulator also gets
the XTIDE Universal BIOS, alongside the controller. The kernel's driver
does not use the XTIDE BIOS. The PS/2's BIOS does not boot from a WD1003
either, so the MFM boots run on the AT clone (`CPU=at`), whose BIOS
boots from the drive type in its CMOS memory.

86Box has only the XT-IDE rev 1 card. The other three cards are added to
86Box by `tests/harness/86box-xtide.patch`, and the three boots that
need them are skipped on an 86Box without the patch. The emulator's
drives answer at once, so the driver's look at each clock tick runs only
for the command that is never given.

No drive in these runs has FLUSH CACHE, because the emulator's IDE
drives on the AT bus say they meet ATA-3 at most. So `wdtest` has the
command sent to every drive on the 2.6 GB IDE boot and the first MFM
boot. The IDE drive takes the command and the WD1003 refuses it, and the
driver must report neither.

Three boots are on the PS/2 Model 50 (`CPU=m50`), from an IDE disk on a
McIDE, and from a SCSI disk on an AHA-1640 with a partition table and
without one. The driver must name the 1640. The Model 50's BIOS passes
the wrong drive number to the disk's first sector, and the system must
start all the same ([booting](boot.md)).

The emulator's AT adapter is a 1542CF. On a real machine with a 1542CF,
the transfer mode that the driver reported for a disk (synchronous at
200 ns per byte, with an offset of 8 bytes) matched what the disk's own
log said. The emulator's 1542CP responds only after something has
configured it through Plug and Play. The machine's BIOS does not do
that, and neither does this kernel. A real CP in such a machine uses the
settings on its switches and takes the same commands as a CF, so the
system runs on one.

When a command times out, and before a crash dump, the driver resets the
adapter and the SCSI bus. A real adapter may then set its flag that says
the bus was reset, and the driver must go on whether the flag is set or
not. 86Box's adapter sets the flag only with
`tests/harness/86box-aha.patch` ([the
emulator](../tests/README.md#the-emulator)). Nobody has checked yet
whether a real adapter sets it.

`tests/disk/run.sh` has the system make [another
disk](#copying-the-system-to-another-disk), on a blank second drive with
no label. `tools/fsck.py` must find nothing wrong with the new disk's
two file systems, and lists each one (`-l`). Except for what a running
system writes, the new root must match the system's own root name for
name, with the same contents, mode and owner for each file, and the same
other names, links and devices. The sources must be what `/usr/src` has.
Then the machine boots from the new disk alone, and must come up and
build `/boot` and the boot block from the new disk's sources, identical
to the `/boot` and boot block it booted from. Last, the machine boots
from the first disk with both disks attached, and the second disk's
system is booted from `/boot`'s prompt with `wd(1)` ([another system's
disk](boot.md#another-systems-disk)). Only the second disk then has the
kernel that is loaded, and that kernel comes up on the first disk's
root.

`tests/floppy/run.sh` has the system format a 1.44 MB diskette that was
never formatted, in the second drive, and make it a [boot
diskette](boot.md#from-a-diskette-with-a-file-system). `tools/fsck.py`
must find nothing wrong with the diskette. The diskette must hold
`/boot` and `/unix` identical to the root's, begin with the boot block,
and have no sector left as it was. The machine then boots from the 1.44
MB diskette, with a hard disk that the BIOS finds nothing to boot on,
and from there makes a 1.2 MB boot diskette the same way in a 5.25 inch
drive. Booted from the 1.2 MB diskette, the system formats a 720K
diskette, writes the kernel and the boot programs to it with `tar`,
reads them back unchanged, and makes a file system on it. Booted from
the 1.44 MB diskette again, with a 360K drive as the second drive, the
system formats a 360K diskette and makes a file system on it.

`tests/install/run.sh` has the system make the install diskette, and
dump its root to a second disk as it would to a tape. A machine with
that diskette and a blank disk is then booted. The machine must come up
on the miniroot, and there label the disk, make the file system, restore
the dump, check the file system and write the boot block. The disk must
have nothing wrong with it and must hold what the system's root has,
compared as `tests/disk` compares a root, and the machine must boot from
that disk alone.

`tests/programs` gives the system a second disk, labels it with
`disklabel`, and checks `newfs`, `mount`, `badsect`, `icheck`, `ncheck`,
`dcheck`, `clri`, `quot`, `fsck` and `fstat` on it. `tools/fsck.py` then
checks the second disk's file systems from the build host.

`tests/programs` makes a file system with an indirect block, a hole,
links, a device and another user's file. The test checks that `dump`,
`rdump`, `restor` and `dumpdir` copy that file system, in full and level
by level, inode for inode. It also checks `nodump`, `chflags uchg`,
`gcore` against the kernel's own core, and `la`. At the terminal it runs
a command in `window`.

`tests/tape` has the system read a tape the harness wrote, write tapes with
`tar`, `dump` and `ansitape` on a QIC drive and a DAT drive in 86Box, and
read them back and move over them with `mt` ([building and
testing](../tests/README.md#what-each-suite-checks)).

These things are not done, or not tested:

- No test makes a transfer fail on every try, so the report of a
  failed transfer has not run. The retries after an error have run on
  an ST-506 drive and on SCSI. The retry after a reset has run, on IDE,
  ST-506 and SCSI.
- `tests/programs` writes labels and file systems on a second IDE drive,
  the slave. A second SCSI disk is found and given a drive number, but
  nothing has read or written it.
- A SCSI disk that is not spinning is not started. A disk that is slow
  to become ready after a reset is not waited for beyond the four tries.
- SCSI devices that are neither disks nor tapes are listed when the bus
  is scanned, and otherwise ignored.
- The drivers do nothing about bad sectors. `badsect` keeps a bad sector
  out of a file system's use.
- `tests/crash` makes the kernel panic, and makes `reboot -d` take a
  dump, on an IDE disk and on a SCSI disk. Each dump is 4.4 MB. No dump
  has been taken on a real machine.
- `disklabel -B` installs the boot block, and `/boot` is a file.
  `tests/disk` and `tests/install` boot from a disk after
  `disklabel -B`. `tests/flinstall` boots from a partition that `fdisk`
  made beside another system's.
- `tests/fdisk` runs `fdisk` on an IDE disk. `tests/kernel` reads the
  whole drive on each kind of disk it boots from. Nothing has written a
  SCSI disk's partition table, and no table has been changed on a real
  machine.
- The kernel mounts only a partition that the label marks as a 2.11BSD
  file system. `disklabel` changes the label ([its
  notes](../usr/src/bin/disklabel/README.286)). `tests/programs` has
  `disklabel` mark a partition as a 2.11BSD file system, and checks that
  `disklabel` is refused a partition that runs past the system's PC
  partition. These checks have run on an IDE disk only.
- The tests of the disks run in the emulator only. [Hardware](hardware.md)
  lists the disks, adapters and drives that have been used in a real
  machine.
