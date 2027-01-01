#!/usr/bin/env python3
"""Run a test program in an emulator.

usage: runtest.py NAME SOURCE...
       runtest.py --cards
       runtest.py [--hd IMAGE,CYLINDERS,HEADS,SECTORS[,BUS]]
                  [--hd2 IMAGE,CYLINDERS,HEADS,SECTORS[,ID|TYPE|card:TYPE]]
                  [--tape IMAGE,DRIVE,ID[,ro]]...
                  [--fda IMAGE[,SIZE]] [--fdb IMAGE[,SIZE]] [--until TEXT]
                  [--end TEXT]
                  [--resets N] [--net CARD[:PORT:IRQ]] [--forward PORT[/udp]]...
                  [--term TYPE:COLSxROWS]
                  [--slip | --com2] [--lpt] [--mouse ps2|serial]
                  [--mark TEXT] [--profile KERNEL[:MS]]
                  [--type AFTER TEXT | --key AFTER TEXT | --telnet AFTER TEXT |
                   --display AFTER STATE | --poke AFTER ADDRESS:BYTES |
                   --point AFTER MOVES | --cells AFTER LABEL |
                   --diskette AFTER IMAGE | --type2 AFTER TEXT |
                   --host AFTER COMMAND]...
                  --boot NAME [EXECUTABLE [FILESYSTEM]]

The first form builds a small-model program that runs in real mode.  Each
.c is compiled with tools/cc286 and each .s assembled with NASM.  They are
linked after tests/harness/start.s and converted with tools/ne2aout.py,
like any program.  With TOOLS_PROGRAMS=native in the environment, the
system's own compiler, assembler and linker build the program instead,
as built for the host (tools/ncc, obj/host/ccom/as and ld -real).

The second form takes an executable already built, such as a kernel, that
starts itself as docs/boot.md describes.  A file system image given after
the executable goes on the diskette after the executable, for the kernel
to load as its RAM disk.

With --hd the machine also has a hard disk.  IMAGE is its contents, as
tools/mkdisk.py makes them, and whatever the program writes changes it.
BUS says what the disk is attached to:

  ide    the first drive of an AT disk controller (the default);
  xtide  the same, with the XTIDE Universal BIOS beside it, since this
         machine's own BIOS does not boot from that controller;
  scsi:PORT:IRQ:DMA:ID:BIOS
         an Adaptec AHA-1542CF at I/O address PORT (hexadecimal),
         interrupt request IRQ and DMA channel DMA.  The disk is at SCSI
         id ID, and the adapter's BIOS at address BIOS (hexadecimal, such
         as DC000), or off if BIOS is 0.  On the PS/2 Model 50 (CPU=m50)
         the adapter is an AHA-1640, and DMA is its bus arbitration level.
  mfm:TYPE[:TYPE1]
         an ST-506 drive on a WD1003, the AT's own disk controller, which
         the machine's CMOS memory says is of the BIOS's drive type TYPE:
         1 to 14, which every AT BIOS has, or 17.  The disk's geometry
         must be that type's.  With TYPE1 the CMOS memory also says that
         drive 1 is of that type, though there is none.  The AT clone
         only (CPU=at): the PS/2's BIOS does not boot from a WD1003.
  card:TYPE[:PORT]
         an 8-bit card at I/O address PORT (hexadecimal, 200 to 3F0 in
         steps of 10; 300 if not given) with no interrupt line, and
         nothing at the AT disk controller's ports.  TYPE is rev1, an
         XT-IDE rev 1 card, with the XTIDE Universal BIOS in its ROM,
         which boots from the card.  Or TYPE is rev2, an XT-IDE rev 2;
         xtcf, an XT-CF, which connects 8 of the drive's data lines; or
         lotech, a Lo-tech 8-bit IDE adapter.  86Box has only rev 1: the others
         need the cards added to it (tests/harness/86box-xtide.patch).
         86Box's copy of the Universal BIOS looks at 0x300 only: for a
         rev1 card at another port, 86Box is given a copy set to PORT,
         as the card's owner would set it with XTIDECFG.  The others
         have no ROM, so the machine does not boot from them.
         --cards prints the types this 86Box has.

With --hd and no EXECUTABLE there is no diskette, and the machine boots
from the hard disk as it would by itself.  --hd2, for 86Box only, adds a
second disk, whose contents are IMAGE in the same way.  On the AT disk
controller it is the slave, and on the WD1003 it is of drive type TYPE.
On the Adaptec it is at SCSI id ID, by default the id after the first
disk's.  Beside a WD1003, card:TYPE in place of TYPE puts it on an 8-bit
card instead, as for --hd.

--tape puts a tape drive at SCSI id ID on the Adaptec, which --hd must
put the disk on.  IMAGE is the tape in it: a SimH .tap file, which must
exist, and which whatever is written to the tape changes.  DRIVE is
"viper", an Archive Viper 150, a QIC drive whose records are blocks of 512
bytes, or "python", an Archive Python, a DAT drive whose records can be
any length.  "ro" after them write-protects the tape.  Each drive has its
own --tape, up to four.  86Box only.

--fda and --fdb put the diskette IMAGE in drive A or B, and whatever is
written to it changes the image.  The drive is 3.5 inch for an image of
1474560 bytes, 5.25 inch for one of 1228800, and a 5.25 inch 360K drive
for one of 368640, or as SIZE says (one of those three sizes).  The
PS/2's CMOS memory is set to match.  The other
machines' CMOS memory has drive A a 1.44 MB diskette and no drive B, so
they take only --fda, with a 1.44 MB diskette.  With --fda there is no
EXECUTABLE: the machine boots from that diskette, if it can.  An IMAGE of
"none", which needs SIZE, leaves the drive empty at first, for
--diskette, and the machine boots from its hard disk.

With --until the run does not end at the "@exit" line, but when the
program has written TEXT after it.  A system has to bring its disks up to
date before it stops, and says when it has.  With --resets the machine
may be reset N times, as a system restarting itself is, before a reset
ends the run.  After each reset, until the machine next writes to the
serial port, its exceptions and resets are the BIOS's and are not
counted.  (The boot program writes to the serial port once the BIOS is
done.)

With --end the run ends when the machine has written TEXT, as if the
program had written "@exit 00": for a program that runs until it is
stopped, such as memtest (usr/src/sys/i286stand/memtest.s).

With --type, once the machine has written AFTER to the serial port, TEXT
and a carriage return are typed at it there.  A second --type waits for
its AFTER in what is written after that, and so on.  --key types on the
keyboard instead.  It waits until the screen has changed since the last
--key and shows AFTER just before the cursor.  If AFTER begins with "*",
it waits until the rest of AFTER is on the screen more often than it was
when the last --key began.  TEXT is typed and then Return, except that a
TEXT that is only a key's name in braces, such as {Alt-F2}, is that key
alone.  TEXT can name keys this way anywhere (keyname() says which), and
its control characters are typed with Ctrl.  A --key can answer the
BIOS too, before it loads the boot sector, such as with {F1} after an
error.  Each screen a --key waited for is saved in screen.txt, and so is
the last one when the run ends.
--display waits until AFTER has been written to the serial port since
the last --type, and the display is in STATE: "on", or "off" when the
VGA's picture and sync are both off.  With another adapter (VIDEO,
below), whose registers cannot be read, "off" is a picture that is all
one colour.  STATE may be followed by a space
and keys to type then, as for --key.  The steps are taken in the order
given, whatever their kind.  86Box with the automation socket only.

--poke waits until AFTER is on the screen, then writes BYTES, in hex, to
the machine's memory at the physical ADDRESS, also in hex: to plant an
error for a memory test to find.  86Box with the automation socket only.

--point waits for AFTER as --key does, then works the mouse that --mouse
gives the machine.  MOVES are separated by spaces, each DX,DY,BUTTONS or
DX,DY,BUTTONS,MS: the mouse moves DX counts right and DY down with
BUTTONS held (1 left, 2 right, 4 middle, added), and the machine runs for
MS milliseconds, 100 if not given, before the next.  The mouse sends a
large move over several packets.  86Box with the automation socket only.

--diskette waits until AFTER has been written to the serial port since
the last --type, then takes the diskette out of drive A and puts IMAGE
in, as someone at the machine would.  "none" leaves the drive empty.  A
--type after it can wait for the same AFTER.  IMAGE is of the size of the
drive that --fda gives, or an ImageDisk file, .imd, which can have
sectors that do not read.  What is written to the diskette changes IMAGE.
86Box with the automation socket only.

--cells waits for AFTER as --key does, then writes a line to cells.txt:
"cells", LABEL, and how many cells of the screen have a background that
is not black, as the mouse's pointer and selection have on a screen in
white on black.  --cells does not change the screen that the next --key
or --point waits to see change.  86Box with the automation socket only.

With --net the machine has one of 86Box's NE1000, NE2000, 3C503 or 3C509B
cards, or a 3C529 with BNC, which is a 3C509 for Micro Channel and puts the
card in the PS/2 Model 50 (CPU=m50).  CARD is its name in 86Box
(novell_ne1k, ne1k, novell_ne2k, ne2k, ne2k8, 3c503, 3c509b or 3c529), at
I/O address PORT (hexadecimal) and interrupt
request IRQ, 300 and 3 if not given.  The 3C503's are 300 and 5: the
system chooses IRQ 5 for the 3C503, and 86Box's card ignores the choice
and uses its own setting.  The 3C503's memory is at 0xCC000.  The
3C509B's are 300 and 10, as its EEPROM ships, and cannot be changed.  The
3C529's are 200 and 3, and PORT can be 200 to 4E00 in steps of 400.
The card is on 86Box's SLiRP, a network of its own, where the machine
must be 10.0.2.15 and 10.0.2.2 answers for the host.  A host port
that is free when the run starts is forwarded to the machine's port 23,
the telnet server's.  86Box listens on it on every interface the host
has, so it can be reached from other machines while the run lasts, but
only while the machine's interface is up.  --telnet types TEXT on a
telnet connection to that port, opened at the first --telnet, once the
connection has shown AFTER since the last --telnet.  What the machine
writes on the connection is printed after what it wrote to the serial
port, under a line "telnet:".  86Box with the automation socket only.
Each --forward forwards another free host port in the same way, to the
machine's PORT, a TCP port, or with /udp a UDP port.  --host runs COMMAND
with sh on the host, once the machine has written AFTER to the serial
port since the last --type.  The next step waits until COMMAND has ended.
The host ports are in its environment, as TCP_PORT and UDP_PORT, such as
TCP_2049.  What it prints goes to host.txt in the run's directory.  If
its status is not 0, the run fails.  The machine runs as fast as the host
can while COMMAND runs, so COMMAND's own time limits are not in the
machine's time.
The telnet connection refuses to give a terminal type or a window size unless
--term is given.  It then gives TYPE, and a window COLS wide and ROWS
high.

With --slip, COM2 is a serial line whose far end speaks SLIP.  The far
end sends back each packet the machine sends it, with its source and
destination addresses swapped.  So a packet for the far end's address
comes back as one from it, and the machine talks to itself across the
line, at the speed it has set the port to.  The IP header's checksum and
those of TCP and UDP are sums, which the swap does not change.  The
number of packets that came back is printed after what the machine wrote,
under a line "slip:".  86Box with the automation socket only.

With --com2, COM2 is a serial line with a terminal at its far end.
What the machine writes there goes to serial2.txt in the run's
directory.  --type2 waits until AFTER has been written to the first
serial port since the last --type, then types TEXT and a carriage
return at COM2.  A --type after it can wait for the same AFTER.  86Box
with the automation socket only.

With --lpt the machine's parallel port has a printer on it: 86Box's
generic text printer, with pages of 80 columns and 66 lines.  It keeps
the last character printed at each place on a page, as text.  It prints
a page when the page is full, at a form feed, or after five seconds with
no character.  What it printed is in printed.txt in the run's directory
when the run ends, with a form feed between pages.  86Box only.

With --mouse the machine has a mouse: "ps2", on the PS/2's mouse port,
or "serial", a two-button Microsoft mouse on COM2, which --slip
and --com2 also want.  86Box only.

With --mark, each time the machine writes TEXT to the serial port, the
emulated time, to the millisecond, goes to marks.txt as a line: the time
in milliseconds since the machine started, the position of TEXT in
serial.txt, and what the machine had written on that line before it.  A
program that writes TEXT just before and just after a piece of work has
that work timed by a clock that is not the system's own.  Text the
machine echoes counts, so a typed line that contains TEXT must have it
split by quotes.

With --profile the machine is stopped every MS milliseconds of emulated
time on average, 5 if not given.  Each stop writes the processor's
address to profile.txt, with the name of the running program and, in
the kernel, the return address of the current function.  The program's
name is read from the kernel's memory, using the symbol table of
KERNEL, the running kernel.
tools/kprof.py reads the samples and reports on them.  Each sample costs
a few milliseconds of the host's time and none of the machine's.  The
samples are from 1 to 2 MS - 1 milliseconds apart, chosen by a random
number generator that starts the same each run.  At even intervals they
would keep step with the system's clock (kprof.py).  The time the --key
steps take is not sampled.  --mark and --profile are for 86Box with the
automation socket only.

A program given on the command line is put on a diskette image by
tools/mkfd.py, after the boot sector, usr/src/sys/i286stand/fdboot.s,
and the emulator boots that diskette.
The boot sector is assembled by NASM, or with TOOLS_BOOT=native in the
environment by the system's own assembler, with -b (obj/host/ccom/as).
What the program writes to the serial port is printed.  With the
automation socket it also goes to serial.txt as the machine writes it,
so a long run can be read while it goes on.  The program ends
by writing a line "@exit NN", two hex digits, which become the exit
status.  start.s writes it with the value main returns.  Everything built
goes to obj/tests/NAME.

The emulator is chosen by the environment variable EMU:

  86box  (default) An IBM PS/2 Model 30 286 with a 287: a real 286, which
         faults on anything a 286 lacks.  The program is the path in
         BOX86, or toolchain/86Box.app, or 86Box on PATH or in
         /Applications.  An 86Box built with -D AUTOMATION=ON is driven
         through its automation socket.  It has no window, runs emulated
         time as fast as the host can, and when a test gives no result,
         the machine's screen and where it was executing are printed.  If
         that 86Box also has the exceptions request, which is our own
         change to it, a test ends as soon as the machine is reset, and
         the exceptions the program took are printed too.  Any other
         86Box opens a window, runs in real time and has COM1 on a
         pseudo-terminal.
  qemu   qemu-system-i386: a later processor, so it proves less.  Of the
         options, it takes --hd with the disk on the AT controller, --fda,
         --fdb, --until, --end, --resets (without counting them), --net
         ne2k_isa, --term, --type and --telnet.  CPU in the environment
         is QEMU's machine, pc if not set, or isapc, and TIMEOUT is in
         the host's seconds.

TIMEOUT in the environment changes the limit on a run from 120 seconds.

STACKS in the environment names the kernel that runs, with its symbol
table, such as obj/nPC/unix.  At the end of the run, how much of each of
its stacks the kernel has used goes to stacks.txt (tools/kstack.py).
86Box with the automation socket only.

Needs `. tools/env.sh` and nasm.
"""
import json
import mmap
import os
import random
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import termios
import time
import zlib

