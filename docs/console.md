# The console and the terminals

For anyone changing the console, keyboard, serial or printer drivers:
what each does, and why. Setting up terminals is in
[configuring](configuring.md#terminals). What the screens, the keyboard
and the printer port do for a user is in their manual pages,
[cons(4)](../usr/src/man/man4/cons.4) and
[lp(4)](../usr/src/man/man4/lp.4).

| device | major, minor | what |
|--------|--------------|------|
| `/dev/console` | 0, 0 | the first screen |
| `/dev/ttyv1` to `ttyv3` | 0, 1 to 3 | the other three screens |
| `/dev/tty00`, `tty01` | 10, 0 and 1 | COM1 and COM2 |
| `/dev/lp0` | 12, 0 | the first parallel port, for a printer ([below](#the-parallel-port)) |

The screens are minor devices of the console driver, as on the PDP-11
the console driver also handles the extra DL-11s (`ttyl1` to `ttyl7` in
upstream's `MAKEDEV`).

The kernel prints its messages on the first screen and on COM1 without
using interrupts, so that they get out whatever state the kernel is in.
A panic switches the display to the first screen.

On a machine with no display, the kernel finds no display memory and
there are no screens: opening one fails with `ENXIO`. Such a machine is
used through a serial port, made the console by making `/dev/console`
that port's device node. `tests/kernel` and `tests/libc` make theirs
COM1 this way, because the harness reads what a system writes there.

## The screens

`usr/src/sys/i286/cons.c`. The display is an EGA or a VGA, colour or
monochrome, which the BIOS leaves in its 80 by 25 text mode. The kernel
does not change the mode. Before it leaves real mode, its start code
(`mch_start.s`) asks the BIOS two things: the CRT controller's port,
which says whether the display is monochrome, and whether the display
is a VGA. After that the kernel never calls the BIOS.

Most of an EGA's registers can only be written. Reading one gives
nonsense, and writing that back scrambles the display. So the kernel
reads registers back only on a VGA. The two the screens need, the CRT
controller's start address and cursor location, can be read on both.

The text memory, 32K at B8000 (B0000 for monochrome), has room for
eight screens of 4,000 bytes, and each terminal gets one. Choosing
which screen is shown takes one write to the CRT controller's start
address. Nothing is copied, and a screen keeps what is on it while
another is shown. One of the kernel's segment descriptors covers all of
the screens. The first screen keeps what the BIOS and the boot programs
wrote, and the kernel continues below that text. The other screens
start clear.

A screen draws text as soon as it is written. The start routine, which
the tty layer calls when there is output, empties the output queue into
the terminal emulator 64 characters at a time, at the priority level it
was called at. When a process is writing, that is the process's own
level, so no interrupt waits for the drawing. When the call comes from
an interrupt, as it does when typed characters are echoed, the call is
short. While one call is drawing, `TS_BUSY` keeps out a second call for
the same screen. The text the second call would have drawn is in the
queue, and the first call draws it.

The hardware cursor follows the cursor of the screen being shown. A
hidden cursor is moved below the last row, into the part of the
screen's memory that is not shown. That works on an EGA as well as a
VGA. The bell is the speaker, driven by channel 2 of the timer, for an
eighth of a second.

The display goes off after `machdep.screen_off` seconds with no key
pressed or released; cons(4) says what turns it on. On a VGA the
picture and the sync go off, so a monitor that knows VESA power saving
sleeps. On an EGA only the picture goes off, through the attribute
controller, because the registers that hold the other bits cannot be
read. The kernel counts the seconds itself, apart from the time of day,
so setting the clock does not turn the display off. 4.3BSD and 4.4BSD
had nothing like this; the timer is in the kernel, as in FreeBSD's
syscons and OpenBSD's wscons, because a daemon could not see Shift
alone and would poll from a process of its own.

## The terminal

[`usr/src/sys/i286at/vt.c`](../usr/src/sys/i286at/vt.c) draws on a
screen what a DEC VT102 would, with the few features of later terminals
that programs written for PC consoles expect; its opening comment lists
them. It is written from DEC's manuals, with Linux's console as the
checklist of what a PC console must get right. It touches no hardware,
so `tests/vt` runs it on the machine the system is built on.

What it does where the VT102 leaves a choice is in cons(4), with the
reason for each.

The terminal's capabilities are the termcap entry `pccons`, also
called `vt102-25`, in
[`termcap.local`](../usr/src/share/termcap/termcap.local), whose
comment describes it. Upstream's `reorder` script moves the entry to
the front of the file, where `tgetent`, which reads from the beginning,
finds it first.

## The keyboard

[`usr/src/sys/i286at/kbd.c`](../usr/src/sys/i286at/kbd.c) sends what
a VT102's keyboard would, in the modes that the program on the screen
being shown has set. Its opening comment says what the keys a VT102
lacks send, and cons(4) lists every key.

Whether Backspace erases depends on the terminal modes. 2.11BSD's
terminal driver, `getty`, `login`, `stty` and `tset` come from 4.3BSD,
and as in 4.3BSD the system sets nothing up for a CRT. The kernel's
erase character is DEL, and `login` sets every line's erase character
back to DEL, with none of the CRT modes, whatever `getty` set. A user's
`.profile` or `.login` does the rest ([configuring](configuring.md#terminals)).
Root's, and those `adduser` gives, set `erase ^H` only where `TERM` is
`pccons`, where upstream's set it on every terminal: a terminal
emulator that logs in with `telnet` sends DEL for Backspace, as a
VT100's DELETE key does.

## The serial ports

`usr/src/sys/i286at/com.c` drives COM1 at 3F8 with interrupt request 4,
and COM2 at 2F8 with 3. A port is taken to be present if its line
control register keeps what is written to it. Speeds are set with
`stty`, from 50 to 9600, with 19200 and 38400 as `exta` and `extb`. A
port always sends eight bits with no parity. The tty layer generates
parity in software when asked for it, as before. The port's lines are
not watched: an open port is assumed to have a terminal on it. Closing
a port with `hupcl` set drops DTR. The driver moves one character at a
time; it does not use a 16550's FIFO. Its comments say why it writes a
speed's divisor only when the speed changes.

## The parallel port

[`usr/src/sys/i286at/lp.c`](../usr/src/sys/i286at/lp.c) is upstream's
LP-11 driver, changed to drive a PC printer port; its opening comment
says how it finds the ports and the PC's handshake. It provides
`/dev/lp0` to `lp2`, as many as `NLP` in `sys/conf/PC` (1), with minor
numbers 8 apart as upstream's are. Everything upstream's driver does to
the text it still does. Opening a printer that is off line, out of
paper or in error fails with `EIO`, and `lpd` waits and tries again.
The driver claims its interrupt when the port is first opened, so if a
network card already has that interrupt, opening the port fails with
`EBUSY`.

It fixes three bugs in upstream's:

- It sent a NUL as its first character.
- Once the port was closed, the clock stopped checking, so a character
  taken from the queue but not yet sent waited for the next open.
- `MAKEDEV` made `lp1` minor 1, which the driver takes to be `lp0` in
  capitals-only mode. It now makes it minor 8.

## Tests

`tests/vt`, `tests/system` and `tests/lp` test these ([what each suite
checks](../tests/README.md#what-each-suite-checks)). The test printer is
never busy, so the driver's waiting for a busy printer, or for one that
is off line, is not tested.

## Not done

- What the screens and the keyboard lack is in cons(4), under BUGS.
- Modem control on the serial ports, and a 16550's FIFO.
- The screens, the keyboard and the display going off have run on a
  real machine, but no test can hear the bell, and no printer has been
  on a real parallel port.
- The driver finds the parallel port's interrupt from the port's
  address alone. A port that uses a different interrupt prints one
  character each time the clock checks.
