# Disks and tapes

This document covers how the kernel sees a disk on a PC, the two drivers
for real disks, and the driver for SCSI tapes. The disk drivers run in
the emulator under `tests/kernel`, which boots the kernel from a hard
disk that also holds its root file system and swap area
([booting](boot.md)). The tape driver runs under `tests/tape`.

## Devices

| block | character | | driver |
|-------|-----------|---|--------|
| 0 | 7 | RAM disks: 0 is the image the boot program loaded, 1 is a swap area | `sys/i286/rd.c` |
| 1 | 8 | hard disks on the AT disk controller | `sys/i286at/wd.c` |
| 2 | 9 | SCSI disks on an Adaptec AHA-1540 or 1542 | `sys/i286at/sd.c`, `aha.c` |
| 3 | 11 | diskettes on the AT diskette controller | `sys/i286at/fl.c` |
| | 13 | SCSI tapes on the same Adaptec as the SCSI disks | `sys/i286at/st.c`, `aha.c` |

A hard disk's minor number holds the drive number in bits 3 and up, and
the partition (`a` to `h`) in the low three bits: `wd0a` is 0, `wd1c` is
10. A diskette's minor number is the drive number: `fl1` is 1.
The character device transfers whole sectors only. A count that is not
a multiple of 512 is refused (`EINVAL`). Upstream's programs that read a
file system directly read the superblock with a count equal to the size
of its structure, which the PDP-11's disk controllers allow. Here they
read the whole 1K block that holds the superblock.

A device's inode holds the device number where a file's inode holds the
addresses of its blocks. A device inode has no size, and truncating one
does nothing (`itrunc`), as in 4.4BSD, so `dd` with `seek` and an open
with `O_TRUNC`, which is how `mkfs` opens a disk, leave its device number
alone. `tests/programs` checks this.

The disk devices belong to the group `operator`, as upstream's `MAKEDEV`
makes them. `disklabel` and `quot` run with that group, as upstream installs
them, so that an operator may run them. The swap areas' block devices belong
to the group `kmem`, for `ps`.

## PC partitions

A PC hard disk can be shared between operating systems through the
partition table at the end of its first sector. The table gives each of
up to four systems a range of sectors, and a type number on each range
says which system owns it. The driver reads that sector when a drive is
first opened. The two hard disk drivers share the code for this section
in `sys/i286at/pcdisk.c`.

- If the table has an entry with 2.11BSD's type number, the system uses
  only that range of sectors.
- If there is no table, or no entry for 2.11BSD, the system uses the
  whole disk.

Either way, the disk label (`sys/h/disklabel.h`) is the second sector of
the system's PC partition, and the partitions in the label are counted
from the start of the PC partition. So the code that reads, checks and
writes labels, which all 2.11BSD disk drivers share, is unchanged. Only
the driver knows where the system's PC partition begins on the drive,
and it adds that offset to every sector number.

A label with a partition that runs past the end of the system's PC
partition is refused, the same as a damaged label. A partition that
overlaps another system's sectors would let a file system be written on
them. The same check applies when `disklabel` gives such a label to the
kernel to use or to write (`DIOCSDINFO`, `DIOCWDINFO`). The drivers'
`ioctl` routine is `pcdkioctl`, which refuses the label with `ENOSPC`
before the label code that all 2.11BSD drivers share (`ioctldisklabel`)
sees it. This check needs the size of the system's PC partition, which
is saved at the drive's first open (`pg_part`).

A drive with no label, or with a refused label, gets a single partition
`a` that covers the system's PC partition. That is enough to read the
drive but not to boot from it: the swap area is partition `b` of the
root drive, and the label must mark it as swap.

Three things to know:

- The type number, 0xB9 (`PCP_2BSD`), is not registered anywhere,
  because there is nobody to register these numbers with. It was picked
  as a number not known to be in use. It has not been checked against
  the lists of type numbers that people maintain.
- A disk that belongs entirely to the system must still leave the
  partition table's area in its first sector empty. Otherwise a boot
  program there could be read as a table. The system's boot block
  leaves it empty.