TOP = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HARNESS = os.path.join(TOP, "tests", "harness")
# Seconds: emulated ones where the emulator counts them.
TIMEOUT = int(os.environ.get("TIMEOUT", "120"))
# The kernel whose stacks to report on (tools/kstack.py).
STACKS = os.environ.get("STACKS") and os.path.join(TOP, os.environ["STACKS"])
MAC_86BOX = "86Box.app/Contents/MacOS/86Box"


def run(*cmd, **kw):
    r = subprocess.run(cmd, text=True, capture_output=True, **kw)
    if r.returncode != 0:
        sys.exit("FAILED: %s\n%s%s" % (" ".join(cmd), r.stdout, r.stderr))
    return r.stdout + r.stderr


def tools(part):
    """Which tools build that part, native or cross: the environment's
    setting for the part, else TOOLS, else native."""
    return os.environ.get(part) or os.environ.get("TOOLS") or "native"


def build_native(name, sources, out):
    """Build the program with the system's own tools.  Returns its
    path."""
    host = os.path.join(TOP, "obj", "host", "ccom")
    objs = []
    for src in [os.path.join(HARNESS, "start.s")] + sources:
        base = os.path.splitext(os.path.basename(src))[0]
        obj = os.path.join(out, base + ".o")
        if src.endswith(".c"):
            run(os.path.join(TOP, "tools", "ncc"), "-ms", "-o", obj, src)
        else:
            run(os.path.join(host, "as"), "-ms",
                "-I" + os.path.dirname(src) + "/", "-o", obj, src)
        objs.append(obj)
    exe = os.path.join(out, name)
    log = run(os.path.join(host, "ld"), "-ms", "-real", str(0x1000), "-M",
              "-o", exe, *objs)
    with open(os.path.join(out, name + ".map"), "w") as f:
        f.write(log)
    return exe


def build(name, sources, out):
    """Build the program and its diskette image.  Returns the image's
    path."""
    if tools("TOOLS_PROGRAMS") == "native":
        exe = build_native(name, sources, out)
        return build_image(name, exe, out)
    objs = []
    for src in [os.path.join(HARNESS, "start.s")] + sources:
        base = os.path.splitext(os.path.basename(src))[0]
        obj = os.path.join(out, base + ".o")
        if src.endswith(".c"):
            log = run(os.path.join(TOP, "tools", "cc286"), "-ms", "-o", obj, src)
            if "Error" in log:
                sys.exit(log)
        else:
            run("nasm", "-f", "obj", "-I", os.path.dirname(src) + "/", "-o", obj, src)
        objs.append(obj)

    ne = os.path.join(out, name + ".ne")
    mapfile = os.path.join(out, name + ".map")
    log = run("wlink", "op", "q", "format", "os2", "name", ne,
              "op", "nodefaultlibs,map=" + mapfile, "file", ",".join(objs))
    if "Error" in log:
        sys.exit(log)
    exe = os.path.join(out, name)
    run(sys.executable, "-I", os.path.join(TOP, "tools", "ne2aout.py"),
        "--model", "s", "--real", "0x1000", "--map", mapfile, ne, exe)
    return build_image(name, exe, out)


def build_image(name, exe, out):
    """Make the diskette image of the program EXE.  Returns its path."""
    # start.s is linked first, so the entry point is the start of the code.
    # The code and the data are two segments, and far variables add more.
    b = open(exe, "rb").read()
    magic, model, nseg, eseg, eoff = struct.unpack_from("<HHHHH", b, 0)
    if nseg < 2 or (eseg, eoff) != (1, 0):
        sys.exit("%s: want two segments or more and entry 1:0000, have %d "
                 "and %d:%04x" % (name, nseg, eseg, eoff))
    img = os.path.join(out, name + ".img")
    mkfd(exe, img, out, "--spread")
    return img


def mkfd(exe, img, out, *options):
    """Make the diskette image IMG that boots the executable EXE."""
    bootbin = os.path.join(out, "fdboot.bin")
    src = os.path.join(TOP, "usr", "src", "sys", "i286stand", "fdboot.s")
    if tools("TOOLS_BOOT") == "native":
        run(os.path.join(TOP, "obj", "host", "ccom", "as"), "-b", "-o",
            bootbin, src)
    else:
        run("nasm", "-f", "bin", "-o", bootbin, src)
    run(sys.executable, "-I", os.path.join(TOP, "tools", "mkfd.py"),
        *options, bootbin, exe, img)


def finished(text):
    """The exit status from an "@exit NN" line, or None."""
    if END is not None and END in text:
        return 0
    i = text.rfind("@exit ")
    if i < 0 or len(text) < i + 8:
        return None
    try:
        return int(text[i + 6:i + 8], 16)
    except ValueError:
        return None


UNTIL = None            # --until: what must follow the "@exit" line
END = None              # --end: what ends the run as "@exit 00" would
RESETS = 0              # --resets: how many resets are not failures
TYPE = []               # --type, --key, --telnet: [kind, after, text]
NET = None              # --net: (card, port, irq, the host's port)
FORWARD = []            # --forward: [protocol, the machine's port, the host's]
SLIP = False            # --slip: COM2 is a SLIP line that sends packets back
SLIPSAID = None         # --slip's report of what it did
COM2 = False            # --com2: COM2 is a line with a terminal on it
LPT = False             # --lpt: a printer on the parallel port
MOUSE = None            # --mouse: "ps2" or "serial"
MICE = {"ps2": "ps2", "serial": "msserial"}     # 86Box's names
TERM = None             # --term: (type, columns, rows)
MARK = None             # --mark: the text to time each time it is written
PROFILE = None          # --profile: (kernel, milliseconds between samples)


# What a terminal sends for one key: ESC [ and what follows, or a
# character.  A key is typed all at once, as a terminal sends it.  vi takes
# ESC for a key of its own if the rest is not there when its alarm of one
# second ends, and the kernel ends that at its next whole second, which can
# be at once.
KEY = re.compile(rb"\x1b\[[0-9;]*[~A-Za-z]|.", re.S)


