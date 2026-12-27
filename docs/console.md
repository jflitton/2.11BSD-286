# The console and the terminals

This page explains what the console, keyboard, mouse, serial and printer
drivers do, and why, for anyone changing one of them. To set up a
terminal, see [configuring](configuring.md#terminals). What the screens,
the keyboard, the mouse and the ports do for a user is in their
manual pages, [cons(4)](../usr/src/man/man4/cons.4),
[com(4)](../usr/src/man/man4/com.4),
[psm(4)](../usr/src/man/man4/psm.4),
[moused(8)](../usr/src/usr.sbin/moused/moused.8) and
[lp(4)](../usr/src/man/man4/lp.4).

These are the devices:

| device | major, minor | what |
|--------|--------------|------|
| `/dev/console` | 0, 0 | the first screen |
| `/dev/ttyv1` to `ttyv3` | 0, 1 to 3 | the other three screens |
| `/dev/tty00`, `tty01` | 10, 0 and 1 | COM1 and COM2 |
| `/dev/lp0` | 12, 0 | the first parallel port, for a printer ([below](#the-parallel-port)) |
| `/dev/consolectl` | 0, 127 | the mouse's ioctls ([below](#the-mouse)) |
| `/dev/psm0` | 14, 0 | the PS/2 mouse ([below](#the-mouse)) |

The screens are minor devices of the console driver. The PDP-11's
console driver works the same way, and also handles the extra DL-11
serial lines (`ttyl1` to `ttyl7` in upstream's `MAKEDEV`).

The kernel prints its messages on the first screen and on COM1 without
using interrupts, so that they get out whatever state the kernel is in.
A panic switches the display to the first screen. The kernel then waits
15 seconds before it restarts the machine, so that someone can read the
message. Pressing a key stops the wait, and pressing another restarts
the machine.

### The console on a serial port

The kernel chooses what `/dev/console` is when it starts, as 4.4BSD's
does (`cninit`). It is the first screen if the machine has a display
adapter, whether or not a monitor is connected, which the kernel cannot
tell. On a machine with no adapter, the kernel finds no display memory
and there are no screens, so opening one fails with `ENXIO`.
`/dev/console` is then COM1. It is COM1 on a machine with an adapter too
if `-h` was typed at `/boot`'s prompt ([boot](boot.md#from-a-hard-disk)).
The option's letter is FreeBSD's. `sysctl machdep.console_device` says
which device was chosen.

When the console is COM1, `cons.c` passes each call for `/dev/console` on
to COM1's driver, so `/dev/console` and `/dev/tty00` are one terminal.
The kernel calls a driver's close routine when nothing has a device open
any more, and it compares device numbers to find that out. So `comclose`
asks whether the terminal is still open as the other device (`cnshared`),
and if so leaves it alone.

`/etc/ttys` has a login on `console` and one on `tty00`. If both read
from COM1, neither would get a whole line. So `init` leaves `console` out
when the console's port has a line of its own that is on. The login is
then `tty00`'s, with the terminal type `vt100`, where `console` has
`pccons`. FreeBSD does the same: a login on a serial console is on the
port's own line.

`/dev/console` can also be made COM1's own device node, which lasts from
one start to the next. `init` compares the devices, so there is one
login then too. `tests/kernel` and `tests/libc` make COM1 their console
this way, because the test harness reads what a system writes to COM1.

## The screens

The console driver is `usr/src/sys/i286/cons.c`. The display adapter is
an MDA, a Hercules card, a CGA, an EGA or a VGA, which the BIOS leaves
in its 80 by 25 text mode. The kernel does not change the mode. Before
the kernel leaves real mode, its start code (`mch_start.s`) asks the
BIOS for the CRT controller's port, which says whether the display is
monochrome. It also asks whether the adapter is a VGA, an EGA or
neither, with the two BIOS calls that Linux uses (`video.S`). After that
the kernel never calls the BIOS.

Most of an EGA's registers can only be written. Reading one gives
nonsense, and writing that back scrambles the display. So the kernel
reads registers back only on a VGA. The cursor location, which the
kernel reads once to find where the BIOS left the cursor, can be read on
every adapter. The start address cannot be read on the oldest adapters,
and the kernel only writes it.

An EGA or a VGA has 32K of text memory at B8000 (B0000 for monochrome),
and a CGA has 16K. That is room for the four screens in the table above,
each in a page of 4K. Choosing which screen is shown takes one write to
the CRT controller's start address. Nothing is copied, and a screen
keeps what is on it while another is shown. One of the kernel's segment
descriptors covers all of the screens. The first screen keeps what the
BIOS and the boot programs wrote, and the kernel continues below that
text. The other screens start clear.

An MDA has 4K, which is room for one screen, and the same 4K answers at
every page's address. So when the kernel starts, it writes to each
page's last cell and sees whether the pages below keep what they had.
Linux's `mdacon` tells 4K of memory from 8K the same way. The kernel
does not ask whether the adapter is an MDA or a Hercules card: what the
memory does decides. 86Box's Hercules card starts with 4K, like an MDA.

On an adapter without four pages, the screen shown is in the adapter's
memory, and each other screen is in a page of ordinary memory. The
kernel takes 16K for those pages when it starts. Showing another screen
copies the screen shown to its page and the other screen from its page
to the adapter, 4,000 bytes each way. Linux, FreeBSD's syscons and pcvt,
and NetBSD's `vga` keep every screen in ordinary memory and copy on
every adapter. This driver copies only where it has to, because a copy
has to wait. The keyboard interrupt that asks for another screen can
come while a process is drawing, and the drawing has already worked out
where its cells are. So on these adapters a switch waits while either
of the two screens is being drawn, and is made when that drawing ends
(`cnswitch`, `cnlater`). With pages in the adapter's memory nothing
moves, and a switch never waits.

A screen draws text as soon as it is written. When there is output, the
tty layer calls the driver's start routine, which empties the output
queue into the terminal emulator 64 characters at a time. The start
routine runs at the priority level it was called at. When a process is
writing, that is the process's own level, so no interrupt waits for the
drawing. When the call comes from an interrupt, as it does when typed
characters are echoed, the call is short. While one call is drawing,
`TS_BUSY` keeps out a second call for the same screen. The text the
second call would have drawn is in the queue, and the first call draws
it.

The hardware cursor follows the cursor of the screen being shown. A
hidden cursor is moved below the last row, into the part of the
screen's memory that is not shown. That works on an EGA as well as a
VGA. The bell is the speaker, driven by channel 2 of the timer, for an
eighth of a second.

The display goes off after `machdep.screen_off` seconds with no key
pressed or released and no move of the mouse. cons(4) says what turns
the display on again. On a VGA the picture and the sync go off, so a
monitor that supports VESA power saving goes to sleep. On an EGA only
the picture goes off, through the attribute controller, because the
registers that hold the other bits cannot be read. On an MDA, a Hercules
card or a CGA the picture goes off through the adapter's mode register.
That register cannot be read either, so the kernel writes what the BIOS
says it last wrote there, with the picture's bit clear, and writes the
BIOS's value back to turn the picture on. FreeBSD writes fixed values
instead (`vga_blank_display`), and its value for a CGA also takes the
colour from a composite monitor. The kernel counts the
seconds itself, apart from the time of day, so setting the clock does
not turn the display off. 4.3BSD and 4.4BSD had nothing like this. The
timer is in the kernel, as in FreeBSD's syscons and OpenBSD's wscons,
because a daemon would not see Shift pressed alone, and would need a
process of its own that keeps polling.

## The terminal

[`usr/src/sys/i286at/vt.c`](../usr/src/sys/i286at/vt.c) is the terminal
emulator. It draws on a screen what a DEC VT102 would, with the few
features of later terminals that programs written for PC consoles
expect. Its opening comment lists those features. `vt.c` is written from
DEC's manuals, with Linux's console as the checklist of what a PC
console must get right. `vt.c` touches no hardware, so `tests/vt` runs
it on the computer that builds the system.

What `vt.c` does where the VT102 leaves a choice is in cons(4), with the
reason for each.

The terminal's capabilities are the termcap entry `pccons`, also called
`vt102-25`, in [`termcap.local`](../usr/src/share/termcap/termcap.local),
whose comment describes the entry. Upstream's `reorder` script moves the
entry to the front of the file, where `tgetent`, which reads from the
beginning, finds it first.

## The keyboard

[`usr/src/sys/i286at/kbd.c`](../usr/src/sys/i286at/kbd.c) sends what
a VT102's keyboard would, in the modes that the program on the screen
being shown has set. Its opening comment says what the keys a VT102
lacks send, and cons(4) lists every key.

Ctrl-Alt-Del reboots the system, as on FreeBSD. The keyboard driver
sends SIGINT to `init`. `init` logs the reboot, stops every process as
it does for single-user mode, and calls `reboot`. The kernel then syncs
the disks and marks the file systems clean, so the next boot skips
`fsck`. The keys never reach a program, so telnet and serial users
cannot send them. Being at the keyboard is the only permission needed,
as on FreeBSD and Linux. FreeBSD also has a sysctl that turns the keys
off (`kern.vt.kbd_reboot`), and root can take them out of its keymap.
This system has neither: anyone at the keyboard can reach the power
switch, and a clean reboot is better than switching off. Before `init`
starts, the keys do nothing here, while FreeBSD reboots at once without
syncing.

Whether Backspace erases depends on the terminal modes. 2.11BSD's
terminal driver, `getty`, `login`, `stty` and `tset` come from 4.3BSD,
and as in 4.3BSD the system sets nothing up for a CRT. The kernel's
erase character is DEL, and `login` sets every line's erase character
back to DEL, with none of the CRT modes, whatever `getty` set. A user's
`.profile` or `.login` does the rest
([configuring](configuring.md#terminals)). Root's `.profile` and
`.login`, and those `adduser` gives, set `erase ^H` only where `TERM` is
`pccons`. Upstream's set it on every terminal, which is wrong for a
terminal emulator that logs in with `telnet`, because it sends DEL for
Backspace, as a VT100's DELETE key does.

## The mouse

As in FreeBSD, the kernel draws the pointer and the selection, and a
daemon, `moused`, reads the mouse and does the rest.

`/etc/rc` starts `moused` for the port that `mouse` names in `rc.conf`.
If `rc.conf` names no port, `rc` tries `moused psm0`. Without a PS/2
mouse that fails quietly, because `psm0` opens only if the kernel found
one. FreeBSD's `devd` starts `moused` for `psm0` in the same way.
`mouse=NO` turns the mouse off. `install` asks for a serial mouse's
port, sets `mouse` to it, and turns that port's login off in
`/etc/ttys`.

`moused` controls the kernel's part through three ioctls, which are in
`<machine/console.h>` and described in cons(4). `CONS_MOUSE` moves the
pointer and shows a selection, and returns the modes of the program on
the screen. `CONS_ROW` reads a row, so `moused` can find a word and copy
text. `CONS_PASTE` types text on the screen being shown. Only root may
make the ioctls, because a paste types on whatever screen is shown. The
copied text stays in `moused`, so it takes no room in the kernel's data
segment. The kernel's part is about 2.5K of code and 130 bytes of data.

The ioctls are made on `/dev/consolectl`, which has the same name in
FreeBSD. It is a minor device of the console that is not a terminal.
Holding `/dev/consolectl` open leaves the screens' terminal state alone,
and `/dev/consolectl` reaches the screens even when `/dev/console` is a
serial port.

The pointer and the selection are drawn by swapping the colours of their
cells. Before anything is drawn on the screen being shown, `cons.c`
swaps the colours back, and afterwards draws the pointer again.
Otherwise a character written over the pointer would get the swapped
colours, and swapping them back later would leave a reversed cell.
Drawing anything on the screen ends the selection, but `moused` keeps
the text it copied. Typing a key hides the pointer until the mouse
moves, as in FreeBSD's syscons (`sckbdevent`), and when `moused` starts
it shows no pointer until the mouse moves. While a screen's output is
being drawn (`TS_BUSY`), switching screens or a `CONS_MOUSE` call leaves
the pointer and selection undrawn, and the drawing puts them back when
it ends.

[`usr/src/sys/i286at/psm.c`](../usr/src/sys/i286at/psm.c) drives the
PS/2 mouse port, the keyboard controller's second port. The two ports
share the controller's data register, and the status register says whose
byte is waiting. So `kbd.c`'s interrupt handler serves both interrupt 1
and interrupt 12, and passes the mouse's bytes to `psm.c`. In a kernel
without `psm` (`NPSM` 0), `kbd.c` throws the mouse's bytes away.

The driver looks for a mouse only if the BIOS found one. The BIOS says
so in bit 2 of the equipment word (INT 11h), which the start code reads
in real mode, as Linux 1.x and 2.0 do (`setup.S`, `psaux.c`). An AT's
BIOS never sets that bit.

At start-up, `kbd.c` has the driver look for the mouse before `kbd.c`
sets the keyboard's lights. Otherwise the driver would take the
keyboard's acknowledgements of the light commands for the controller's
answers. The driver also turns the keyboard's port off, so that it does
not take a keystroke for an answer. With interrupts held off, it checks
that the controller has a mouse port, as Linux does, by turning the
mouse port off and on and seeing whether that port's bit in the command
byte follows. An AT's controller has no mouse port, and on an AT a byte
meant for the mouse would go to the keyboard. Last, the mouse must
acknowledge a command. `machdep.c` calls `psmattach`, which prints
`psm0 irq 12`, later, once the kernel keeps its messages.

`/dev/psm0` gives the mouse's three-byte packets as they come. A
packet's first byte always has bit 3 set, and `psm.c` drops bytes until
a byte with bit 3 set comes, so a stream that is out of step gets back
in step.

A serial mouse needs nothing from the kernel. `moused` sets the port to
1200 bits a second, raw. A Microsoft mouse sends 7 data bits and 1 stop
bit. FreeBSD's `moused` and gpm set the port to 7 bits (`CS7`), but
2.11BSD's terminal modes cannot ask for 7 bits without parity. On this
system the port always reads 8 bits, takes the stop bit for an eighth
data bit, and `com.c` passes the byte on even when the next start bit
makes a framing error. `moused` drops the top bit. A real UART keeps in
step too, and a serial mouse has worked on a real PS/2, as the PS/2
mouse has.

`moused` decodes packets as FreeBSD's `moused` does (`r_protocol`),
including a Logitech mouse's middle button in a fourth byte. Selecting
text follows FreeBSD's syscons (`scmouse.c`). A word is a run of
non-spaces or of spaces on one line, and three clicks take the line.
Each line's trailing blanks are dropped, and lines are joined by
carriage returns. The right or middle button pastes, as with FreeBSD's
`moused`. As on Linux's console, anything written to the screen ends the
selection.

A program can ask for the mouse itself, with xterm's mouse modes 1000
and 1002. `vt.c` keeps the two modes as flags of the screen, and
`moused` reads them through `CONS_MOUSE` with each move. While either
mode is set and Shift is not held, `moused` types xterm's report for
each button instead of selecting.

## The serial ports

`usr/src/sys/i286at/com.c` drives COM1 at port 3F8 with interrupt
request 4, and COM2 at port 2F8 with interrupt request 3. A port is
taken to be present if its line control register keeps what is written
to it. Speeds are set with `stty`, from 50 to 9600, and 19200 and 38400
are called `exta` and `extb`. A port always sends eight bits with no
parity. The tty layer generates parity in software when asked for it, as
upstream's does. The driver does not watch the port's modem lines, and
assumes that an open port has a terminal on it. Closing a port that has
`hup` set (`stty hup`) drops DTR. A port that no program has open takes
no input: its interrupts are off, and what arrived meanwhile is dropped
when the port is next opened. The driver moves one character at a
time, and does not use a 16550's FIFO. `com.c`'s comments say why the
driver writes a speed's divisor only when the speed changes.

The kernel prints its messages on COM1 too, a character at a time
without interrupts, whether or not a terminal is using the port. The
terminal's output waits while a message goes out and carries on after
it, and neither loses a character (`tests/serial`).

## The parallel port

[`usr/src/sys/i286at/lp.c`](../usr/src/sys/i286at/lp.c) is upstream's
LP-11 driver, changed to drive a PC printer port. Its opening comment
says how the driver finds the ports, and describes the PC's handshake.
The driver can provide `/dev/lp0` to `lp2`. `NLP` in `sys/conf/PC` sets
how many there are, which is 1 as shipped, and their minor numbers are 8
apart, as upstream's are. `lp.c` still does everything upstream's driver
does to the text. Opening a printer that is off line, out of paper or in
error fails with `EIO`, and `lpd` waits and tries again. The driver
claims its interrupt when the port is first opened, so if a network card
already has that interrupt, opening the port fails with `EBUSY`.

`lp.c` fixes three bugs in upstream's driver:

- Upstream's driver sent a NUL as its first character.
- Once the port was closed, the driver's clock routine stopped checking
  the port, so a character taken from the queue but not yet sent waited
  for the next open.
- `MAKEDEV` made `lp1` minor 1, which the driver takes to be `lp0` in
  capitals-only mode. This system's `MAKEDEV` makes `lp1` minor 8.

## Tests

`tests/vt`, `tests/system`, `tests/video`, `tests/lp` and `tests/mouse`
test these drivers ([what each suite
checks](../tests/README.md#what-each-suite-checks)). The test printer is
never busy, so no test covers how the driver waits for a printer that is
busy or off line.

## Not done

- What the screens and the keyboard lack is in cons(4), under BUGS.
- A PS/2 mouse plugged in after start-up is not found, and the mouse's
  wheel and extra buttons are not read.
- The serial driver has no modem control, and does not use a 16550's
  FIFO.
- No test can hear the bell.
- 86Box's MDA does not turn its picture off, so that is tested only with
  the Hercules card, which the kernel turns off the same way.
- The driver finds the parallel port's interrupt from the port's
  address alone. A port that uses a different interrupt prints one
  character each time the clock checks.