- There is no device for the whole of a shared disk, so the partition
  table cannot be read or written from inside the system.

## Where the root is

If the boot program loaded a RAM disk image, or named one for the
kernel to load, that image is the root, and the swap area is the second
RAM disk. Otherwise the root is the device that the boot program says
it loaded the kernel from, and the swap area is partition `b` of the
same drive.

`/boot`, which loads the kernel from a hard disk, does say which device
it used. [Booting](boot.md) describes how it decides; the first test is
whether the disk's label marks it as a SCSI disk. The diskette's boot
sector does not say. In that case the root is `diskroot`
(`sys/i286/conf.c`), which is partition `a` of the first IDE drive
unless the kernel file is changed with `tools/kpatch.py`. The value 512
makes it partition `a` of the first SCSI disk. A crash dump also goes to
that swap area, if its driver can write one
([crash dumps](#crash-dumps)).

## The AT disk controller (`sys/i286at/wd.c`)

The PC/AT's disk controller was a WD1003. IDE drives respond at its
ports and accept its commands. The driver is for IDE drives: one
controller at 0x1F0, interrupt request 14, two drives.

- The driver probes for a drive when the drive is first opened. The
  drive must answer the identify command, which reports its size and
  geometry. The ST-506 drives of a real WD1003 cannot, so they are not
  supported.
- Sectors are addressed by number if the drive supports it, and by
  cylinder, head and sector if not.
- A drive that can transfer several sectors per interrupt is set to do
  so, up to 16 (`wdmulti`). A file system block then takes one command
  and one interrupt.
- A transfer is one command, however long it is. The queue is sorted by
  cylinder (`disksort`), with reads before writes.
- A failed transfer is tried four times in all, and then reported. The
  count starts again whenever part of the transfer succeeds.
- Once a second the driver checks the transfer in progress. If the
  drive has finished but its interrupt was lost, the driver carries on
  and reports this once. If the drive has not answered for longer than
  its time limit, 30 seconds (`wdtimeout`), the controller and both
  drives are reset, and the transfer is tried again, as after an error.
  If a drive is not ready after the reset, every transfer fails from
  then on.
- The processor waits at most 10 to 20 ms for a busy drive. The
  transfer then waits for the next check.

Data moves between the controller's port and memory with a single
string instruction, in `pinsw` and `poutsw` (`sys/i286/mch_copy.s`).
These routines take a physical address and point a descriptor reserved
for this purpose at it. So the driver treats a buffer from the buffer
pool, a process's memory during raw I/O, and a segment being swapped all
the same way, and none of them is copied on the way.

## The Adaptec SCSI adapter (`sys/i286at/aha.c`, `sd.c`)

The driver supports the AHA-1540 and 1542, models B, C, CF and CP.
`aha.c` drives the adapter, `sd.c` the disks on it, and `st.c` the tapes
([below](#scsi-tapes-sysi286atstc)).

- The driver probes each of the six I/O addresses the adapter can be set
  to. It reads the adapter's interrupt request and DMA channel from the
  adapter, so nothing about the adapter is configured in the kernel.
- A C, CF or CP whose BIOS is set for disks over 1 GB locks its
  mailboxes against drivers that do not know about that setting. The
  driver unlocks them.
- The adapter is an AT bus master: it moves the data itself, between the
  SCSI bus and any memory whose physical address it is given. The driver
  gives it the address of the buffer, of the process's memory, or of the
  segment being swapped, so nothing is copied. The adapter uses the DMA
  channel only to request the bus.
- The driver scans the SCSI bus when a disk is first opened. Each disk
  it finds, in order of SCSI ID, becomes the next drive: `sd0`, `sd1`,
  up to four. Only logical unit 0 of each target is used, and only disks
  with 512-byte sectors.
- A SCSI disk has no cylinders or heads of its own. Its label gets the
  geometry that the adapter's BIOS invents: 64 heads and 32 sectors per
  track, or 255 and 63 on a disk over 1 GB when the adapter is set for
  that. The label uses this geometry because the partition table and
  whatever boots the machine count in it.
- A disk's speed depends on how data is passed on two buses. The driver
  prints both, as the adapter reports them, when it finds the adapter
  and the disks: one line for the adapter and one for each disk:

  ```
  aha: AHA-1542CF at 0x334 irq 10 dma 5 id 7, bus on 11 off 4 us, 5.0 MB/s
  sd0: 86Box 86B_HD00 3.50, 64 MB, id 0, async
  ```

  `bus on` is how long the adapter holds the AT bus, and `off` is how
  long it then releases it for. The speed after them is the adapter's
  own rate on the AT bus, with two figures if it reads and writes at
  different rates. A disk that negotiated synchronous transfer with the
  adapter shows `sync 5.0 MB/s`, the negotiated rate. The emulator's
  disk shows `async`.
- The adapter holds the AT bus for 11 microseconds at a time and
  releases it for 4, which is its factory setting. Other drivers for the
  adapter set 7 and 5, so that a diskette drive's DMA is not kept
  waiting; the diskette driver has not been run alongside this one.
  Holding the bus longer reads a disk faster: on a real machine,
  2.0 MB/s at 7 and 5, 2.4 at 11 and 4, and 2.8 at 15 and 1, the most
  and the least the adapter allows. But at 15 and 1 the processor has
  the bus only a sixteenth of the time while a transfer lasts, up to 14
  ms for 64K, so interrupts are served that much later, a serial port
  with no FIFO can lose characters, and memory refresh has no room. All
  three settings can be read and changed while the system runs, between
  commands: `sysctl machdep.aha_buson`, `aha_busoff` (in microseconds)
  and `aha_speed` (50, 57, 67, 80 or 100, in tenths of a megabyte per
  second). A speed that the machine's memory cannot keep up with
  corrupts the data that is read and written, including the file
  system's own blocks.
- The disks have one command outstanding at a time, in their own CCB.
  The tapes have another CCB, whose command can be outstanding at the
  same time, because a target disconnects from the bus while it works.
  So a tape rewinding for a minute does not hold up the disks. The
  disks' command covers the transfer at the head of the queue, plus as
  many of the transfers after it as go in the same direction and each
  begin on the disk where the one before ends, up to 16 transfers and
  32K in all. The adapter is given a scatter-gather list of where each
  transfer's data is, and fills or empties those areas in turn, so still
  nothing is copied. A command costs the processor and the disk as much
  for 1K as for 16K, and a file is a series of 1K transfers. The
  transfers in the outstanding command are kept off the queue until the
  command ends, so that `disksort` cannot put another transfer among
  them.
- Transfers can be joined only if they are in the queue together.
  Blocks written to a file are queued together when the disk is slower
  than the program writing them. Blocks read from a file would arrive
  one at a time, each when it was needed. So when a file on this disk is
  read in order, the kernel reads ahead up to 16 blocks that are
  contiguous on the disk. It starts them together eight blocks before
  the reader reaches them, and holds the driver back until all of them
  are in its queue (`breadrun` in `sys/sys/ufs_bio.c`, `bioplug`).
  `ramax` holds the 16. Patched to 1, it leaves the single block of
  read-ahead that there always was. The IDE driver does not join
  transfers, and on an IDE disk a file is read ahead by one block, as
  before: more read-ahead only made the IDE driver's queue longer.
- A failed command is tried four times, unless the target understood it
  and refused it, or the target is not there. If a command for several
  transfers still fails, the driver sends each transfer by itself, so
  that each one succeeds or gets its own error, and prints a message
  saying so.
- Once a second the driver checks the commands that are still
  outstanding. If the adapter says one has finished, its interrupt was
  lost; the driver carries on and reports this once. If a command has
  been outstanding longer than its time limit, 30 seconds for a disk
  command (`ahatimeout`), the adapter and the SCSI bus are reset. Each
  command that was outstanding is then sent again or failed, as its
  driver decides.

## SCSI tapes (`sys/i286at/st.c`)

The tape driver supports any SCSI tape drive on the Adaptec, alongside
the disks (`st(4)`). It asks a drive what it can do, not what model it
is. It uses upstream's tape interface, `mtio.h`: a read or a write is
one record, a file ends at a tape mark, and `ioctl` moves the tape.

- The driver scans the bus when a tape is first opened. Each tape drive
  it finds, in order of SCSI ID, becomes the next drive: `st0`, `st1`,
  up to `NST` (2 in `sys/conf/PC`, at most 4). Only logical unit 0 of
  each target is used. The driver prints what it found, as `sd.c` does:

  ```
  st0: ARCHIVE VIPER 150 21247 2.10, id 2, async
  st1: ARCHIVE Python 04687-XXX 4.CM, id 3, async
  ```

- The device names are upstream's (`MAKEDEV st0`). `rmt0` rewinds when
  it is closed, and `nrmt0`, minor 4, does not. `rmt8` and `nrmt8` are
  the same pair again. On upstream's drives they select the higher of
  two densities, and they are the tape that programs open when not given
  one. Here the drive sets the density: it writes at the density it
  chooses for the tape and reads whatever it finds, and bit 8 of the
  minor number does nothing. There is no block device. Upstream's block
  device was for 1K blocks through the buffer cache, and nothing here
  reads a tape that way.
- A drive whose smallest record is one byte, such as a DAT drive, is set
  to variable-length records (`MODE SELECT`, with a block length of 0).
  A write is one record, and a read takes one record, which must be no
  longer than the length the read asked for.
  Any other drive, such as a QIC drive, has fixed-size blocks: the size
  it is set to, or its smallest size if that setting is not within its
  limits. A read or a write is of whole blocks, as many as it asks for,
  so a write of 10K is twenty blocks. A read or write that is not of
  whole blocks is refused (`EINVAL`).
  Each transfer goes straight to or from the process's memory, as a raw
  disk transfer does.
- A read can stop short in three ways. At a tape mark it returns 0, and
  the next read reads the next file. At the end of the written data it
  also returns 0. At a record shorter than the read, it returns the
  record. A read of a fixed-block tape that reaches a mark after some
  blocks returns those blocks, and the next read returns 0. The drive
  reports in its sense data how much it did not transfer, and the
  driver uses that. A drive that returns a short record with no error,
  as 86Box's drives do, leaves only the adapter's count to go by. A C,
  CF or CP gives that count when the command asks for it (CCB opcode
  3). The driver uses the adapter's count only when there is no sense
  data, because 86Box's adapter leaves 0 in the count when there is.
- 86Box's tape drives differ from real ones in two ways that
  `tests/tape` works around. First, a fixed-block read that reaches a
  mark after some blocks reports that it read the whole length, so the
  test reads whole files. Second, 86Box's HP C5683A reports block limits
  of 512 bytes to 32K, so here it is a drive with 512-byte blocks. The
  test's DAT drive is the Archive Python, which takes variable-length
  records, as a real DAT drive does.
- When a tape that was written is closed, the driver writes one tape
  mark. Upstream's drivers write two, which marks the end of a
  nine-track tape, and then back up over the second. A QIC drive writes
  only at the end of the data on the tape, so a mark there could not be
  written over. The end of the written data reads as an end of file
  anyway, so a tape still ends with two ends of file. Then the tape is
  rewound, unless the minor number says not to, and close waits for the
  rewind. Closing a disk does not wait.
- `open` waits up to a minute for a drive that is loading a tape. It
  prints a message on the terminal of the process that opened the drive
  if there is no tape, or if the tape is write-protected and was opened
  for writing. An error on a read or a write is reported there and in
  the log, with the drive's sense key and code.
- A read or a write may take 15 minutes before the adapter is reset. A
  command that may move the whole tape (a rewind, a skip over files, or
  writing a tape mark) may take 4 hours. Near the end of the tape the
  drive gives an early warning. After that, writes are refused
  (`ENOSPC`, unless `MTIOCIEOT`), which leaves room for the tape mark.
- `mt status` shows `SCSI tape drive` (`MT_ISST`). It also shows whether
  the tape is write-protected (`WRTLCK`), past the early warning
  (`EOM`), or last written (`WRITTEN`). It shows the third byte of the
  last sense data, which has the sense key in the bits below `MARK`,
  `EOM` and `ILI`, with the additional sense code in the bits above
  that byte.
- `lseek` does not move the tape. Upstream's raw tape drivers use the
  offset only as the point the next block is counted from.

On a real machine the driver has run an HP C1533A, a DDS-2 DAT drive, on
a 1542CF. `tar` wrote two archives on one tape, `mt fsf 1` moved over the
first, and `tar` listed the second. `tcopy` found each record still the
10K that `tar` wrote, though it reads 31.5K at a time, so the drive took
variable-length records, as a DAT drive does. `dump` wrote the 34 MB
file system of `/usr/src` to the tape, and `restor x` took two files back
from it, which `cmp` found the same as the originals.

### The tape programs

`mt`, `tcopy`, `ansitape`, `vmsprep` and `vmsbackup` work with any SCSI
tape drive on the Adaptec controller (`st(4)`). The programs use drive
0's devices, under upstream's names: `tar` and `dump` write `/dev/rmt8`,
which rewinds when it is closed, and `mt` and `ansitape` use
`/dev/nrmt8` and `/dev/rmt12`, which do not. `mt` moves a tape over
files and records, rewinds it or ejects it, and reports what the driver
knows about it: `SCSI tape drive`, whether the tape is write-protected
or past the early warning near its end, and the last sense data the
drive sent. `tcopy` copies one tape to another, file for file and record
for record, or, given one tape, reports how its records are laid out.
`ansitape` writes and reads tapes with ANSI labels, as VMS uses them,
and `vmsprep` lists files for it to write. Their records have variable
lengths, which a fixed-block drive such as QIC cannot read. `vmsbackup`
extracts files from a tape made by VMS's `BACKUP`.

`ansitape` writes a label's year as two digits after the character ANSI
uses for the century: `0` for 20xx, and a space for 19xx.

## The diskette controller (`sys/i286at/fl.c`)

The PC/AT's diskette controller is an NEC 765 at 0x3F0, with interrupt
request 6, DMA channel 2 and two drives. The driver offers what
upstream's RX02 driver offers ([rx(4)](../usr/src/man/man4/rx.4),
[fl(4)](../usr/src/man/man4/fl.4)): a diskette has no label of its own
and no partitions. There is one device for each drive, `fl0` and `fl1`,
and the driver detects the format of the diskette in the drive.
Upstream's RX02 driver had a device for each density instead.

| drive | sectors per track | sectors | `disktab` |
|---|---|---|---|
| 3.5 inch, either density | 9 | 1440 (720K) | `fl720` |
| 3.5 inch, high density | 18 | 2880 (1.44 MB) | `fl1440` |
| 5.25 inch, high density | 15 | 2400 (1.2 MB) | `fl1200` |

- When a diskette device is first opened, the driver reads the drive
  types from the clock chip's CMOS memory, where the machine's setup
  program stored them. 360K diskettes are not supported.
- The driver detects the diskette's format at the first read or write
  after the drive was last closed. It reads the header of whichever
  sector passes under the head (the 765's READ ID), trying the data rate
  of each format the drive takes in turn, largest first. A 720K diskette
  read at the 1.44 MB rate has no readable header, so the next rate is
  tried. An unformatted diskette has no readable header at either rate:
  the driver prints `fl0: format unknown`, and the transfer fails.
- `flformat /dev/rfl0` formats a diskette to the largest format the
  drive takes, and `flformat -f 720 /dev/rfl0` formats it as 720K. This
  works as `rxformat` does for an RX02, with the same driver request
  (`FLIOC_FORMAT`, `i286at/flreg.h`), to which `flformat` passes the
  size. `flformat` does not read back what it wrote.
- Asked for a label (`DIOCGDINFO`), the driver makes one for the format
  it found, with one partition covering the whole diskette, so
  `newfs /dev/rfl0` needs no disk type. `tar` and `dump` write to the
  raw device, and `mtools` reads and writes MS-DOS diskettes through
  it: `mdir a:`, `mcopy file b:` ([mtools](../usr/src/local/mtools/README.286)).
- DMA cannot cross a 64K boundary in memory. A transfer is split at the
  boundary, and a sector that straddles one goes through a 512-byte
  kernel buffer that does not cross one.
- A transfer is tried five times, and the head is sent back to cylinder
  0 before every second try. If an interrupt has not come within three
  seconds, it will not come, as happens when there is no diskette: the
  controller is reset and the transfer fails (`fl0: not ready`). The
  motor is stopped three seconds after the last transfer.
- The driver does not notice a diskette that is changed while its file
  system is mounted, or while the drive is otherwise open.

A diskette that holds a file system with `/boot` and a kernel, and has
the boot block `/mdec/fluboot` in its first sector, can boot the system
([booting](boot.md#from-a-diskette-with-a-file-system)). The root
file system is then on a hard disk: a diskette has no room for a root and a
swap area, as upstream's documentation says of its own diskettes.

On a real machine the system has formatted 1.44 MB and 720K diskettes,
made file systems on them and copied files to them. It has also booted
from the 1.44 MB diskette with the `/boot` and kernel that were copied
to it. `tools/fsck.py` then found nothing wrong with the diskettes. A
1.2 MB diskette has been made in the emulator only.

## Crash dumps

After a panic the kernel syncs the disks, writes its memory to the swap
area and restarts the machine, as upstream's kernel does (`dumpsys`,
`sys/i286/machdep.c`). `reboot -d` does the same without a panic. At the
next boot `/etc/rc` runs `savecore` to save the dump
([crash dumps](debugging.md#crash-dumps)).

- The dump starts 512 sectors into the swap area (`dumplo`,
  `sys/i286/conf.c`), so that processes swapped out as the system
  restarts do not overwrite it before `savecore` has saved it. Upstream
  sets the dump device in the kernel configuration (`DUMPDEV`). This
  kernel finds its disks as it starts, and uses the swap area of the disk
  it booted from, if that disk's driver can write a dump. The driver's
  `d_dump` entry in `bdevsw` says whether it can
  (`sys/sys/init_main.c`). The RAM disk driver cannot, so the system on
  the [install diskette](install.md#over-the-network) takes no dump.
- The dump holds memory from address 0 to the end, including the hole
  from 640K to 1M, so that a byte's offset in the dump is its address.
  That is 4,587,520 bytes on the emulator's 4 MB machine. Whatever does
  not fit in the swap area is left out; the kernel is in the first 640K.
- Before dumping, the kernel writes a header (`struct dumphdr`,
  `machine/seg.h`) into the first bytes of memory, which hold the
  real-mode interrupt vectors that the kernel does not use. The PDP-11
  kernel likewise puts its registers in low memory for a dump. The
  header holds:
  - the address of the global descriptor table, through which `savecore`
    and `adb` find the kernel's segments;
  - how much memory was dumped;
  - the registers at the point where the dump was taken, from which
    `adb`'s `$c` starts.
- The driver writes the dump 32K at a time, driven by the processor,
  with interrupts off and the controller in whatever state the panic
  left it. `wd` first resets the controller, sets the drive's geometry
  again, and transfers each sector when the drive asks for it. `sd`
  resets the adapter and the SCSI bus, which clears any command that was
  outstanding. It then sends each 32K piece as one command and waits for
  it (`ahapoll`). The disk refuses the first command after the reset, and
  each command is tried four times.
- The disks' interrupts must be able to come in while the buffers are
  written after a panic. An exception in the kernel arrives with
  interrupts off. `boot` turns them on, and `tsleep` lowers the priority
  level so they can come in ([interrupts and their
  priority](processes.md#interrupts-and-their-priority)).

## Quotas

How to set quotas up is in [configuring](configuring.md#disk-quotas).

The kernel keeps the quota tables in far data (`param.c`), linked by
far pointers. As on the PDP-11, sizes are in bytes, and each inode's
quota is in `ix_dquot` beside the inode table rather than in it. `QUOTA`
in `conf/PC` is on as shipped. A kernel without it fails the quota calls
with EINVAL, as upstream's does, and `login` checks for that.

The `quota` call passes kilobytes both ways, but the kernel and the
quota file count bytes. So when `edquota` sets the usage back, whatever
is over a whole kilobyte is lost until `quotacheck` next counts, as on
the PDP-11.

## Tools

`tools/mkdisk.py` makes a disk image. It sets the geometry, writes a
partition table or none, and writes a label. It fills partitions from
file system images, or leaves them for `newfs` to make a file system on,
and writes the sectors that boot the disk.
`tools/fsck.py` checks a file system in an image, or in a partition of a
disk image, without changing it. It can also print a file from the file
system or list its contents. The tests use it to see what the kernel
left on a disk.
On the running system, a bootable disk is made the way upstream makes
one, with `disklabel`, `newfs`, `dump`, `restor` and `tar`
([installing](install.md#copying-to-a-second-disk)).

## Tested, and not

`tests/kernel` runs the kernel on a hard disk five times. Three of the
runs boot from the disk with no diskette in the machine. The 2.6 GB
disks have the system beyond the part of the disk that any BIOS can
read, so those runs load the kernel from a diskette.

| | disk | system's PC partition | | kernel loaded from |
|---|---|---|---|---|
| IDE | 20 MB | starts at the second track, set by a partition table | sectors addressed by cylinder, head and sector, 16 per interrupt | the disk; `/boot` uses its default |
| IDE | 17 MB | the whole disk | sectors addressed by number, one per interrupt | the disk; `/boot` is given a name that is not a file, then `wd(0,0)sys/unix` |
| IDE | 2.6 GB | starts at sector 5,000,000 | sectors addressed by number, 16 per interrupt; `wdtest` ignores one interrupt and never gives one command, with the time limit set to 5 seconds | a diskette |
| SCSI | 20 MB, ID 0 | starts at the second track | adapter at 0x330, interrupt request 11, DMA channel 5 | the disk, through the adapter's BIOS; `/boot` uses its default |
| SCSI | 2.6 GB, ID 5 | starts at sector 5,000,000 | adapter at 0x334, interrupt request 10, DMA channel 6, adapter BIOS off; `ahatest` ignores one interrupt, never sends one command, and fails one command for several transfers, with the time limit set to 5 seconds | a diskette, with `diskroot` changed |

In each run the test program:

- reads the label;
- writes and reads 20K directly to a partition, from an odd address in
  its memory;
- reads the same data through the buffer pool;
- reads and writes across the end of the partition;
- writes, reads and removes files of 300K.

It runs 24 processes, which do not all fit in memory, and they are
swapped to the disk. After the kernel has halted, `fsck.py` must find nothing
wrong with the file system and must find the last file the test wrote.
On the last boot the driver must also have reported that an interrupt
was lost and that a command timed out. The driver's first command for
several transfers is made to fail each time it is tried, and the driver
must have reported that it then tried the transfers one at a time. The
disk boots use 64 buffers, as on a machine with 1 MB, except the first
SCSI boot, which has 128 so that some buffers hold file data
(docs/performance.md). That boot also makes the driver see each
command's end only at the next clock tick (`ahatest`), which acts as a
slow disk. The emulator's own disk answers before a second transfer can
be queued. Without `ahatest`, no write is ever joined to another, and
nothing arrives while a command for several transfers is outstanding.

The emulated machine's BIOS, as the tests set it up, does not boot from
a drive on an IDE controller. So for the IDE boots the emulator also
gets the XTIDE Universal BIOS, alongside the controller. The kernel's
driver does not use the XTIDE BIOS.

The emulator's adapter is a 1542CF, and so is the adapter the system
has booted from on a real machine. On the real machine, the transfer
mode that the driver reported for a disk (synchronous at 200 ns per
byte, with an offset of 8 bytes) matched what the disk's own log said.
The emulator's 1542CP responds only after something has configured it
through Plug and Play. The machine's BIOS does not do that, and neither
does this kernel. According to its installation guide, a real CP in
such a machine uses the settings on its switches, and it takes the same
commands as a CF. No real CP has been tried.

`tests/disk/run.sh` has the system make [another
disk](install.md#copying-to-a-second-disk), on a blank second drive with
no label. `tools/fsck.py` must find nothing wrong with the new disk's
two file systems, and lists each one (`-l`). The root must have what the
system's own root has, name for name: each file's contents, mode and
owner, and each other name, link and device, except what a running
system writes. The sources must be what `/usr/src` has. Then the machine
boots from that disk alone, and must come up and build `/boot` and the
boot block from its sources, identical to the ones it booted from. Last,
the machine boots from the first disk with both disks attached, and the
second disk's system is booted from `/boot`'s prompt with `wd(1)`
([another system's disk](boot.md#another-systems-disk)). Only the second
disk then has the kernel that is loaded, and that kernel comes up on the
first disk's root.

`tests/floppy/run.sh` has the system format a 1.44 MB diskette that
was never formatted, in the second drive, and make it a
[boot diskette](boot.md#from-a-diskette-with-a-file-system).
`tools/fsck.py` must find
nothing wrong with it. It must hold `/boot` and `/unix` identical to
the root's, begin with the boot block, and have no sector left as it
was. The machine then boots from it, with a hard disk that the BIOS
finds nothing to boot on, and from there makes a 1.2 MB boot diskette
the same way in a 5.25 inch drive. Booted from that diskette, it
formats a 720K diskette, writes the kernel and the boot programs to it
with `tar`, reads them back unchanged, and makes a file system on it.

`tests/install/run.sh` has the system make the install diskette, and
dump its root to a second disk as it would to a tape. A machine with
that diskette and a blank disk is then booted. It must come up on the
miniroot, and there label the disk, make the file system, restore the
dump, check it and write the boot block. The disk must have nothing
wrong with it and must hold what the system's root has, compared as
`tests/disk` compares a root, and the machine must boot from that disk
alone.

`tests/programs` gives the system a second disk, labels it with
`disklabel`, and checks `newfs`, `mount`, `badsect`, `icheck`, `ncheck`,
`dcheck`, `clri`, `quot`, `fsck` and `fstat` on it. `tools/fsck.py` then
checks its file systems from the build machine.

`tests/programs` makes a file system with an indirect block, a hole,
links, a device and another user's file. It checks that `dump`, `rdump`,
`restor` and `dumpdir` copy it, in full and level by level, inode for
inode. It also checks `nodump`, `chflags uchg`, `gcore` against the
kernel's own core, and `la`. At the terminal it runs a command in
`window`.

`tests/tape` has the system read a tape the harness wrote, write tapes with
`tar`, `dump` and `ansitape` on a QIC drive and a DAT drive in 86Box, and
read them back and move over them with `mt` ([building and
testing](../tests/README.md#what-each-suite-checks)).

Not done, or not tested:

- No test makes a transfer fail with an error, so the retries after an
  error and the error reports have not run. The retry after a reset has
  run, on IDE and on SCSI.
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
- `disklabel -B` installs the boot block, and `/boot` is a file, but
  only `tools/mkdisk.py` writes the first sector of a shared disk, with
  its partition table and `mbr.s`. `tests/disk` and `tests/install`
  boot from a disk after `disklabel -B`.
- The kernel mounts only a partition that the label marks as a 2.11BSD
  file system. `disklabel` changes the label ([its
  notes](../usr/src/bin/disklabel/README.286)). `tests/programs` has
  `disklabel` mark a partition as a 2.11BSD file system, and checks that
  `disklabel` is refused a partition that runs past the system's PC
  partition. These checks have run on an IDE disk only.
- Most of this has run in the emulator only. The system has also booted
  on a real machine from a SCSI disk, and from a diskette it made on
  that machine.