class Typist:
    """Types each --type TEXT when its AFTER has been written, and each
    --key TEXT when the screen shows its AFTER."""

    def __init__(self):
        self.todo = list(TYPE)
        self.since = 0          # where in the output the last was typed
        self.before = None      # the screen the last --key waited for
        self.netsince = 0       # where in the telnet text the last was sent
        self.command = None     # the --host command that is running

    def kind(self):
        """What the next step types on: "serial", "key", "telnet", or
        None.  Or "display", for a --display, "poke", for a --poke,
        "diskette", for a --diskette, "serial2", for a --type2, or "host",
        for a --host.  None while a --host's command runs."""
        return self.todo[0][0] if self.todo and not self.command else None

    def nexthost(self, text, out):
        """Start the command of a --host now that TEXT has been written.
        Like a --diskette, a --host does not move the point that AFTER is
        looked for from.  Returns what to say of a command that failed."""
        if self.command:
            status = self.command.poll()
            if status is None:
                return None
            self.command = None
            if status:
                with open(os.path.join(out, "host.txt"), errors="replace") as f:
                    return ("the command on the host ended with status %d\n%s"
                            % (status, f.read()[-4000:]))
        if self.kind() == "host" and self.todo[0][1] in text[self.since:]:
            with open(os.path.join(out, "86box", "86box.log"),
                      errors="replace") as f:
                for line in f:
                    if "Failed to forward" in line:
                        return line.strip() + "\n"
            command = self.todo.pop(0)[2]
            env = dict(os.environ)
            for proto, inside, outside in FORWARD:
                env["%s_%d" % (proto.upper(), inside)] = str(outside)
            with open(os.path.join(out, "host.txt"), "ab") as f:
                self.command = subprocess.Popen(["sh", "-c", command], env=env,
                                                stdout=f, stderr=f)
        return None

    def nextnet(self, text):
        """What to send on the telnet connection now that TEXT has come
        on it, or None."""
        if self.kind() != "telnet" or self.todo[0][1] not in text[self.netsince:]:
            return None
        self.netsince = len(text)
        return (self.todo.pop(0)[2] + "\r\n").encode("latin-1")

    def next(self, text):
        """What to type on the serial port now that TEXT has been
        written, or None."""
        if self.kind() != "serial" or self.todo[0][1] not in text[self.since:]:
            return None
        self.since = len(text)
        return (self.todo.pop(0)[2] + "\r").encode("latin-1")

    def nextcells(self, rows, cursor):
        """The LABEL of a --cells whose AFTER is now at the cursor, or
        None.  As nextkey, except that the screen it is judged against
        stays the one the last --key or --point waited for."""
        if self.kind() != "cells":
            return None
        before = self.before
        label = self.nextkey(rows, cursor, ("cells",))
        self.before = before
        return label

    def nextkey(self, rows, cursor, kinds=("key", "mouse")):
        """What to type on the keyboard now that the screen is ROWS, with
        the cursor at CURSOR, or None.  The screen is judged against the
        one the last --key waited for.  A prompt counts only on a
        different screen: until what was typed there has been echoed, the
        old prompt is still before the cursor.  "*" text counts only if
        it appears more often than on that screen, since the program may
        have drawn it while the typing went on."""
        if self.kind() not in kinds:
            return None
        after = self.todo[0][1]
        if after.startswith("*"):
            count = lambda rs: sum(r.count(after[1:]) for r in rs)
            if count(rows) <= (count(self.before[0]) if self.before else 0):
                return None
        elif ((rows, cursor) == self.before or not 0 <= cursor[0] < len(rows)
              or not rows[cursor[0]][:cursor[1]].endswith(after)):
            return None
        self.before = (rows, cursor)
        return self.todo.pop(0)[2]

    def nextpoke(self, rows):
        """ADDRESS:BYTES to write to memory now that the screen is ROWS, or
        None."""
        if self.kind() != "poke" or not any(self.todo[0][1] in r for r in rows):
            return None
        return self.todo.pop(0)[2]

    def nextdiskette(self, text):
        """The image to put in drive A now that TEXT has been written, or
        None.  A --diskette does not move the point that AFTER is looked
        for from, so a --type can wait for the same one."""
        if self.kind() != "diskette" or self.todo[0][1] not in text[self.since:]:
            return None
        return self.todo.pop(0)[2]

    def nextserial2(self, text):
        """What to type at COM2 now that TEXT has been written to the
        first serial port, or None.  Like a --diskette, a --type2 does
        not move the point that AFTER is looked for from."""
        if self.kind() != "serial2" or self.todo[0][1] not in text[self.since:]:
            return None
        return (self.todo.pop(0)[2] + "\r").encode("latin-1")

    def nextdisplay(self, text, state):
        """The keys to press now that TEXT has been written and the
        display is in STATE: "" for none, or None if the next --display
        is still waiting.  The --display's AFTER is looked for in what was
        written since the last --type; a --display does not move that
        starting point."""
        if self.kind() != "display" or self.todo[0][1] not in text[self.since:]:
            return None
        want, _, keys = self.todo[0][2].partition(" ")
        if state != want:
            return None
        self.todo.pop(0)
        return keys


def screen(box, attributes=False):
    """The text screen as the display shows it: its rows, and the
    cursor's row and column; and with ATTRIBUTES, its cells' attribute
    bytes too.  The display's start address and the
    cursor's position are read from the CRT controller, and its index
    register is then restored.  The BIOS's data area, which the text
    request uses, is out of date once a system draws its own screens.
    Only its word at 40:63h, the CRT controller's port, is used: 3B4h
    for a monochrome display, with its memory at B0000.

    86Box's Hercules card answers a read of the start address with the
    address it is drawing from at that moment.  Its start address is
    taken to be 0, where the console leaves it on an adapter with memory
    for one screen, as that card has (cons.c)."""
    crtc = int.from_bytes(bytes.fromhex(box.ask("memr %d 2" % 0x463)["data"]), "little")
    mem = 0xB0000 if crtc == 0x3B4 else 0xB8000
    crtc = 0x3B4 if crtc == 0x3B4 else 0x3D4
    index = box.ask("ior %d 1" % crtc)["values"][0]
    regs = []
    for r in (0x0C, 0x0D, 0x0E, 0x0F):
        box.ask("iow %d 1 %d" % (crtc, r))
        regs.append(box.ask("ior %d 1" % (crtc + 1))["values"][0])
    box.ask("iow %d 1 %d" % (crtc, index))
    start = regs[0] << 8 | regs[1]
    if os.environ.get("VIDEO") == "hercules":
        start = 0
    data = bytes.fromhex(box.ask("memr %d %d" % (mem + 2 * start, 25 * 160))["data"])
    rows = [data[i * 160:(i + 1) * 160:2].decode("cp437") for i in range(25)]
    cursor = divmod((regs[2] << 8 | regs[3]) - start, 80)
    return (rows, cursor, data[1::2]) if attributes else (rows, cursor)


def blank(path):
    """Whether the picture in the PNG file PATH is all one colour, as
    the picture of a display that is off is.  The file is as 86Box
    writes it: 8 bits a sample, RGB or RGBA, not interlaced."""
    d = open(path, "rb").read()
    pos, data = 8, b""
    while pos < len(d):
        n, kind = struct.unpack(">I4s", d[pos:pos + 8])
        if kind == b"IHDR":
            w, h, depth, colour, _, _, lace = \
                struct.unpack(">IIBBBBB", d[pos + 8:pos + 8 + n])
        elif kind == b"IDAT":
            data += d[pos + 8:pos + 8 + n]
        pos += n + 12
    if depth != 8 or colour not in (2, 6) or lace:
        sys.exit("%s: not a picture as 86Box writes them" % path)
    size = 3 if colour == 2 else 4
    data = zlib.decompress(data)
    line = 1 + w * size
    zeros = bytes(w * size)
    above = zeros
    for y in range(h):
        kind, row = data[y * line], data[y * line + 1:(y + 1) * line]
        # PNG's filters: each byte was stored less the byte of the pixel
        # to its left (1), of the pixel above (2), their mean (3), or
        # whichever of those two and the pixel above left is nearest to
        # left + above - above left (4).
        if kind == 2 and row == zeros:
            row = above
        elif kind:
            row = bytearray(row)
            for i in range(len(row)):
                left = row[i - size] if i >= size else 0
                up = above[i]
                if kind == 1:
                    guess = left
                elif kind == 2:
                    guess = up
                elif kind == 3:
                    guess = (left + up) // 2
                else:
                    corner = above[i - size] if i >= size else 0
                    near = left + up - corner
                    guess = min((left, up, corner),
                                key=lambda v: abs(near - v))
                row[i] = (row[i] + guess) & 0xFF
            row = bytes(row)
        if row != row[:size] * w or y and row != above:
            return False
        above = row
    return True


def display(box, out):
    """"off" if the VGA's picture and sync are both off, "on" if both
    are on, or "half".  The sequencer's clocking mode register has the
    picture's bit, and the CRT controller's mode control register the
    sync's.  Each index register is restored, as in screen().  With
    another adapter (VIDEO), "off" if the picture 86Box draws is all one
    colour, and "on" if not; the picture is display.png in OUT."""
    if os.environ.get("VIDEO"):
        shot = os.path.join(out, "display.png")
        box.ask("screenshot " + shot)
        return "off" if blank(shot) else "on"
    bits = []
    for port, reg, bit in ((0x3C4, 0x01, 0x20), (0x3D4, 0x17, 0x80)):
        index = box.ask("ior %d 1" % port)["values"][0]
        box.ask("iow %d 1 %d" % (port, reg))
        bits.append(bool(box.ask("ior %d 1" % (port + 1))["values"][0] & bit))
        box.ask("iow %d 1 %d" % (port, index))
    picture_off, sync_on = bits
    if picture_off and not sync_on:
        return "off"
    return "on" if sync_on and not picture_off else "half"


# Set-1 scan codes: the keys of the US layout, and the named ones.
KEYROWS = [("1234567890-=", "!@#$%^&*()_+", 0x02),
           ("qwertyuiop[]", "QWERTYUIOP{}", 0x10),
           ("asdfghjkl;'`", 'ASDFGHJKL:"~', 0x1E),
           ("\\zxcvbnm,./", "|ZXCVBNM<>?", 0x2B)]
NAMEDKEYS = {"Esc": 0x01, "Backspace": 0x0E, "Tab": 0x0F, "Enter": 0x1C,
             "Up": 0x148, "Down": 0x150, "Left": 0x14B, "Right": 0x14D,
             "Home": 0x147, "End": 0x14F, "PgUp": 0x149, "PgDn": 0x151,
             "Ins": 0x152, "Del": 0x153, "F11": 0x57, "F12": 0x58}
NAMEDKEYS.update(("F%d" % n, 0x3A + n) for n in range(1, 11))
MODIFIERS = {"Shift": 0x2A, "Ctrl": 0x1D, "Alt": 0x38}


def keyname(name):
    """The scan codes to hold down for a key named as in {Alt-F2}: any of
    Shift-, Ctrl- and Alt-, then a name in NAMEDKEYS.  Or Shift, Ctrl or
    Alt alone.  None if NAME is not such a name."""
    *mods, key = name.split("-")
    if not mods and key in MODIFIERS:
        return [MODIFIERS[key]]
    if key not in NAMEDKEYS or any(m not in MODIFIERS for m in mods):
        return None
    return [MODIFIERS[m] for m in mods] + [NAMEDKEYS[key]]


def keystrokes(text):
    """TEXT as keys to press, each a list of scan codes held together."""
    out = []
    i = 0
    while i < len(text):
        c = text[i]
        end = text.find("}", i)
        if c == "{" and end > i and keyname(text[i + 1:end]):
            out.append(keyname(text[i + 1:end]))
            i = end + 1
            continue
        i += 1
        codes = {" ": [0x39], "\r": [0x1C], "\t": [0x0F],
                 "\033": [0x01]}.get(c)
        for plain, shifted, first in KEYROWS:
            if c in plain:
                codes = [first + plain.index(c)]
            elif c in shifted:
                codes = [0x2A, first + shifted.index(c)]
            elif "\001" <= c <= "\032" and chr(ord(c) + 96) in plain:
                codes = [0x1D, first + plain.index(chr(ord(c) + 96))]
        if codes is None:
            sys.exit("--key: no key types %r" % c)
        out.append(codes)
    return out


def typekeys(box, text):
    """Type TEXT on the keyboard, then Return, unless TEXT is only a
    key's name in braces."""
    keys = keystrokes(text)
    m = text.startswith("{") and text.endswith("}") and keyname(text[1:-1])
    if not m:
        keys.append([0x1C])
    for codes in keys:
        box.ask("key down " + " ".join("0x%x" % c for c in codes))
        box.ask("key up " + " ".join("0x%x" % c for c in reversed(codes)))


def ended(text):
    """Has the program written all it is going to?"""
    if finished(text) is None:
        return False
    return UNTIL is None or UNTIL in text[text.rfind("@exit "):]


