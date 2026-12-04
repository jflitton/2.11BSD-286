# The console and the terminals

The system has four terminals on the display and keyboard, chosen with
Alt-F1 to Alt-F4, and the two serial ports.

| device | major, minor | what |
|--------|--------------|------|
| `/dev/console` | 0, 0 | the first screen |
| `/dev/ttyv1` to `ttyv3` | 0, 1 to 3 | the other three screens |
| `/dev/tty00`, `tty01` | 10, 0 and 1 | COM1 and COM2 |
| `/dev/lp0` | 12, 0 | the first parallel port, for a printer ([below](#the-parallel-port)) |

The screens are minor devices of the console driver, as on the PDP-11
the console driver also handles the extra DL-11s (`ttyl1` to `ttyl7` in
upstream's `MAKEDEV`). `/etc/ttys` runs `getty` on the four screens and
on `tty00`. `TERM` is `pccons` on the screens and `vt100` on the serial
port. `tty01` is off. It is the line that `tip` uses: the `com2` entry
in `/etc/remote`, and the modem entries there.

The kernel prints its messages on the first screen and on COM1 without
using interrupts, so that they get out whatever state the kernel is in.
A panic switches the display to the first screen.

On a machine with no display, the kernel finds no display memory and
there are no screens: opening one fails with `ENXIO`. Such a machine is
used through a serial port. Making `/dev/console` that port's device
node (`mknod /dev/console c 10 0`) makes the port the console. `init`
puts the single-user shell there, and `/etc/rc` writes there. In that
case turn `tty00` off in `/etc/ttys`, or two `getty`s will share the
port. `tests/kernel` and `tests/libc` make their `/dev/console` this
way, because the harness reads what a system writes on COM1.

## The screens

`usr/src/sys/i286/cons.c`. The display is a VGA, colour or monochrome,
which the BIOS leaves in its 80 by 25 text mode. The kernel never calls
the BIOS, and does not change the mode. The VGA's text memory, 32K at
B8000 (B0000 for monochrome), has room for eight screens of 4,000
bytes, and each terminal gets one. Choosing which screen is shown takes
one write to the CRT controller's start address. Nothing is copied, and
a screen keeps what is on it while another is shown. One of the
kernel's segment descriptors covers all of the screens. The first
screen keeps what the BIOS and the boot programs wrote, and the kernel
continues below that text. The other screens start clear.

A screen draws text as soon as it is written. The start routine, which
the tty layer calls when there is output, empties the output queue into
the terminal emulator 64 characters at a time, at the priority level it
was called at. When a process is writing, that is the process's own
level, so no interrupt waits for the drawing. When the call comes from
an interrupt, as it does when typed characters are echoed, the call is
short. While one call is drawing, `TS_BUSY` keeps out a second call for
the same screen. The text the second call would have drawn is in the
queue, and the first call draws it.

The hardware cursor follows the cursor of the screen being shown. The
bell is the speaker, driven by channel 2 of the timer, for an eighth of
a second.

The display goes off after `machdep.screen_off` seconds with no key
pressed or released; 0 keeps it on. `/etc/rc` sets it from `screen_off`
in `/etc/rc.conf`, 600 as shipped. Off is the picture and the sync
together. A monitor that knows VESA power saving sleeps without sync;
an older one shows black. Any key turns the display on again, and is
typed as usual: Shift wakes it without typing anything. A kernel message
also turns it on, and so does a panic. A program's output does not. The
time is counted by the kernel once a second, apart from the time of day,
so setting the clock does not turn the display off. 4.3BSD and 4.4BSD
had nothing like this; the timer is in the kernel, as in FreeBSD's
syscons and OpenBSD's wscons, because a daemon could not see Shift alone
and would poll from a process of its own.

## The terminal

`usr/src/sys/i286at/vt.c` draws on a screen what a DEC VT102 would. It
takes the VT102's user guide as the reference, and DEC's later manuals
where the user guide leaves a case open. Linux's console served as the
checklist of what a PC console must get right, but the code is written
from DEC's manuals. `vt.c` touches no hardware. It is given a screen's
memory and the characters written to it, and it calls back to ring the
bell and to send answers.

It has these features of the VT102:

- cursor movement and addressing, origin mode and the scrolling region;
- index, reverse index and next line;
- inserting and deleting lines and characters, and insert mode;
- erasing in the line and in the display;
- tab stops, and saving and restoring the cursor;
- the character sets G0 and G1 with the DEC special graphics, and SO
  and SI;
- the graphic renditions (bold, underline, blink, reverse), and reverse
  screen;
- autowrap, newline mode, and the cursor key and keypad modes;
- the answers to DA, DECID, DSR, CPR and DECREQTPARM;
- the screen alignment pattern, reset, and VT52 mode.

It leaves out what a PC display cannot show (double-width and
double-height lines, 132 columns and smooth scrolling), and the printer
port.

It also has these features of later terminals, as Linux's console does,
because programs written for PC consoles expect them: colours (SGR 30
to 49), ICH, ECH, CHA, VPA, CNL, CPL, HPR, VPR, the SCO cursor save and
restore (CSI s and u), and hiding the cursor (DECTCEM).

Where a choice was made:

- A character in the last column leaves the cursor there, and the next
  character goes on the next line, as on a VT100. A carriage return or
  line feed in between cancels the wrap. Backspace from there moves to
  the previous column.
- Inserting or deleting lines moves the cursor to the first column, as
  DEC's later terminals and xterm do. The VT102's guide does not say.
- Erasing leaves the background colour in the erased cells, as Linux
  and xterm do. The VT102 had no background colour.
- A colour display cannot underline, so underlined text is cyan, unless
  the text has a colour of its own. On a monochrome display it is
  underlined.
- The DEC special graphics are drawn with the line drawing characters
  of the PC font (code page 437). The few symbols the font lacks are
  drawn as a small square.
- Codes from 0200 up show the font's own characters.
- The kernel's messages appear on the screen as plain text, whatever
  modes a program has set, and without disturbing an escape sequence
  that the program has half written.
- Anything malformed or unknown is ignored entirely. This includes a
  sequence with an intermediate character or a private marker that the
  emulator does not know, a sequence with too many parameters (16 are
  kept), and a parameter over 9999.

The terminal's capabilities are in the termcap entry `pccons`, also
called `vt102-25`, in `usr/src/share/termcap/termcap.local`. Upstream's
`reorder` script moves the entry to the front of the file, where
`tgetent`, which reads from the beginning, finds it first. The entry
describes a VT102 with 25 lines and no padding. Its `ks` sets only the
cursor key mode, not the keypad mode, so that the keypad's digits stay
digits in `vi`.

## The keyboard

`usr/src/sys/i286at/kbd.c` uses the PS/2's keyboard controller, which
translates the keyboard's scan codes into the PC/XT's (set 1). The
layout is the US one. What a key sends depends on the modes set by the
program on the screen being shown:

| key | sends |
|-----|-------|
| letters, digits, punctuation | the character; Caps Lock changes the case of letters |
| Ctrl with a letter or `@[\]^_` | the control character; Ctrl-Space and Ctrl-2 send NUL, Ctrl-6 sends `^^`, Ctrl-- and Ctrl-/ send `^_`, Ctrl-? sends DEL |
| Alt with a key | ESC, then what the key sends |
| Backspace | BS (^H), as the VT102's does |
| Enter | CR, or CR LF in newline mode |
| cursor keys | `ESC [ A` to `D`; `ESC O A` to `D` in cursor key mode; `ESC A` to `D` in VT52 mode |
| F1 to F4 | `ESC O P` to `S`, the VT102's PF1 to PF4 (`ESC P` to `S` in VT52 mode) |
| F5 to F12 | `ESC [ 15 ~` to `ESC [ 24 ~`: xterm's F5, then the VT220's F6 to F12 |
| Home, Insert, Delete, End, Page Up, Page Down | `ESC [ 1 ~` to `ESC [ 6 ~`, the VT220's editing keys |
| keypad, Num Lock off | the cursor and editing keys printed on it |
| keypad, Num Lock on | its characters; in keypad mode, `ESC O p` to `y` for the digits, and for `.` `-` `+` `*` `/` Enter, `ESC O` followed by `n` `m` `k` `j` `o` `M`, as xterm sends them (`ESC ?` for a VT52) |
| Alt-F1 to Alt-F4 | show that screen, and send what is typed to it |
| Scroll Lock | the stop or the start character, whichever the output needs, like the VT102's NO SCROLL key |

Caps Lock and Num Lock have their lights. Num Lock starts on. A key
held down repeats unless the program has turned that off (DECARM).

Whether Backspace erases depends on the terminal modes. 2.11BSD's
terminal driver, `getty`, `login`, `stty` and `tset` come from 4.3BSD,
and as in 4.3BSD the system sets nothing up for a CRT. The kernel's
erase character is DEL. `login` sets every line's erase character back
to DEL, with none of the CRT modes, whatever `getty` set for the line.
A user's `.profile` or `.login` does the rest: `stty dec` or `stty crt`
for erasing that backs up over the character, and `erase ^H`. Root's
files (`usr/src/etc/root`) do both. Upstream's versions set `erase ^H`
on every terminal; these set it only where `TERM` is `pccons`. A
terminal emulator that logs in with `telnet` sends DEL for Backspace,
as a VT100's DELETE key does on a serial port. On a screen, a login
without such files sees Backspace echoed as `^H` and not acted on.

## The serial ports

`usr/src/sys/i286at/com.c` drives COM1 at 3F8 with interrupt request 4,
and COM2 at 2F8 with 3. A port is taken to be present if its line
control register keeps what is written to it. Speeds are set with
`stty`, from 50 to 9600, with 19200 and 38400 as `exta` and `extb`. A
port always sends eight bits with no parity. The tty layer generates
parity in software when asked for it, as before. The port's lines are
not watched: an open port is assumed to have a terminal on it. Closing
a port with `hupcl` set drops DTR. The driver moves one character at a
time; it does not use a 16550's FIFO.

The driver writes the speed's divisor only when the speed changes.
Every `TIOCSETP` and `TIOCSETN` gives a speed, and `tcsh`'s line editor
sends one at each prompt. An 8250 whose divisor is written while a
character is going out can send that character wrongly. While the
divisor is being written, the port's data register is the divisor's
low byte, so interrupts are off during the write. Otherwise `comintr`,
finding the port still ready, would put the output queue into the
divisor.

## The parallel port

`usr/src/sys/i286at/lp.c` is upstream's LP-11 driver, changed to drive
a PC printer port in place of the LP-11. It provides `/dev/lp0` to
`lp2`, as many as `NLP` in `sys/conf/PC` (1). Their minor numbers are 8
apart, as upstream's are, and the low bit selects upstream's handling
for printers that print only capitals. The ports are found as the
system starts, at 0x3BC, 0x378 and 0x278, in the order the BIOS checks
them. A port is taken to be present if its data register keeps what is
written to it, and a line such as `lp0 at 0x3BC irq 7` reports it. The
interrupt is 7, or 5 at 0x278, as on a PC/AT. A PS/2's own port uses 7
at any of the three addresses. The driver claims the interrupt when the
port is first opened, as the serial driver does. So if a network card
already has that interrupt, the card keeps it, and opening the port
fails with `EBUSY`.

It does everything upstream's driver does:

- At close, a page is ejected if anything was printed.
- A tab is sent as spaces.
- A backspace or a carriage return overstrikes by returning the
  carriage.
- The rest of a line past `LP_MAXCOL` (132) is not sent.
- Opening a printer that is off line, out of paper or in error fails
  with `EIO`. `lpd` then waits and tries again
  ([printers](userland.md#printers-and-the-rest-of-upstreams)).

The handshake is the PC's. The LP-11 reported busy as soon as it was
given a character, and was given characters as long as it reported
ready. A PC printer is given a character on the data lines and a
strobe. It reports busy only after it has seen the strobe, and it
acknowledges the character when it has taken it. The driver sends one
character, and the acknowledge, which raises an interrupt, sends the
next. As in upstream's driver, the clock checks the port every 10
seconds, or every 2 while characters are being sent. A lost acknowledge
costs that long, and a printer that was off line continues once it is
put right. A PS/2's port holds its interrupt until its status is read,
which the handler does each time. A PC printer moves the paper at a
line feed and leaves the carriage where it is, so a carriage return is
sent before a line feed or a form feed when the carriage is not at the
left.

It fixes three bugs in upstream's:

- It sent a NUL as its first character.
- Once the port was closed, the clock stopped checking, so a character
  taken from the queue but not yet sent waited for the next open.
- `MAKEDEV` made `lp1` minor 1, which the driver takes to be `lp0` in
  capitals-only mode. It now makes it minor 8.

## Tests

- `tests/vt` builds `vt.c` with the C compiler of the machine the
  system is built on, and runs it there. It checks what a sequence
  leaves on the screen, where it leaves the cursor and what the terminal
  answers. Then it sends random bytes, weighted towards escape
  sequences. Guard cells before and after the screen show that nothing
  writes outside it.
- `tests/system` logs in on COM1. It then logs in on the first screen
  with the keyboard. There it erases a character with Backspace, runs
  `vi`, opens a line above the first line (which the terminal does by
  inserting a line), moves with the cursor keys and deletes a line. It
  switches to the second screen with Alt-F2, logs in there, erases a
  line with ^U and types every shifted character. Then it goes back with
  Alt-F1. Finally it checks what the screens showed, including all 25
  lines of `vi`'s screen, and that `who` lists the three logins. It also
  checks that `/etc/rc` set `machdep.screen_off` to 600. It sets it to 2
  and checks, in the VGA's registers, that the display goes off, and
  that Shift turns it on.
- `tests/lp` boots the system with 86Box's generic text printer on the
  parallel port (`runtest.py --lpt`). That printer saves what it prints
  as text. As root, the test prints straight to `/dev/lp0`: more than a
  page, and a file containing a tab, a carriage return, spaces at the
  end of a line and a form feed. It then prints three lines and that
  file with `lpr`. What the printer printed must match
  `tests/lp/printed`. The printer acknowledges every character, and the
  printing finishes only if the acknowledges raise interrupts. The
  printer is never busy, so the driver's waiting for a busy printer, or
  for one that is off line, is not tested.

The harness reads the screen through the VGA's own registers and
memory. 86Box's `text` request relies on the BIOS data area, which is
out of date once the kernel shows screens of its own.

## Not done

- Other keyboard layouts, loadable key maps, and Ctrl-Alt-Del, which
  does nothing.
- Scrollback, fonts, more than 25 lines, a mouse.
- Modem control on the serial ports, and a 16550's FIFO.
- A kernel message printed from an interrupt while a program's output
  to the first screen is being drawn can appear in the middle of that
  output on the screen.
- The screens, the keyboard and the display going off have run on a
  real machine, but no test can hear the bell, and no printer has been
  on a real parallel port.
- The driver finds the parallel port's interrupt from the port's
  address alone. A port that uses a different interrupt prints one
  character each time the clock checks.
