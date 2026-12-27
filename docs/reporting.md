# Reporting a problem

This page explains how to report a problem, and how to tell the project
about a machine the system works on. Both kinds of report help. PCs of
the 286's time differ from each other in ways that an emulator doesn't
show, so a fix for a real machine usually starts with someone's report.

To make a report, fill in one of these forms on GitHub. You need a
GitHub account, which is free.

- [Report a problem](../../../issues/new?template=problem.yml)
- [Report hardware that works](../../../issues/new?template=hardware.yml)

2.11BSD has its own command for this, `sendbug`, which sends a report by
mail. Use the form instead, because the system can't send mail to other
machines until you [set that up](configuring.md#mail), and a report from
`sendbug` would never arrive.

## What to include

The forms ask for these things:

- The machine's make and model, its processor, and how much memory it
  has. If the machine has no make, give the name on the motherboard. The
  system can tell a 286 from a 386 or a 486, but it doesn't know the
  processor's maker or speed, so only you can say.
- The disk controller and the disk, the network card, the video card,
  and any other card in the machine. Name the cards the system doesn't
  use too, because one card can get in another's way.
- The release you installed, such as `v1.0`. It is in the name of the
  file you downloaded.
- What you typed, what happened, and what you expected to happen. Copy
  commands and error messages exactly as they are on the screen.
- What the system printed as it started. This is often the most useful
  part, because it lists the memory, disks and cards that the system
  found. The next section explains how to get it.

## Collecting the details

If the machine starts and you can log in, log in as `root` and type
these four commands:

```sh
uname -a > report.txt
sysctl hw.model >> report.txt
dmesg >> report.txt
pkg info >> report.txt
```

They put the details in a file called `report.txt`. The first command
adds the system's name and the day its kernel was built, the second adds
the kind of processor, the third adds what the kernel printed as it
started, and the fourth adds the packages installed and their versions. To read the file, type `more report.txt`,
and press the space bar for each new page.

`dmesg` shows only the kernel's latest messages. If the machine has
restarted since the problem, or has been running so long that the
start-up messages are gone, look in `/usr/adm/messages`. That file keeps
the messages from each start, with the date and time. This command adds
its last 100 lines to the report:

```sh
tail -100 /usr/adm/messages >> report.txt
```

For a problem with the network, also add the network card's address and
error counts, and the routes:

```sh
netstat -in >> report.txt
netstat -rn >> report.txt
```

For a problem with a disk, also add its partitions, and the space on each
file system. Type `sd0` instead of `wd0` for a SCSI disk:

```sh
disklabel wd0 >> report.txt
df >> report.txt
```

## Copying the details to another computer

Everyone can read a report on GitHub. Before you send `report.txt`, take
out anything you don't want to share, such as the machine's name.

### Over the network

This works from any computer on the same network that has a `telnet`
program. On Windows, PuTTY is one.

1. On the 286, type `netstat -in`. The machine's address is under
   `Address`, in the line of its network card (`ne0`, `ep0` or `ec0`).
2. On the other computer, run `telnet` with that address, such as
   `telnet 192.168.1.50`. For the release's machine in 86Box, or for
   QEMU started as [Installing](install.md#in-qemu) says, run
   `telnet localhost 2323` on the computer that runs the emulator.
3. Log in as `root` and type `cat report.txt`.
4. Select the text in the `telnet` window, copy it, and paste it into the
   form, under "What the system printed as it started".

### On a diskette

Use a diskette formatted by MS-DOS or Windows. Put it in drive A and
type:

```sh
mcopy report.txt a:report.txt
```

Then put the diskette in the other computer, and attach `report.txt` to
the form. If the system says that `mcopy` is not found, add it with
`pkg install mtools`.

### Over a serial cable

1. Connect COM1 on the 286 to the other computer with a null modem
   cable. A computer with no serial port needs a USB serial adapter.
2. On the other computer, start a terminal program, such as PuTTY, and
   set it to 9600 baud, 8 data bits, no parity and 1 stop bit.
3. Press Enter. When `login:` appears, log in as `root` and type
   `cat report.txt`.
4. Copy the text from the terminal program, and paste it into the form in
   the same place.

### With a photo

If you can't copy the text, photograph the screen and attach the photos
to the form. `dmesg | more` shows the start-up messages a page at a time,
and the space bar shows the next page.

## If the machine doesn't start

1. When the machine stops, take a photo of the whole screen. The last
   line matters most, because it shows how far the system got.

   If the screen says `panic`, the machine restarts by itself after 15
   seconds. Press a key when it says `press a key to stop`, and take the
   photo then. The system doesn't keep the message, so the photo is the
   only copy.
2. In the report, say what you saw last. The machine first shows its
   BIOS's messages, then `Boot from` and a `:` prompt, then a line that
   begins `2.11 BSD UNIX for the 286`, then the hardware it finds, and
   last `login:`.
3. [Test the memory](install.md#testing-the-memory), if the machine gets
   as far as the `:` prompt, and say in the report whether `memtest`
   found errors. Bad memory is common in old machines, and can look like
   a fault in the system.

If the machine stopped starting after `pkg upgrade`, you can usually
start it with [the old kernel](pkg.md#updating-the-system). Then collect
the details as above, and say in the report which kernel works.

If the trouble is with installing, photograph the screen when the `#`
prompt appears, before you type `install`, and again when the error
appears. The install diskette has no `dmesg`, and nothing that scrolls
off the screen can be brought back.

You can also get the text over a serial cable, connected as
[above](#over-a-serial-cable). The boot program, the kernel and `memtest`
send their messages to COM1 as well as to the screen. If you start the
terminal program before you switch the 286 on, it receives them all, even
if the machine never reaches `login:`.

If the same panic keeps coming back, you can have the system
[keep a crash dump](configuring.md#crash-dumps), which is a copy of the
machine's memory. Say in the report that you have one, but don't attach
it. It can hold passwords and parts of private files.

## Reporting hardware that works

If the system runs on your real machine, please
[say so](../../../issues/new?template=hardware.yml), even if you had no
trouble at all. The reports go into [the list of
hardware](hardware.md), which tells other people which machines and cards
to try. The form asks for the same details as a problem report, and which
parts of the machine you have used.