def run_qemu(img, out):
    """Run QEMU, and return what the machine wrote to the serial port,
    why the run ended early or None, and what came over telnet or
    None."""
    args = ["qemu-system-i386", "-M", QEMU, "-m", "16", "-display", "none",
            "-monitor", "none", "-serial", "stdio",
            "-boot", "ac" if img else "c"]
    if not RESETS:
        args.append("-no-reboot")
    if HD:
        args += ["-drive", "format=raw,file=" + HD[0]]
    for i, image in enumerate((img, FD[1] and FD[1][0])):
        if image:
            args += ["-drive", "if=floppy,format=raw,index=%d,file=%s"
                     % (i, image)]
    args += ["-nic", "user,model=ne2k_isa,hostfwd=tcp:127.0.0.1:%d-:23"
             % NET[3] if NET else "none"]
    err = open(os.path.join(out, "qemu.err"), "w")
    p = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=err)
    os.set_blocking(p.stdout.fileno(), False)
    raw = b""
    tel = seen = None
    typist = Typist()
    deadline = time.time() + TIMEOUT
    try:
        while not seen and not ended(raw.decode("latin-1")):
            time.sleep(0.05)
            stopped = p.poll() is not None
            raw += p.stdout.read() or b""
            if stopped or time.time() >= deadline:
                break
            # The keyboard types no faster than this, and a program that
            # is just starting reads the port a character at a time.
            for k in KEY.findall(typist.next(raw.decode("latin-1")) or b""):
                p.stdin.write(k)
                p.stdin.flush()
                time.sleep(0.01)
            if typist.kind() == "telnet" and tel is None:
                try:
                    tel = Telnet(NET[3], TERM)
                except OSError as e:
                    seen = "no telnet connection to port %d: %s\n" % (NET[3], e)
            if tel:
                tel.poll()
                data = typist.nextnet(tel.text)
                if data:
                    tel.send(data)
    except BrokenPipeError:
        seen = "QEMU stopped; see " + err.name
    finally:
        p.kill()
        p.wait()
        err.close()
    if tel:
        tel.close()
    for name, data in (("serial.txt", raw),
                       ("telnet.txt", tel and tel.text.encode("latin-1"))):
        if data is not None:
            with open(os.path.join(out, name), "wb") as f:
                f.write(data)
    return raw.decode("latin-1"), seen, tel.text if tel else None


class Telnet:
    """The host's end of a telnet connection to the machine.  The machine
    may echo and suppress go-ahead.  With TERM, (type, columns, rows), it
    may also have the terminal's type and window size.  Any other option
    it offers, and any it asks for, is refused."""

    IAC, DONT, DO, WONT, WILL, SB, SE = 255, 254, 253, 252, 251, 250, 240
    ECHO, SGA, TTYPE, NAWS = 1, 3, 24, 31
    IS, SEND = 0, 1

    def __init__(self, port, term=None):
        self.term = term
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=10)
        self.sock.setblocking(False)
        self.pending = b""      # a command not yet fully received
        self.text = ""          # what the machine has written
        self.answered = set()   # (command, option) already answered
        self.closed = False

    def poll(self):
        if self.closed:
            return
        try:
            data = self.sock.recv(4096)
        except BlockingIOError:
            return
        except OSError:
            data = b""
        if not data:
            self.closed = True
            self.sock.close()
            return
        buf = self.pending + data
        out = bytearray()
        i = 0
        while i < len(buf):
            if buf[i] != self.IAC:
                out.append(buf[i])
                i += 1
                continue
            if i + 1 >= len(buf):
                break
            cmd = buf[i + 1]
            if cmd == self.IAC:
                out.append(self.IAC)
                i += 2
            elif cmd in (self.DO, self.DONT, self.WILL, self.WONT):
                if i + 2 >= len(buf):
                    break
                opt = buf[i + 2]
                if cmd == self.DO and self.term and opt in (self.TTYPE,
                                                            self.NAWS):
                    if self.answer(self.WILL, opt) and opt == self.NAWS:
                        size = struct.pack(">HH", *self.term[1:])
                        self.sock.sendall(bytes([self.IAC, self.SB, opt]) +
                                          size.replace(b"\xff", b"\xff\xff") +
                                          bytes([self.IAC, self.SE]))
                elif cmd == self.DO:
                    self.answer(self.WONT, opt)
                elif cmd == self.WILL:
                    self.answer(self.DO if opt in (self.ECHO, self.SGA)
                                else self.DONT, opt)
                i += 3
            elif cmd == self.SB:
                end = buf.find(bytes([self.IAC, self.SE]), i)
                if end < 0:
                    break
                if self.term and buf[i + 2:end] == bytes([self.TTYPE, self.SEND]):
                    self.sock.sendall(bytes([self.IAC, self.SB, self.TTYPE, self.IS]) +
                                      self.term[0].encode("latin-1") +
                                      bytes([self.IAC, self.SE]))
                i = end + 2
            else:
                i += 2
        self.pending = buf[i:]
        self.text += out.decode("latin-1")

    def answer(self, cmd, opt):
        """Answer CMD for OPT unless already answered.  Returns whether it
        was answered now."""
        if (cmd, opt) in self.answered:
            return False
        self.answered.add((cmd, opt))
        self.sock.sendall(bytes([self.IAC, cmd, opt]))
        return True

    def send(self, data):
        self.sock.setblocking(True)
        self.sock.sendall(data.replace(b"\xff", b"\xff\xff"))
        self.sock.setblocking(False)

    def close(self):
        if not self.closed:
            self.closed = True
            self.sock.close()


NETCARDS = {"novell_ne1k": "Novell NE1000", "ne1k": "NE1000 Compatible",
            "novell_ne2k": "Novell NE2000", "ne2k": "NE2000 Compatible",
            "ne2k8": "NE2000 Compatible 8-bit", "3c503": "3Com EtherLink II",
            "3c509b": "3Com EtherLink III ISA (3C509B)",
            "3c529": "3Com EtherLink III MCA (3C529)"}
NETPORTS = {"3c503": "300:5", "3c509b": "300:10",
            "3c529": "200:3"}                       # the rest: 300:3


def free_port(proto="tcp"):
    """A host port that nothing uses now, for PROTO, on any interface."""
    s = socket.socket(type=socket.SOCK_DGRAM if proto == "udp"
                      else socket.SOCK_STREAM)
    s.bind(("", 0))
    port = s.getsockname()[1]
    s.close()
    return port


# CPU in the environment picks the machine, and the file that describes
# the machine:
#   286   the IBM PS/2 Model 30 286, the machine the system was first
#         made for;
#   486   the same machine with IBM's 486SLC3 in place of its 286.  It
#         does the same work in less than half the time.  Use it for a
#         test of what the system produces, not of whether a 286 runs
#         the system;
#   fast  the same machine with a 25 MHz 286: for any test except those
#         that time the system;
#   at    a 25 MHz AT clone with 16 MB, the machine a release ships
#         (tools/release.py);
#   486dx an AMI 486 board with 64 MB, more memory than a 286 addresses;
#   m50   the IBM PS/2 Model 50, whose cards are Micro Channel ones: the
#         machine that --net 3c529 uses.  Its IDE disk is on a McIDE.
# Each machine's CMOS memory is the file named for it in 86Box
# (machine = NAME), NAME.nvr, or for its BIOS if the configuration file
# chooses one (bios = NAME).  MEM in the environment, in K, sets how
# much memory the machine has, in place of the configuration file's
# mem_size: 1024 for the least the system runs in.
CPUS = {"286": "86box.cfg", "486": "86box-486.cfg", "fast": "86box-fast.cfg",
        "at": "86box-at.cfg", "486dx": "86box-486dx.cfg",
        "m50": "86box-m50.cfg"}

# VIDEO in the environment puts another display adapter in place of the
# machine's own VGA: "ega", IBM's EGA with its colour monitor (5154);
# "ega-mono", the EGA with IBM's monochrome monitor (5151); "cga", IBM's
# CGA; "mda", IBM's MDA; or "hercules", a Hercules Graphics Card.  "none"
# leaves the machine with no display adapter.  Each value is the card's
# name in 86Box, the EGA's monitor_type, and the display bits of the AT
# clone's CMOS equipment byte (0x14): 0x20 for a CGA with 80 columns, 0x30
# for a monochrome adapter.  The CGA, the MDA and the Hercules card are for
# the AT clone only (CPU=at), whose CMOS memory is set to match.  "none" is
# for the AT clone too, because the PS/2's VGA is part of the machine.  With
# no adapter the clone's BIOS reports an error that nobody can see and
# waits for F1, which the harness presses (run_86box_socket).
#
# The other adapters' registers cannot be read, so with VIDEO --display
# looks at the picture 86Box draws (display()).  86Box's MDA draws its
# picture even when the adapter's mode register turns the picture off, so
# --display cannot see an MDA go off.  With VIDEO, each screen saved in
# screen.txt is also saved as a picture, screen-1.png and so on: what 86Box
# draws, which is not always what the adapter's memory holds.
VIDEOS = {"ega": ("ega", 0x09, 0), "ega-mono": ("ega", 0x5B, 0),
          "cga": ("cga", None, 0x20), "mda": ("mda", None, 0x30),
          "hercules": ("hercules", None, 0x30), "none": ("none", None, 0)}

# FPU=none in the environment takes the 287 out of the PS/2.  The PS/2's
# CMOS memory then says so too: the BIOS looks for the 287 and stops at
# error 162 if the CMOS memory disagrees.  The kernel emulates the 287
# (usr/src/sys/i286/fpsim.c).  FPU=softfloat keeps the 287 and has
# 86Box work out the 287's results to the bit, with its softfloat code,
# as a real 287 does; by default 86Box works them out in the host's
# doubles.


def find_86box():
    for box in (os.environ.get("BOX86"),
                os.path.join(TOP, "toolchain", MAC_86BOX),
                shutil.which("86Box"),
                os.path.join("/Applications", MAC_86BOX)):
        if box and os.path.exists(box):
            return box
    sys.exit("86Box not found; set BOX86 to it, or use EMU=qemu")


