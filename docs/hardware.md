# Hardware

This page lists the cards, drives and machines that the system supports,
and says which of them people have used in a real machine. If yours is
missing or its status is out of date, please [report hardware that
works](../../../issues/new?template=hardware.yml).

Each part has one of these statuses:

- **Works** means that someone has used the part in a real machine.
- **Emulator only** means that the part passes the project's tests in
  86Box, a PC emulator, but that nobody has reported using a real one.
- **Not tried** means that the system has a driver for the part, but that
  the tests don't cover it and nobody has reported using one.

The driver's name is also the name of its manual page. For example,
`man 4 wd` describes the `wd` driver, with the ports and interrupts it
looks for.

## Disk controllers

| Part | Driver | Status |
|---|---|---|
| AT disk controller with an IDE disk or a CompactFlash card | `wd` | Works |
| AT disk controller with an MFM disk (WD1003) | `wd` | Emulator only |
| AT disk controller with an RLL disk (WD1006) | `wd` | Not tried |
| XT-IDE | `wd` | Works |
| XT-CF | `wd` | Emulator only |
| Lo-tech 8-bit IDE adapter | `wd` | Emulator only |
| McIDE, an IDE controller for Micro Channel | `wd` | Emulator only |
| Adaptec AHA-1542CF | `aha` | Works |
| Adaptec AHA-1542CP | `aha` | Works |
| Adaptec AHA-1540B, 1540C, 1542B and 1542C | `aha` | Not tried |
| Adaptec AHA-1640, for Micro Channel | `aha` | Emulator only |

ZuluSCSI, which imitates SCSI disks and keeps the data on a memory card,
works with the Adaptec cards. BlueSCSI does the same job, and has not been
tried.

## Network cards

| Part | Driver | Status | Notes |
|---|---|---|---|
| Novell NE1000 and NE2000 | `ne` | Emulator only | |
| A generic NE2000 clone with Plug and Play | `ne` | Works | |
| D-Link DE-220PT | `ne` | Works | with Plug and Play turned off |
| PicoMEM's NE2000 | `ne` | Works | |
| 3Com 3C509 and 3C509B | `ep` | Works | |
| 3Com 3C529, for Micro Channel | `ep` | Emulator only | |
| 3Com 3C503, 8-bit | `ec` | Emulator only | |
| 3Com 3C503, 16-bit | `ec` | Not tried | |

Some PS/2s, such as the Model 50, have Micro Channel slots, which take
only cards made for Micro Channel. The three such cards in the tables
above have been tested in 86Box's Model 50, and nobody has reported using
the system on a real Micro Channel machine. The cards have no jumpers, so
set them up with the machine's Reference Diskette before you start the
system.

## Video cards

| Part | Driver | Status |
|---|---|---|
| VGA | `cons` | Works |
| EGA | `cons` | Works |
| CGA | `cons` | Works |
| Hercules | `cons` | Emulator only |
| MDA | `cons` | Emulator only |

## Diskette and tape drives

| Part | Driver | Status |
|---|---|---|
| 3.5 inch drive, 1.44 MB and 720K diskettes | `fl` | Works |
| 5.25 inch drive, 360K | `fl` | Works |
| 5.25 inch drive, 1.2 MB | `fl` | Emulator only |
| Gotek, which keeps diskette images on a USB stick | `fl` | Works |
| SCSI DAT tape drive (HP C1533A) | `st` | Works |
| SCSI QIC tape drive | `st` | Emulator only |

## Other parts

| Part | Driver | Status |
|---|---|---|
| 287 math coprocessor | `npx` | Works |
| No 287, so the kernel does its work | `npx` | Works |
| PS/2 mouse | `psm` | Works |
| Serial mouse | `com` | Works |
| Terminal on a serial port | `com` | Works |
| Printer on a parallel port | `lp` | Emulator only |

## Machines

These are the real machines that the system has run on. The last column
is the newest release that is known to have run on the machine.

| Machine | Processor | Memory | Used with | Release |
|---|---|---|---|---|
| IBM PS/2 Model 30-286 | 286 with a 287 | 16 MB | AHA-1542CF and 1542CP with ZuluSCSI, XT-IDE, PicoMEM, DE-220PT, 3C509B, DAT tape drive, Gotek, 360K drive, both kinds of mouse, a serial terminal | 1.0-rc6 |
| Compaq 286/12 | 286 with a 287 | 4 MB | 20 GB Maxtor IDE disk, VGA, NE2000 clone | 1.4 |
| ALR PowerFlex 386SX | 386SX, 25 MHz, no 287 | 4 MB | 40 MB IDE disk, 3C509 | 1.0-rc5 |
| 486SLC on an M396F motherboard | 486SLC | | AHA-1542CP with ZuluSCSI, VGA, EGA, CGA | a test build just before 1.0-rc3 |
| 486DX2 with an AMI BIOS | 486DX2, 66 MHz | 64 MB | CompactFlash card on IDE, 3C509, Gotek | 0.9 ([report](../../../issues/50)) |

The system uses at most 16 MB of memory, which is all that a 286 can
address. Release 0.9 started on the 486DX2 only after some of its memory
was taken out, and release 0.10 fixed that.

## Adding a report

When a report comes in, add the machine to the table above with a link to
the report, and set the status of each part it used. If a part didn't
work, give it the status **Doesn't work** and link to the report there
too. Name a machine by its make and model, and never by its owner.