def has_automation(box):
    """Whether this 86Box was built with the automation socket.  The
    program file is searched, since asking 86Box is no use: one built
    without the socket answers an option it does not know with a
    dialog."""
    with open(box, "rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        return m.find(b"--automation-hold") >= 0


def has_cards(box):
    """Whether this 86Box has the 8-bit cards of --hd card: besides the
    XT-IDE rev 1 (tests/harness/86box-xtide.patch).  The program file
    is searched for the name of one, as in has_automation."""
    with open(box, "rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        return m.find(b"Lo-tech 8-bit IDE adapter") >= 0


QEMU = os.environ.get("CPU", "pc")      # QEMU's machine, with EMU=qemu
HD = None               # --hd: (image, cylinders, heads, sectors, bus)
HD2 = None              # --hd2: (image, cylinders, heads, sectors, id or type)
HD2CARD = None          # --hd2 card:TYPE: the type
CARDPORT = 0x300        # --hd card:TYPE:PORT: the card's port
# The AT's ST-506 drive types 1 to 14, which every AT BIOS has, as
# (cylinders, heads), with 17 sectors a track.  Also the AT clone's type
# 17, one of those past 14 that its BIOS adds.
# --hd card:TYPE: the cards, in the order 86Box numbers their layouts
# (tests/harness/86box-xtide.patch).
CARDS = ["rev1", "rev2", "xtcf", "lotech"]
MFMTYPES = {1: (306, 4), 2: (615, 4), 3: (615, 6), 4: (940, 8), 5: (940, 6),
            6: (615, 4), 7: (462, 8), 8: (733, 5), 9: (900, 15), 10: (820, 3),
            11: (855, 5), 12: (855, 7), 13: (306, 8), 14: (733, 7),
            17: (977, 5)}
TAPES = []              # --tape: (image, drive, id, write protected)
TAPETYPES = {"viper": 1, "python": 3}   # 86Box's numbers for them
FD = [None, None]       # --fda, --fdb: (image or None, 86Box's name for the
                        #   drive, the BIOS's number for it)
FDTYPES = {1474560: ("35_2hd", 4), 1228800: ("525_2hd", 2),
           368640: ("525_2dd", 1)}


def cmos_setup(nvr, mem, nofpu):
    """Set the PS/2's CMOS memory to describe the diskette drives FD
    gives it, its MEM K of memory and whether it has a 287, as its setup
    program would: the drives' types and how many there are; the memory
    above 1M, which is all but the first 640K, at 0x17 and 0x35, else
    the BIOS stops at error 164; the 287's bit at 0x14; and the
    checksum."""
    d = bytearray(open(nvr, "rb").read())
    if nofpu:
        d[0x14] &= ~0x02
    if FD[0] or FD[1]:
        d[0x10] = (FD[0][2] if FD[0] else d[0x10] >> 4) << 4 | \
            (FD[1][2] if FD[1] else 0)
        d[0x14] = d[0x14] & 0x3F | (0x40 if FD[1] else 0)
    if mem:
        ext = int(mem) - 640
        d[0x17], d[0x18] = ext & 0xFF, ext >> 8
        d[0x35], d[0x36] = ext & 0xFF, ext >> 8
    cmos_crc(d)
    open(nvr, "wb").write(d)


def cmos_crc(d):
    """Set the checksum in a PS/2's CMOS memory D, over bytes 0x10 to 0x31,
    that its BIOS checks."""
    crc = 0xFFFF
    for b in d[0x10:0x32]:
        crc ^= b << 8
        for _ in range(8):
            crc = (crc << 1 ^ 0x1021 if crc & 0x8000 else crc << 1) & 0xFFFF
    d[0x32], d[0x33] = crc >> 8, crc & 0xFF


def cmos_slots(nvr):
    """Set the Model 50's CMOS memory to describe the Micro Channel cards
    the options give it, as its Reference Diskette's automatic
    configuration would: each slot's card ID, 2 bytes, from 0x19, and the
    4 bytes the BIOS writes to the card's registers 2 to 5, from 0x21.
    86Box puts the network card in the first slot and the disk controller
    in the next.  What the registers' bits mean is in each card's adapter
    description file, @ID.ADF."""
    cards = []
    if NET:
        port, irq = NET[1:3]
        cards.append((0x627C, (0x01, 0, (port - 0x200 >> 8) | 3, irq)))
    if HD and HD[4].startswith("scsi"):
        port, irq, dma, _, rom = HD[4].split(":")[1:]
        port, rom = int(port, 16), int(rom, 16)
        cards.append((0x0F1F, (
            0x01 if rom else 0x81,
            port >> 8 | (0x40 if port & 4 else 0) |
            (rom - 0xC0000 >> 14 << 3 if rom else 0),
            0xF8 | int(irq) - 8, 0x30 | int(dma))))
    elif HD:
        cards.append((0x71F1, (0xF1, 0xA8, 0, 0)))  # ROM DC000, 1F0, IRQ 14
    d = bytearray(open(nvr, "rb").read())
    for slot in range(4):
        ident, pos = cards[slot] if slot < len(cards) else (0xFFFF, (1, 0, 0, 0))
        d[0x19 + 2 * slot:0x1B + 2 * slot] = ident.to_bytes(2, "little")
        d[0x21 + 4 * slot:0x25 + 4 * slot] = bytes(pos)
    cmos_crc(d)
    open(nvr, "wb").write(d)


def cmos_disks(nvr, types):
    """Set the AT clone's CMOS memory to give its two ST-506 drives the
    BIOS's drive TYPES, 0 for none, as its setup program would: at 0x12,
    drive 0 in the high four bits, where 15 means that the type is at
    0x19 for drive 0 or 0x1A for drive 1; and the sum of bytes 0x10 to
    0x2D at 0x2E, high byte first, which the BIOS checks."""
    d = bytearray(open(nvr, "rb").read())
    nibbles = [t if t < 15 else 15 for t in types]
    d[0x12] = nibbles[0] << 4 | nibbles[1]
    for unit, t in enumerate(types):
        if t >= 15:
            d[0x19 + unit] = t
    total = sum(d[0x10:0x2E])
    d[0x2E], d[0x2F] = total >> 8, total & 0xFF
    open(nvr, "wb").write(d)


def cmos_video(nvr, bits):
    """Set the AT clone's CMOS memory to say which display adapter the
    machine has, as its setup program would: BITS in bits 4 and 5 of the
    equipment byte at 0x14, and the sum that cmos_disks describes.  The
    BIOS stops at an error if the adapter is not the one named there."""
    d = bytearray(open(nvr, "rb").read())
    d[0x14] = d[0x14] & 0xCF | bits
    total = sum(d[0x10:0x2E])
    d[0x2E], d[0x2F] = total >> 8, total & 0xFF
    open(nvr, "wb").write(d)


def machine_config(img, com1, path=os.path.abspath):
    """The harness's machine as an 86Box configuration, as text.  The
    diskette image IMG, if there is one, is in drive A.  COM1 is set up
    by the configuration lines COM1.  The hard disks, tapes, diskette
    drive B, parallel port and network card are as the options set
    them.  PATH gives the name the configuration uses for each image
    file.  tools/release.py makes the released machine with this
    function."""
    mca = NET and NET[0] == "3c529"
    cpu = os.environ.get("CPU", "m50" if mca else "286")
    if cpu not in CPUS:
        sys.exit("CPU must be one of " + ", ".join(sorted(CPUS)))
    if mca and cpu != "m50":
        sys.exit("--net 3c529: only on the PS/2 Model 50 (CPU=m50)")
    if cpu == "m50" and (NET and not mca or HD2CARD or
                         HD and HD[4].startswith(("mfm", "card:"))):
        sys.exit("CPU=m50: the cards are Micro Channel: --net 3c529, and "
                 "--hd with ide, xtide or scsi")
    cfg = open(os.path.join(HARNESS, CPUS[cpu])).read()
    mem = os.environ.get("MEM")
    if mem:
        if not mem.isdigit() or int(mem) < 1024:
            sys.exit("MEM is the memory in K, 1024 or more")
        cfg = re.sub(r"(?m)^mem_size = \d+$", "mem_size = " + mem, cfg)
    video = os.environ.get("VIDEO")
    if video:
        if video not in VIDEOS:
            sys.exit("VIDEO must be one of " + ", ".join(sorted(VIDEOS)))
        card = re.search(r"(?m)^gfxcard = .*\n", cfg).group(0)
        cfg = cfg.replace(card, "gfxcard = %s\n" % VIDEOS[video][0])
    fpu = os.environ.get("FPU")
    if fpu == "none":
        cfg = re.sub(r"(?m)^fpu_type = .*$", "fpu_type = none", cfg)
    elif fpu == "softfloat":
        cfg = re.sub(r"(?m)^(fpu_type = .*)$", r"\1\nfpu_softfloat = 1", cfg)
    elif fpu:
        sys.exit("FPU must be none or softfloat")
    scsi = HD[4].split(":")[1:] if HD and HD[4].startswith("scsi") else None
    bus = "scsi" if scsi else "mfm" if HD and HD[4].startswith("mfm") \
        else "ide"
    hdc = re.search(r"(?m)^hdc_1 = .*\n", cfg).group(0)
    if cpu == "m50":
        if scsi:
            cfg = cfg.replace(hdc, hdc + "scsicard_1 = aha1640\n")
        elif HD:
            cfg = cfg.replace(hdc, "hdc_1 = ide_mcide\n")
    elif scsi:
        cfg = cfg.replace(hdc, hdc + "scsicard_1 = aha154xcf\n")
    elif HD and HD[4] == "xtide":
        cfg = cfg.replace(hdc, "hdc_1 = xtide_at_ps2_1ch\n")
    elif HD and HD[4].startswith("card:"):
        cfg = cfg.replace(hdc, "hdc_1 = xtide\n")
    elif bus == "mfm":
        cfg = cfg.replace(hdc, "hdc_1 = st506_at\n" +
                          ("hdc_2 = xtide\n" if HD2CARD else ""))
    if FD[0]:
        a = "fdd_01_type = 35_2hd\n"
        assert a in cfg
        cfg = cfg.replace(a, "fdd_01_type = %s\n" % FD[0][1])
    if FD[1]:
        b = "fdd_02_type = none\n"
        assert b in cfg
        cfg = cfg.replace(b, "fdd_02_type = %s\nfdd_02_turbo = 1\n"
                          "fdd_02_fn = %s\n"
                          % (FD[1][1], path(FD[1][0])))
    if MOUSE:
        m = "mouse_type = none\n"
        assert m in cfg
        cfg = cfg.replace(m, "mouse_type = %s\n" % MICE[MOUSE])
    text = [cfg + ("fdd_01_fn = %s\n" % img if img else "")
            + "\n[Ports (COM & LPT)]\n" + com1
            + ("lpt1_device = text_prt\n" if LPT else "")]
    w = text.append
    if HD:
        w("\n[Hard disks]\nhdd_01_parameters = %d, %d, %d, 0, %s\n"
          "hdd_01_fn = %s\n"
          % (HD[3], HD[2], HD[1], bus, path(HD[0])))
        if scsi:
            w("hdd_01_scsi_location = 0:%02d\n" % int(scsi[3]))
        elif bus == "mfm":
            w("hdd_01_mfm_channel = 0\n")
        else:
            w("hdd_01_ide_channel = 0:0\n")
        if HD2:
            w("hdd_02_parameters = %d, %d, %d, 0, %s\n"
              "hdd_02_fn = %s\n"
              % (HD2[3], HD2[2], HD2[1], "ide" if HD2CARD else bus,
                 path(HD2[0])))
            if scsi:
                w("hdd_02_scsi_location = 0:%02d\n" % HD2[4])
            elif HD2CARD:
                w("hdd_02_ide_channel = 0:0\n")
            elif bus == "mfm":
                w("hdd_02_mfm_channel = 1\n")
            else:
                w("hdd_02_ide_channel = 0:1\n")
        if HD[4].startswith("card:") or HD2CARD:
            layout = CARDS.index(HD2CARD or HD[4][5:])
            w("\n[PC/XT XTIDE]\nbase = %04X\nbios = xt\n"
              "bios_addr = %05X\nlayout = %d\n"
              % (CARDPORT if HD[4].startswith("card:") else 0x300,
                 0 if layout else 0xD0000, layout))
        if scsi and cpu != "m50":
            w("\n[Adaptec AHA-154xCF #1]\nbase = %04X\nirq = %d\n"
              "dma = %d\nbios_addr = %05X\n"
              % (int(scsi[0], 16), int(scsi[1]),
                 int(scsi[2]), int(scsi[4], 16)))
        if TAPES:
            w("\n[Other removable devices]\n")
        for n, (image, drive, sid, ro) in enumerate(TAPES, 1):
            w("tape_%02d_parameters = %d, scsi\n"
              "tape_%02d_scsi_location = 0:%02d\n"
              "tape_%02d_image_path = %s\n"
              % (n, TAPETYPES[drive], n, sid, n, path(image)))
            if ro:
                w("tape_%02d_writeprot = 1\n" % n)
    if NET:
        card, port, irq, hostport = NET
        w("\n[Network]\nnet_01_card = %s\nnet_01_net_type = slirp\n\n"
          "[%s #1]\n" % (card, NETCARDS[card]))
        if card not in ("3c509b", "3c529"):
            w("base = %04X\nirq = %d\n" % (port, irq))
        if card == "3c503":
            w("bios_addr = CC000\n")
        w("mac = 12:34:56\n\n"
          "[SLiRP Port Forwarding #1]\n0_protocol = tcp\n"
          "0_external = %d\n0_internal = 23\n" % hostport)
        for n, (proto, inside, outside) in enumerate(FORWARD, 1):
            w("%d_protocol = %s\n%d_external = %d\n%d_internal = %d\n"
              % (n, proto, n, outside, n, inside))
    if video and VIDEOS[video][1]:
        w("\n[IBM EGA]\nmonitor_type = %d\n" % VIDEOS[video][1])
    if MOUSE == "serial":
        w("\n[Microsoft Serial Mouse]\nport = 1\n")
    return "".join(text)


def xub_rom(roms, port):
    """Write into the directory roms, as 86Box finds them there, a copy
    of 86Box's XTIDE Universal BIOS for the rev 1 card that looks for its
    first controller at port, and its control block at port + 8, in place
    of 0x300 and 0x308.  The copy's last byte is adjusted so that its
    bytes still sum to 0, which the BIOS checks."""
    rel = os.path.join("hdd", "xtide", "ide_xt.bin")
    for d in (os.path.expanduser("~/Library/Application Support/"
                                 "net.86Box.86Box/roms"),
              os.path.expanduser("~/Library/Application Support/86Box/roms"),
              os.path.expanduser("~/.local/share/86Box/roms")):
        if os.path.exists(os.path.join(d, rel)):
            rom = bytearray(open(os.path.join(d, rel), "rb").read())
            break
    else:
        sys.exit("card: 86Box's %s not found" % rel)
    at = 78     # the first controller's ports, in XUB 2.1.0's ROMVARS
    if rom[6:12] != b"XUB210" or rom[at:at + 4] != bytes.fromhex("00030803"):
        sys.exit("card: not the Universal BIOS 2.1.0 set to 0x300")
    rom[at:at + 4] = port.to_bytes(2, "little") + (port + 8).to_bytes(2, "little")
    rom[-1] = (rom[-1] - sum(rom)) & 0xFF
    os.makedirs(os.path.join(roms, "hdd", "xtide"))
    with open(os.path.join(roms, rel), "wb") as f:
        f.write(rom)


def start_86box(box, img, out, com1, args=(), env=None):
    """Start 86Box on a copy of the harness's machine (machine_config).
    Returns the process and the machine's directory."""
    vm = os.path.join(out, "86box")
    shutil.rmtree(vm, ignore_errors=True)
    os.makedirs(os.path.join(vm, "nvr"))
    cfg = machine_config(img, com1)
    with open(os.path.join(vm, "86box.cfg"), "w") as f:
        f.write(cfg)
    # The machine's own section has its BIOS.  An XT-IDE card's section has
    # a line for the card's BIOS too.
    nvr = (re.search(r"(?m)^\[IBM PS/2 [^]]*\]\nbios = (\S+)", cfg) or
           re.search(r"(?m)^machine = (\S+)", cfg)).group(1) + ".nvr"
    if os.path.exists(os.path.join(HARNESS, nvr)):
        shutil.copy(os.path.join(HARNESS, nvr), os.path.join(vm, "nvr"))
    mem = os.environ.get("MEM")
    nofpu = os.environ.get("FPU") == "none"
    if nvr == "ibmps2_m50z.nvr":
        cmos_slots(os.path.join(vm, "nvr", nvr))
    if nvr in ("ibmps2_m30_286.nvr", "ibmps2_m50z.nvr"):
        if FD[0] or FD[1] or mem or nofpu:
            cmos_setup(os.path.join(vm, "nvr", nvr), mem, nofpu)
    elif FD[1] or mem or nofpu or FD[0] and FD[0][2] != 4:
        sys.exit("--fdb, MEM, FPU and a 1.2 MB --fda: only the PS/2's "
                 "CMOS memory can be set for them")
    if HD and HD[4].startswith("mfm:"):
        if nvr != "gw286ct.nvr":
            sys.exit("mfm: only on the AT clone (CPU=at)")
        types = [int(t) for t in HD[4].split(":")[1:]] + [0]
        cmos_disks(os.path.join(vm, "nvr", nvr),
                   (types[0], HD2[4] if HD2 and not HD2CARD else types[1]))
    video = VIDEOS.get(os.environ.get("VIDEO"))
    if video and video[2]:
        if nvr != "gw286ct.nvr":
            sys.exit("VIDEO=%s: only on the AT clone (CPU=at)"
                     % os.environ["VIDEO"])
        cmos_video(os.path.join(vm, "nvr", nvr), video[2])
    roms = []
    if HD and HD[4] == "card:rev1" and CARDPORT != 0x300:
        xub_rom(os.path.join(vm, "roms"), CARDPORT)
        roms = ["-R", os.path.join(vm, "roms")]
    with open(os.path.join(vm, "86box.out"), "w") as o:
        p = subprocess.Popen([box, "-N", "-P", vm, "-L", os.path.join(vm, "86box.log")]
                             + roms + list(args), env=env, stdout=o,
                             stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
    return p, vm


class SlipMirror:
    """The far end of --slip's line: takes the SLIP frames the machine
    sends and gives back each IP packet with its addresses swapped."""
    END, ESC, ESC_END, ESC_ESC = 0xc0, 0xdb, 0xdc, 0xdd

    def __init__(self):
        self.frame = bytearray()
        self.escaped = False
        self.back = 0           # packets sent back
        self.bad = 0            # frames that were not IP, or escaped wrong

    def take(self, data):
        """Take what the machine sent.  Returns what goes back to it."""
        out = bytearray()
        for c in data:
            if self.escaped:
                self.escaped = False
                if c not in (self.ESC_END, self.ESC_ESC):
                    self.bad += 1
                    self.frame = None
                elif self.frame is not None:
                    self.frame.append(self.END if c == self.ESC_END else self.ESC)
            elif c == self.ESC:
                self.escaped = True
            elif c == self.END:
                f = self.frame
                if f is None or (f and (len(f) < 20 or f[0] >> 4 != 4)):
                    self.bad += 1
                elif f:
                    f[12:16], f[16:20] = f[16:20], f[12:16]
                    out.append(self.END)
                    for b in f:
                        if b == self.END:
                            out += bytes((self.ESC, self.ESC_END))
                        elif b == self.ESC:
                            out += bytes((self.ESC, self.ESC_ESC))
                        else:
                            out.append(b)
                    out.append(self.END)
                    self.back += 1
                self.frame = bytearray()
            elif self.frame is not None:
                self.frame.append(c)
        return bytes(out)


class Automation:
    """86Box's automation socket: a request is a line of words and the
    reply a line of JSON.  doc/specifications/automation.md in 86Box's
    source describes the requests."""

    def __init__(self, path, proc):
        deadline = time.time() + 30
        while True:
            self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            try:
                self.sock.connect(path)
                break
            except OSError:
                self.sock.close()
                if proc.poll() is not None or time.time() > deadline:
                    raise EOFError
                time.sleep(0.05)
        self.sock.settimeout(300)
        self.file = self.sock.makefile("r", encoding="latin-1", newline="\n")

    def ask(self, line):
        self.sock.sendall(line.encode("latin-1") + b"\n")
        reply = self.file.readline()
        if not reply:
            raise EOFError
        reply = json.loads(reply)
        if not reply["ok"]:
            raise RuntimeError("86Box: %s: %s" % (line, reply["error"]))
        return reply

    def close(self):
        self.file.close()
        self.sock.close()


VECTORS = {0: "divide error", 1: "debug trap", 2: "NMI", 5: "bound range",
           6: "invalid opcode", 7: "no coprocessor", 8: "double fault",
           9: "coprocessor segment overrun", 10: "invalid TSS",
           11: "segment not present", 12: "stack fault",
           13: "general protection", 16: "coprocessor error"}


def events(box, since):
    """The exceptions the processor took and its resets, from position
    SINCE on, and the position after them.  The events are None from an
    86Box without the exceptions request, which 86Box's own source does
    not have."""
    try:
        r = box.ask("exceptions %d" % since)
    except RuntimeError:
        return None, since
    return r["events"], r["next"]


def bios_move(e):
    """Is this reset the BIOS's own way back to real mode, after moving a
    block of extended memory for a program (INT 15h, AH = 87h)?  A 286
    has no other way back.  The BIOS resets from the code segment that
    the call has it set up: the fifth descriptor of the caller's table.
    The PS/2's BIOS resets through the keyboard controller, the AT clone's
    through port 92h."""
    return e["cs"] == 0x20 and e.get("source") in ("kbc", "port92")


def describe(box, mark):
    """Describe what can be seen of a machine that gave no result.  MARK
    is where the program's events start, or None."""
    lines = []
    try:
        box.ask("text")         # which fails in a graphics mode
        rows = [row.replace("\0", " ").rstrip() for row in screen(box)[0]]
        rows = ["  | " + row for row in rows if row]
        lines += ["its screen, less blank lines:"] + rows if rows else ["its screen is blank"]
    except RuntimeError:
        lines.append("its screen is in a graphics mode")
    r = box.ask("regs")
    lines.append("executing at %04x:%04x, in %s mode"
                 % (r["cs"], r["eip"], "protected" if r["cr0"] & 1 else "real"))
    evs = events(box, mark)[0] if mark is not None else None
    if evs:
        lines.append("the program's last exceptions and resets:")
    runs = []           # [line, times, ms] for each run of the same event
    for e in evs or []:
        if e["type"] == "reset":
            what = "reset (%s)" % e["source"]
        else:
            what = "%d, %s" % (e["vector"], VECTORS.get(e["vector"], "?"))
            if "error" in e:
                what += ", error %04x" % e["error"]
            if "during" in e:
                what += ", delivering %d" % e["during"]
        what = "at %04x:%04x  %s" % (e["cs"], e["eip"], what)
        if runs and runs[-1][0] == what:
            runs[-1][1] += 1
        else:
            runs.append([what, 1, e["ms"]])
    for what, times, ms in runs[-12:]:
        lines.append("  %8.3f s  %s%s" % (ms / 1000, what, (", %d times%s" % (times, " or more" if times >= 256 else "")) if times > 1 else ""))
    return "\n".join(lines)


def run_86box_socket(box, img, out):
    # The socket's path must fit in a sockaddr_un.  A path in OUT may not.
    tmp = tempfile.mkdtemp(prefix="86box")
    path = os.path.join(tmp, "s")
    env = dict(os.environ)
    env.setdefault("QT_QPA_PLATFORM", "offscreen")      # no window
    # Held (--automation-hold), the machine runs only when asked to, and
    # then unpaced.
    p, vm = start_86box(box, img, out, "serial1_device = automation\n"
                        + ("serial2_device = automation\n" if SLIP or COM2 else ""),
                        ["--automation", "unix:" + path, "--automation-hold"], env)
    mirror = SlipMirror() if SLIP else None
    raw = b""
    raw2 = b""              # what the machine wrote to COM2, for --com2
    # serial.txt grows as the machine writes, so that a run of hours
    # can be read while it goes on.  run_86box writes the whole of it
    # again at the end.
    live = open(os.path.join(out, "serial.txt"), "wb")
    seen = None
    tel = None
    typist = None
    try:
        auto = Automation(path, p)
        # The BIOS has finished with its own exceptions and resets once
        # the boot sector is in memory at 0:7C00.  86Box's "wait mem"
        # request looks for the boot sector's first 16 bytes there,
        # between slices of a millisecond.  On a hard disk with a
        # partition table, the first sector is mbr.s, which reads the
        # system's boot block over itself, and on a fast machine mbr.s
        # is overwritten before 86Box looks.  So with a partition table,
        # the sector looked for is the boot block, the first sector of
        # the active partition.  The boot block stays at 0:7C00 until
        # /boot's loading overwrites it.
        with open(img or HD[0], "rb") as f:
            first = f.read(512)
            if not img and first[510:] == b"\x55\xaa" and first[446] == 0x80:
                f.seek(struct.unpack_from("<L", first, 454)[0] * 512)
                first = f.read(512)
        boot = first[:16].hex()
        typist = Typist()
        screens = open(os.path.join(out, "screen.txt"), "w", encoding="utf-8")
        cells = open(os.path.join(out, "cells.txt"), "w")
        shots = []
        def keep(rows):
            screens.write("".join(r.rstrip() + "\n" for r in rows) + "=" * 80 + "\n")
            if os.environ.get("VIDEO"):
                shots.append(os.path.join(out, "screen-%d.png" % (len(shots) + 1)))
                auto.ask("screenshot " + shots[-1])
        # Until the boot sector is loaded, the machine runs a slice at a
        # time, because one wait as long as TIMEOUT would outlast the
        # socket's own time limit (Automation).  A --key may answer the
        # BIOS before the BIOS loads the boot sector, such as a prompt to
        # press F1 after an error.  While a --key is waiting, the slices
        # are short, and the harness reads the screen between them.  With
        # no display adapter, the BIOS waits for F1 where the screen would
        # say so, and F1 is pressed after each slice.
        blind = os.environ.get("VIDEO") == "none"
        limit = auto.ask("status")["ms"] + TIMEOUT * 1000
        while True:
            now = auto.ask("status")["ms"]
            ms = max(1, min(limit - now, 500 if typist.kind() == "key"
                            else 5000 if blind else 10000))
            loaded = auto.ask("wait mem %d 0x7c00 %s" % (ms, boot))["matched"]
            if loaded or now + ms >= limit:
                break
            if blind:
                typekeys(auto, "{F1}")
            if typist.kind() != "key":
                continue
            rows, cursor = screen(auto)
            text = typist.nextkey(rows, cursor)
            if text is not None:
                keep(rows)
                typekeys(auto, text)
        if loaded:
            mark = scan = events(auto, 1 << 62)[1]
        else:
            mark = None
            seen = ("the BIOS did not load the %s\n" % ("diskette" if img else "disk")
                    + describe(auto, None))
        pos = 0
        marks = []              # (emulated ms, where in the output)
        markpos = 0
        sampler = None
        if PROFILE:
            sys.path.insert(0, os.path.join(TOP, "tools"))
            import kprof
            sampler = kprof.Sampler(auto.ask, PROFILE[0], os.path.join(out, "profile.txt"))
            spread = random.Random(1)
        now = sample = auto.ask("status")["ms"]     # when the next one is due

        def advance(ms):
            """Run the machine for MS of emulated time, a sample's worth
            at a time if it is being profiled, and record each MARK
            written.  Returns the emulated time."""
            nonlocal now, markpos, sample
            end = now + ms
            while now < end:
                if sampler and sample <= now:
                    sample = now + spread.randint(1, 2 * PROFILE[1] - 1)
                n = (min(end, sample) if sampler else end) - now
                if MARK:
                    r = auto.ask("wait serial %d 1 %d %s" % (n, markpos, MARK))
                    if r["matched"]:
                        marks.append((r["ms"], r["at"]))
                        markpos = r["at"] + len(MARK)
                else:
                    r = auto.ask("step %d" % n)
                now = r["ms"]
                if sampler and now >= sample:
                    sampler.sample(now)
            return now
        if any(t[0] == "host" for t in TYPE):
            open(os.path.join(out, "host.txt"), "w").close()
        resets = RESETS
        booting = None          # where the serial output was at a reset
        slippos = 0
        while not seen and not ended(raw.decode("latin-1")):
            # A packet on the SLIP line comes back within 20 ms.
            late = advance(20 if mirror else 200) >= TIMEOUT * 1000
            r = auto.ask("serial read 1 %d" % pos)
            raw += bytes.fromhex(r["data"])
            pos = r["next"]
            if r["data"]:
                live.write(bytes.fromhex(r["data"]))
                live.flush()
            if mirror:
                r = auto.ask("serial read 2 %d" % slippos)
                slippos = r["next"]
                back = mirror.take(bytes.fromhex(r["data"]))
                if back:
                    auto.ask("serial write 2 %s" % back.hex())
            if COM2:
                r = auto.ask("serial read 2 %d" % slippos)
                slippos = r["next"]
                raw2 += bytes.fromhex(r["data"])
                for c in typist.nextserial2(raw.decode("latin-1")) or b"":
                    auto.ask("serial write 2 %02x" % c)
                    advance(20)
            seen = typist.nexthost(raw.decode("latin-1"), out)
            if seen:
                seen += describe(auto, mark)
                break
            image = typist.nextdiskette(raw.decode("latin-1"))
            if image is not None:
                auto.ask("fdd eject 0")
                advance(1000)
                if image != "none":
                    auto.ask("fdd load 0 " + os.path.abspath(image))
            # Type a character at a time, as a slow typist would: the
            # program reading it may echo each one through the BIOS.
            for k in KEY.findall(typist.next(raw.decode("latin-1")) or b""):
                auto.ask("serial write 1 %s" % k.hex())
                advance(20)
            if typist.kind() in ("key", "mouse"):
                kind = typist.kind()
                rows, cursor = screen(auto)
                text = typist.nextkey(rows, cursor)
                if text is not None:
                    keep(rows)
                    if kind == "key":
                        typekeys(auto, text)
                    for move in text.split() if kind == "mouse" else ():
                        dx, dy, b, *ms = (int(n) for n in move.split(","))
                        auto.ask("mouse %d %d %d" % (dx, dy, b))
                        advance(ms[0] if ms else 100)
            if typist.kind() == "cells":
                rows, cursor, attrs = screen(auto, True)
                label = typist.nextcells(rows, cursor)
                if label is not None:
                    cells.write("cells %s %d\n" % (label, sum(1 for a in attrs if a & 0x70)))
                    cells.flush()
            if typist.kind() == "poke":
                poke = typist.nextpoke(screen(auto)[0])
                if poke:
                    addr, data = poke.split(":")
                    auto.ask("memw 0x%s %s" % (addr, data))
            if typist.kind() == "display":
                keys = typist.nextdisplay(raw.decode("latin-1"), display(auto, out))
                if keys:
                    typekeys(auto, keys)
            if typist.kind() == "telnet" and tel is None:
                try:
                    tel = Telnet(NET[3], TERM)
                except OSError as e:
                    seen = "no telnet connection to port %d: %s\n" % (NET[3], e)
            if tel:
                tel.poll()
                data = typist.nextnet(tel.text)
                if data:
                    tel.send(data)
            evs, scan = events(auto, scan)
            if booting is not None:
                if len(raw) > booting:
                    booting, mark = None, scan
                evs = None
            if any(e["type"] == "reset" and not bios_move(e) for e in evs or []):
                if resets:
                    resets -= 1
                    # The serial port is still sending the last of what
                    # was written before the reset.  Wait until it is
                    # sent, so that it is not taken for the new start's.
                    advance(50)
                    r = auto.ask("serial read 1 %d" % pos)
                    raw += bytes.fromhex(r["data"])
                    pos = r["next"]
                    live.write(bytes.fromhex(r["data"]))
                    live.flush()
                    booting = len(raw)
                else:
                    seen = "the machine was reset\n" + describe(auto, mark)
            elif late:
                seen = describe(auto, mark)
        if COM2:
            r = auto.ask("serial read 2 %d" % slippos)
            raw2 += bytes.fromhex(r["data"])
            with open(os.path.join(out, "serial2.txt"), "wb") as f:
                f.write(raw2)
        if typist.before is not None:
            keep(screen(auto)[0])
        screens.close()
        cells.close()
        if sampler:
            sampler.close()
        if MARK:
            # Read what the machine wrote since the last read.
            r = auto.ask("serial read 1 %d" % pos)
            raw += bytes.fromhex(r["data"])
            with open(os.path.join(out, "marks.txt"), "w") as f:
                for ms, at in marks:
                    line = raw[raw.rfind(b"\n", 0, at) + 1:at].decode("latin-1")
                    f.write("%d %d %s\n" % (ms, at, line.replace("\r", "")))
        if STACKS:
            sys.path.insert(0, os.path.join(TOP, "tools"))
            import kstack
            try:
                said = kstack.report(auto.ask, STACKS)
            except (OSError, KeyError, ValueError) as e:
                said = "%s: %s\n" % (STACKS, e)
            with open(os.path.join(out, "stacks.txt"), "w") as f:
                f.write(said)
        auto.ask("quit")
        auto.close()
    except (EOFError, OSError):
        seen = "86Box stopped or did not answer; see " + os.path.join(vm, "86box.out")
    finally:
        try:
            p.wait(10)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
        shutil.rmtree(tmp, ignore_errors=True)
        live.close()
        if typist and typist.command:
            typist.command.kill()
            typist.command.wait()
    if tel:
        tel.poll()
        tel.close()
    if mirror:
        global SLIPSAID
        SLIPSAID = ("%d packets sent back, %d frames not IP or escaped wrong\n"
                    % (mirror.back, mirror.bad))
    return raw.decode("latin-1"), seen, tel.text if tel else None


def run_86box_pty(box, img, out):
    if any(t[0] in ("key", "telnet", "display", "poke", "mouse", "cells", "host") for t in TYPE):
        sys.exit("--key, --telnet, --display, --poke, --point, --cells and --host need an 86Box with the automation socket")
    if MARK or PROFILE:
        sys.exit("--mark and --profile need an 86Box with the automation socket")
    p, vm = start_86box(box, img, out,
                        "serial1_passthrough_enabled = 1\n\n"
                        "[Serial Passthrough Device #1]\nmode = 0\n"
                        "baudrate = 9600\ndata_bits = 8\nstop_bits = 1\n")
    boxout = os.path.join(vm, "86box.out")
    text = ""
    fd = None
    deadline = time.time() + TIMEOUT
    try:
        pty = None
        while pty is None and time.time() < deadline and p.poll() is None:
            time.sleep(0.2)
            for line in open(boxout, errors="replace"):
                if "Slave side is " in line:
                    pty = line.split("Slave side is ")[1].split()[0]
        if pty is None:
            sys.exit("86Box did not report a serial pseudo-terminal; see " + boxout)
        fd = os.open(pty, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        attr = termios.tcgetattr(fd)
        attr[0] = attr[1] = attr[3] = 0          # raw: no translation, no echo
        attr[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        termios.tcsetattr(fd, termios.TCSANOW, attr)
        raw = b""
        typist = Typist()
        while time.time() < deadline and p.poll() is None:
            try:
                chunk = os.read(fd, 4096)
            except BlockingIOError:
                chunk = b""
            if not chunk:
                time.sleep(0.05)
                continue
            raw += chunk
            text = raw.decode("latin-1")
            for k in KEY.findall(typist.next(text) or b""):
                os.write(fd, k)
                time.sleep(0.05)
            if ended(text):
                break
        text = raw.decode("latin-1")
    finally:
        if fd is not None:
            os.close(fd)
        p.send_signal(signal.SIGKILL)       # 86Box ignores SIGTERM
        p.wait()
    return text, None, None


def run_86box(img, out):
    box = find_86box()
    run = run_86box_socket if has_automation(box) else run_86box_pty
    if COM2 and run is run_86box_pty:
        sys.exit("--com2: needs 86Box with the automation socket")
    if SLIP and run is run_86box_pty:
        sys.exit("--slip: needs 86Box with the automation socket")
    text, seen, teltext = run(box, img, out)
    with open(os.path.join(out, "serial.txt"), "w", newline="") as f:
        f.write(text)
    if teltext is not None:
        with open(os.path.join(out, "telnet.txt"), "w", newline="") as f:
            f.write(teltext)
    if LPT:
        # A file for each time the printer was reset, named by the time.
        d = os.path.join(out, "86box", "printer")
        files = sorted(os.listdir(d)) if os.path.isdir(d) else []
        with open(os.path.join(out, "printed.txt"), "wb") as f:
            f.write(b"\f".join(open(os.path.join(d, n), "rb").read()
                                for n in files))
    return text, seen, teltext


def main():
    global HD, HD2, HD2CARD, CARDPORT, UNTIL, END, RESETS, NET, SLIP, COM2, LPT, TERM, MARK
    global PROFILE
    global TAPES, MOUSE
    emu = os.environ.get("EMU", "86box")
    if emu not in ("86box", "qemu"):
        sys.exit("EMU must be 86box or qemu")
    if emu == "qemu" and QEMU not in ("pc", "isapc"):
        sys.exit("CPU must be pc or isapc with EMU=qemu")
    if sys.argv[1:] == ["--cards"]:
        print(" ".join(CARDS if has_cards(find_86box()) else CARDS[:1]))
        return
    if len(sys.argv) > 2 and sys.argv[1] == "--hd":
        try:
            image, c, h, s, bus = (sys.argv[2] + ",ide").split(",")[:5]
            HD = (image, int(c), int(h), int(s), bus)
            if bus.startswith("mfm:"):
                types = [int(t) for t in bus.split(":")[1:]]
                if len(types) > 2 or not all(t in MFMTYPES for t in types):
                    raise ValueError
                if MFMTYPES[types[0]] != HD[1:3] or HD[3] != 17:
                    sys.exit("--hd: the geometry is not that of "
                             "drive type %d" % types[0])
            elif bus.startswith("card:"):
                w = bus.split(":")
                if len(w) == 3:
                    CARDPORT = int(w[2], 16)
                    if not 0x200 <= CARDPORT <= 0x3F0 or CARDPORT & 0xF:
                        raise ValueError
                    bus = ":".join(w[:2])
                    HD = HD[:4] + (bus,)
                if len(w) not in (2, 3) or bus[5:] not in CARDS:
                    raise ValueError
                if bus != "card:rev1" and not has_cards(find_86box()):
                    sys.exit("--hd: this 86Box has only the rev1 card")
            elif bus not in ("ide", "xtide") and (
                    bus.count(":") != 5 or not bus.startswith("scsi:")):
                raise ValueError
        except ValueError:
            sys.exit(__doc__)
        if emu == "qemu" and bus != "ide":
            sys.exit("--hd: in QEMU the disk is on the AT disk controller")
        if os.path.getsize(image) != HD[1] * HD[2] * HD[3] * 512:
            sys.exit("--hd: needs an image of the size its geometry gives")
        del sys.argv[1:3]
    if len(sys.argv) > 2 and sys.argv[1] == "--hd2":
        try:
            w = sys.argv[2].split(",")
            if len(w) not in (4, 5):
                raise ValueError
            image, c, h, s = w[:4]
            scsi = HD and HD[4].startswith("scsi")
            mfm = HD and HD[4].startswith("mfm")
            if len(w) == 5 and w[4].startswith("card:"):
                HD2CARD = w[4][5:]
                if HD2CARD not in CARDS:
                    raise ValueError
                if HD2CARD != "rev1" and not has_cards(find_86box()):
                    sys.exit("--hd2: this 86Box has only the rev1 card")
                del w[4]
            sid = int(w[4]) if len(w) == 5 else \
                int(HD[4].split(":")[4]) + 1 if scsi else None
            HD2 = (image, int(c), int(h), int(s), sid)
        except ValueError:
            sys.exit(__doc__)
        if emu != "86box" or not HD or (sid is None) == bool(scsi or mfm and not HD2CARD) or \
                HD2CARD and not mfm or \
                mfm and HD[4].count(":") > 1 or scsi and (
                not 0 <= sid <= 6 or sid == int(HD[4].split(":")[4])) or \
                mfm and not HD2CARD and (
                MFMTYPES.get(sid) != HD2[1:3] or HD2[3] != 17) or \
                os.path.getsize(image) != HD2[1] * HD2[2] * HD2[3] * 512:
            sys.exit("--hd2: needs 86Box, --hd on the AT disk controller or the "
                     "Adaptec, an id only with the Adaptec, a drive type "
                     "or a card only with the WD1003, a type whose "
                     "geometry is the disk's and is not given in --hd "
                     "too, and an image of the size its geometry gives")
        del sys.argv[1:3]
    while len(sys.argv) > 2 and sys.argv[1] == "--tape":
        try:
            w = sys.argv[2].split(",")
            if len(w) not in (3, 4) or len(w) == 4 and w[3] != "ro":
                raise ValueError
            TAPES.append((w[0], w[1], int(w[2]), len(w) == 4))
        except ValueError:
            sys.exit(__doc__)
        used = [int(HD[4].split(":")[4])] if HD and \
            HD[4].startswith("scsi") else []
        if HD2 and used:
            used.append(HD2[4])
        used += [t[2] for t in TAPES[:-1]]
        if not used or len(TAPES) > 4 or w[1] not in TAPETYPES or \
                not 0 <= int(w[2]) <= 6 or int(w[2]) in used or \
                not os.path.isfile(w[0]):
            sys.exit("--tape: needs --hd on the Adaptec, a drive of %s, a "
                     "free id from 0 to 6, and the image there; four at "
                     "most" % " or ".join(sorted(TAPETYPES)))
        del sys.argv[1:3]
    for i, opt in enumerate(("--fda", "--fdb")):
        if len(sys.argv) > 2 and sys.argv[1] == opt:
            image, _, drive = sys.argv[2].partition(",")
            size = int(drive or image != "none" and os.path.getsize(image))
            if size not in FDTYPES or emu == "qemu" and drive or \
                    image == "none" and opt == "--fdb":
                sys.exit("%s: needs an image, or in 86Box a drive, of "
                         "1474560, 1228800 or 368640 bytes" % opt)
            FD[i] = (None if image == "none" else image,) + FDTYPES[size]
            del sys.argv[1:3]
    if len(sys.argv) > 2 and sys.argv[1] == "--until":
        UNTIL = sys.argv[2]
        del sys.argv[1:3]
    if len(sys.argv) > 2 and sys.argv[1] == "--end":
        END = sys.argv[2]
        del sys.argv[1:3]
    if len(sys.argv) > 2 and sys.argv[1] == "--resets":
        try:
            RESETS = int(sys.argv[2])
        except ValueError:
            sys.exit(__doc__)
        del sys.argv[1:3]
    if len(sys.argv) > 2 and sys.argv[1] == "--net":
        try:
            card = sys.argv[2].split(":")[0]
            port, irq = (sys.argv[2] + ":" + NETPORTS.get(card, "300:3")
                         ).split(":")[1:3]
            if card not in (NETCARDS if emu == "86box" else ("ne2k_isa",)):
                raise ValueError
            NET = (card, int(port, 16), int(irq), free_port())
        except ValueError:
            sys.exit(__doc__)
        if card == "3c509b" and NET[1:3] != (0x300, 10):
            sys.exit("--net 3c509b: its EEPROM gives 300 and 10")
        if card == "3c529" and (not 0x200 <= NET[1] <= 0x4E00 or
                                NET[1] & 0x3FF != 0x200 or
                                NET[2] not in (3, 5, 7, 9, 10, 11, 12, 15)):
            sys.exit("--net 3c529: PORT is 200 to 4E00 in steps of 400, and "
                     "IRQ is 3, 5, 7, 9, 10, 11, 12 or 15")
        del sys.argv[1:3]
    while len(sys.argv) > 2 and sys.argv[1] == "--forward":
        port, _, proto = sys.argv[2].partition("/")
        if emu != "86box" or not NET or not port.isdigit() or \
                proto not in ("", "tcp", "udp"):
            sys.exit("--forward: needs 86Box, --net, and PORT or PORT/udp")
        proto = proto or "tcp"
        FORWARD.append((proto, int(port), free_port(proto)))
        del sys.argv[1:3]
    if len(sys.argv) > 1 and sys.argv[1] == "--slip":
        if emu != "86box":
            sys.exit("--slip: needs 86Box")
        SLIP = True
        del sys.argv[1]
    if len(sys.argv) > 1 and sys.argv[1] == "--com2":
        if emu != "86box" or SLIP:
            sys.exit("--com2: needs 86Box, and COM2 is not also --slip's")
        COM2 = True
        del sys.argv[1]
    if len(sys.argv) > 1 and sys.argv[1] == "--lpt":
        if emu != "86box":
            sys.exit("--lpt: needs 86Box")
        LPT = True
        del sys.argv[1]
    if len(sys.argv) > 2 and sys.argv[1] == "--mouse":
        if emu != "86box" or sys.argv[2] not in MICE:
            sys.exit("--mouse: needs 86Box, and one of "
                     + ", ".join(sorted(MICE)))
        if sys.argv[2] == "serial" and (SLIP or COM2):
            sys.exit("--mouse serial: COM2 is --slip's or --com2's")
        MOUSE = sys.argv[2]
        del sys.argv[1:3]
    if len(sys.argv) > 2 and sys.argv[1] == "--term":
        try:
            name, size = sys.argv[2].rsplit(":", 1)
            cols, rows = size.split("x")
            TERM = (name, int(cols), int(rows))
        except ValueError:
            sys.exit(__doc__)
        if not NET:
            sys.exit("--term: needs --net")
        del sys.argv[1:3]
    if len(sys.argv) > 2 and sys.argv[1] == "--mark":
        MARK = sys.argv[2]
        del sys.argv[1:3]
    if len(sys.argv) > 2 and sys.argv[1] == "--profile":
        try:
            kernel, _, ms = sys.argv[2].partition(":")
            PROFILE = (kernel, int(ms or "5"))
            if PROFILE[1] < 1:
                raise ValueError
        except ValueError:
            sys.exit(__doc__)
        del sys.argv[1:3]
    if (MARK or PROFILE) and emu != "86box":
        sys.exit("--mark and --profile: need 86Box")
    kinds = {"--type": "serial", "--key": "key", "--telnet": "telnet",
             "--display": "display", "--poke": "poke", "--point": "mouse",
             "--cells": "cells", "--diskette": "diskette",
             "--type2": "serial2", "--host": "host"}
    while len(sys.argv) > 3 and sys.argv[1] in kinds:
        if sys.argv[1] == "--telnet" and not NET:
            sys.exit("--telnet: needs --net")
        if emu == "qemu" and sys.argv[1] not in ("--type", "--telnet"):
            sys.exit(sys.argv[1] + ": needs 86Box")
        if sys.argv[1] == "--type2" and not COM2:
            sys.exit("--type2: needs --com2")
        if sys.argv[1] == "--diskette" and not (
                FD[0] and (sys.argv[3] == "none" or os.path.isfile(sys.argv[3]))):
            sys.exit("--diskette: needs --fda, and the image there")
        TYPE.append([kinds[sys.argv[1]]] + sys.argv[2:4])
        del sys.argv[1:4]
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    if sys.argv[1] == "--boot":
        if len(sys.argv) not in (4, 5) and not (
                len(sys.argv) == 3 and (HD or FD[0] and FD[0][0])) or \
                len(sys.argv) > 3 and FD[0]:
            sys.exit(__doc__)
        name = sys.argv[2]
        out = os.path.join(TOP, "obj", "tests", name)
        os.makedirs(out, exist_ok=True)
        img = os.path.abspath(FD[0][0]) if FD[0] and FD[0][0] else None
        if len(sys.argv) > 3:
            img = os.path.join(out, name + ".img")
            mkfd(sys.argv[3], img, out,
                 *(["--rd", sys.argv[4]] if len(sys.argv) == 5 else []))
    else:
        name, sources = sys.argv[1], sys.argv[2:]
        out = os.path.join(TOP, "obj", "tests", name)
        os.makedirs(out, exist_ok=True)
        img = build(name, sources, out)
    # The program's output, and what the emulator can tell of a failure.
    text, seen, teltext = (run_86box(img, out) if emu == "86box"
                           else run_qemu(img, out))
    sys.stdout.write(text.replace("\r", ""))
    if teltext is not None:
        sys.stdout.write("\ntelnet:\n" + teltext.replace("\r", ""))
    if SLIPSAID is not None:
        sys.stdout.write("\nslip:\n" + SLIPSAID)
    sys.stdout.flush()
    if seen:
        print("\n" + seen, file=sys.stderr)
    status = finished(text)
    if status is None:
        sys.exit("\n%s: no result on %s (the limit is %d seconds)" % (name, emu, TIMEOUT))
    if not ended(text):
        sys.exit("\n%s: gave its result on %s, but never wrote \"%s\"" % (name, emu, UNTIL))
    print("%s: program returned %d on %s" % (name, status, emu))
    sys.exit(0 if status == 0 else 1)


if __name__ == "__main__":
    main()
