# The network

2.11BSD's networking runs in a separate address space on the PDP-11.
This page explains how the same code runs beside the kernel on the 286,
and what the Ethernet and SLIP drivers do. Read it before you change the
network code or one of its drivers. The manual pages
[ne(4)](../usr/src/man/man4/ne.4), [ec(4)](../usr/src/man/man4/ec.4) and
[ep(4)](../usr/src/man/man4/ep.4) say how to set up each Ethernet card.

The networking is compiled into the kernel. It consists of sockets, the
Internet protocols (IP, ICMP, UDP and TCP), ARP, raw sockets, the
routing table and Unix-domain sockets. Along with them come the loopback
interface, SLIP (IP over a serial port), eight pseudo-terminals, and
drivers for three kinds of Ethernet card: the NE1000 and NE2000 and
their many clones, 3Com's 3C503, and 3Com's 3C509 and 3C529.

The sockets and protocols are the code that the PDP-11 runs, from
upstream (2.11BSD as distributed), with changes where that code assumed
the PDP-11's address spaces. The network code also needs some support of
its own for the 286, which is in `usr/src/sys/i286`: `net_mac.h`,
`mch_net.s`, `net_sys.c`, `net_data.c`, and the checksum routine,
`mch_cksum.s`. That routine was written from the C in `in_cksum.c`,
which is kept beside it. The Ethernet cards' drivers are in
`usr/src/sys/i286if`.

## Its data segment

On the PDP-11 the network runs in supervisor mode, in its own address
space, and the kernel and the network call each other through `KScall`
and `SKcall` ([memory model](memory-model.md)). The network's data space
on the PDP-11 is 64K, the same size as a 286 segment, and holds the
network's variables and its mbufs, the small buffers that packets and
socket data are kept in. So on the 286 the network has its own data
segment, `NET_GROUP`. Every pointer within the segment is near (a 16-bit
offset), as pointers are within the PDP-11's supervisor space. The
network's files are compiled with `-nd=NET`, which names the segment,
and the kernel's Makefile lists the network's files as `NETOBJ`.

As built, the segment takes 57K. It holds 256 mbufs of 128 bytes, 20
clusters (larger buffers) of 1K, and about 6K of variables, including
ARP's table. Upstream's 170 mbufs and 12 clusters are what the PDP-11
had room for, and six users on telnet at once ran out of them
([performance](performance.md)). Where upstream chose a value for 16-bit
machines, the 286 uses the PDP-11's value. An interface's queue holds at
most 15 packets, and a socket buffer, whose counts are 16 bits, at most
8K.

### When mbufs run short

What a connection has sent stays in mbufs until the other machine
acknowledges it, and the acknowledgement needs an mbuf to come in. So the
network must never run out of them. Upstream had nothing against that. A
dozen downloads whose clients had stopped reading took all 256 mbufs, and
then the machine did not even answer `ping` until it was restarted.

With no connections, the daemons in `/etc/rc` use about 60 mbufs, and
each TCP connection needs 4 besides its data. While more than half of all
the mbufs are free, a connection may use as many as its socket buffers
hold. Below that, these limits apply (`h/mbuf.h`):

- A connection may hold only a share of the free mbufs, which gets smaller
  as there are fewer. `write` waits when the share is used up, or returns
  `EWOULDBLOCK` if the socket does not block.
- The other machine may send one segment. It may send the next when the
  program here has read that one.
- Data that comes in for a program that is not reading is dropped once the
  connection's share is used up. The other machine sends it again later.
- A connection whose program has ended is dropped if the other machine
  takes none of the data that is left. That happens at the third try,
  within about a minute. With enough mbufs free, the kernel keeps trying
  for some minutes.
- The last 32 mbufs are not given to new connections from other machines.
  The last 16 are only for packets that come in and for the answers to
  them.

Between 15 and 20 stalled connections from other machines fit within these
limits. The kernel refuses more, but `ping`, the connections there are, and
those that this machine opens itself still work. The `stall` checks of
`tests/network` try it with 12 stalled downloads, with 16 stalled uploads,
and with connections until one is refused.

## Its stack

The network runs on the kernel's stacks. During a system call it runs on
the process's kernel stack, and during the network's software interrupt
it runs on the interrupt stack. So in the network's code DS is the
network's own segment and SS is always the kernel's, and the network
reaches the kernel's data through SS. A pointer into the kernel's data
through SS is declared with `KSPACE` (`machine/machparam.h`). In the
network, `KSPACE` is `__ss` to the system's own compiler and
`__based(__segname("_STACK"))` to Open Watcom. In the kernel, `KSPACE`
is defined as nothing. The network uses such pointers to reach:

- `u`, through `netuptr`, a copy of `uptr` that `KScall` keeps;
- the `struct uio` of a read or write;
- a sysctl's lengths;
- anything else a system call keeps on its stack.

The alternative was to give the network a stack in its own segment, so
that SS and DS were the same in the network. But the network sleeps,
inside `soreceive` and similar routines, so the network would need a
stack for every slot, copied with the slot when processes take turns in
the slot. The interrupt entry would also have to switch stacks when the
interrupt found the processor on one of those stacks. Running on the
kernel's stacks has a cost instead wherever the network takes the
address of one of its local variables. There are few such places,
because the network's data is mostly in mbufs.

In the network, the address of a local variable is a far pointer, made
of SS and an offset. Where a far pointer is expected, as `bcopy` expects
one, the address is correct. Used as a near pointer, the address would
be an offset in the wrong segment. The compiler gives no warning when a
cast makes the address near, as in `(caddr_t)&local`, or when the far
pointer is passed to a function with no prototype, which then gets two
bytes it does not expect. Each such place is handled in one of these
ways:

- A routine that takes a local's address declares that argument
  `KSPACE`.
- A routine that may be given either a local or the network's data takes
  an `ANYSPACE` (far) pointer, with a prototype. A pointer that starts
  at a list head on the stack and walks down the list's links is an
  `ANYSPACE` pointer too.
- A local that is really the network's own data is static, where its
  routine cannot be entered twice at once, or in an mbuf.
- A cast of a local's address to a near pointer is removed.

`tools/netcheck.py` (below) keeps count of the places that remain.

## Calls between the two

`KScall(func, nbytes, args...)` calls a network routine from the kernel,
and `SKcall` calls a kernel routine from the network (`mch_net.s`). Each
pushes the `nbytes` of arguments again for the routine, sets DS to the
routine's segment, and restores the caller's DS after the call. `KScall`
also sets `netuptr`. Both restore the value of `netuptr` that they
found, because processes that run while the network sleeps may call the
network themselves. The macros through which the PDP-11 code calls
`KScall` and `SKcall` (`SOBIND`, `SLEEP` and the rest) are in
`machine/net_mac.h`, with a prototype for each routine. Both sides see
the prototypes, so what the caller passes and what the routine takes
come from one declaration, and the compiler checks each definition
against it.

A pointer passed from one side to the other means nothing on the other
side, unless the other side only hands the pointer back, as the kernel
does with a socket and the network does with a process. Where the PDP-11
kernel passes the address of something on its stack, which both sides
can read on the PDP-11, this port does the following:

- If the network only reads or writes the data in place, the network
  reaches the data with a `KSPACE` pointer. This covers `socreate`'s and
  `sogetopt`'s results, `soreceive`'s uio and its names and rights, and
  `sosend`'s uio.
- If the network would pass the data down through its protocols, the
  `k*` entry points in `net_sys.c` copy the data to or from a network mbuf
  around the real call. This covers the kernel's fake mbufs holding a
  name, an option or rights, and the buffers of an ioctl and of a
  `stat`. The kernel passes an ioctl's command without its size, so the
  socket's own ioctls are handled in the entry point itself. For an
  interface, route or protocol ioctl, the kernel's whole buffer, 256
  bytes, is copied to a cluster and back.
- Where the network passes the address of one of its locals, the macro
  casts the address to a kernel near pointer. That is correct, because
  the local is on the kernel's stack. `unpbind` and `unpconn` take the
  path, which is in a network mbuf, as a far pointer.

As on the PDP-11, the network has its own copies of the kernel routines
that would take pointers to its data. They are `panic`, `uiomove`,
`sysctl_int`, and `printf`, which passes one character at a time to the
kernel's `putchar`. `net_mac.h` renames the copies `netprintf` and so
on, because the kernel and the network are linked into one image.
`net_mac.h` also renames the network's mbuf free list to `mfreelist`,
because the list's upstream name is also the name of a kernel routine.
The network calls `suser`, `ufalloc` and `ufavail`, kernel routines it
has no copies of, through `SKcall`.

The network never refers to a kernel variable by name, because the
compiler would take the variable's address in the network's own segment.
The network reads `time`, `lbolt`, `selwait` and `cfreecount` through
`ktime`, `klbolt`, `kselwait` and `kcfreecount`, which hold their
addresses in the kernel's segment (`mch_net.s`). The kernel reads and
writes a socket's process group with `mfsd` and `mtsd`, which reach into
the network's segment.

The network calls a few kernel routines directly, because they do not
depend on DS:

- the copy routines, `bcopy`, `bzero` and `bcmp`, which take far
  pointers;
- the `spl` routines;
- `insque`, `remque` and `strlen`, which work on the caller's data;
- port I/O;
- the compiler's long arithmetic.

Each of these reaches the kernel's data through SS, and also reaches its
own arguments through SS when it reads them without a stack frame.

A network routine that the clock will call is marked with `SUPERFUN`,
bit 0 of its selector, as the PDP-11 marks one with bit 0 of its
address. `softclock` calls a marked routine through `KScall`. Sleep
channels that the network passes are made odd with `SUPERADD`, as on
the PDP-11, to keep them apart from the kernel's own.

`setsoftnet` requests the network's software interrupt by setting a bit
in `spending`. Once the priority level drops below `splnet`, `spllower`
runs `netintr` at `splnet`, as it runs `softclock`
([processes](processes.md)).

## What the compiler does not see: netcheck

`tools/netcheck.py` runs every time the kernel is linked, with either
compiler, and fails the build on a call or a variable that crosses
between the kernel and the network without `KScall` or `SKcall`.
netcheck also counts, by function, the places that make the address of a
local near, and fails when a count changes. Each counted place has been
read and found correct. netcheck's opening comment says how netcheck
sees each kind of mistake in the object files of either compiler.

Three more mistakes of the same kind came up during the work, and
netcheck does not catch them:

- `caddr_t KSPACE p` declares a based variable of type `caddr_t`, not a
  based pointer. A based pointer is `char KSPACE *p`.
- Assembly that reads its arguments through BX, which defaults to DS,
  reads them from the wrong segment when the network calls it.
- The cross compiler passes a `KSPACE` pointer to a function with no
  prototype, such as `SKcall`, as a far pointer of four bytes. So the
  macros that pass the kernel one of its own structures through
  `SKcall` first make the pointer near with `(int)`.

## The loopback interface and pseudo-terminals

The kernel has one loopback interface (`NLOOP` is 1 in `sys/PC/loop.h`)
and eight pseudo-terminals (`NPTY` is 8 in `sys/conf/PC`). `/etc/rc`
configures the loopback interface, `lo0`, as 127.0.0.1. It then starts
`inetd`, which answers `telnet` and `ftp`, and the other services in
`usr/src/etc/inetd.conf` once their lines are turned on. `/etc/hosts`
names only `localhost`. The pseudo-terminals are `/dev/ptyp0` to `ptyp7`
and `/dev/ttyp0` to `ttyp7`. `/etc/ttys` lists the `ttyp` devices,
marked off, so that `who` shows who is logged in on a pseudo-terminal.
`telnetd` gives a login the client's terminal type and window size
([telnetd](../usr/src/libexec/telnetd/README.286)). The network's other
programs are described [below](#the-networks-programs).

## The Ethernet cards

The system has three Ethernet drivers, one for each kind of card:

| Interface | Cards | Driver | Count in `sys/conf/PC` |
|---|---|---|---|
| `ep0` | 3Com EtherLink III: 3C509, 3C509B, 3C529 | `if_ep.c` | `NEP` |
| `ec0` | 3Com EtherLink II: 3C503 | `if_ec.c`, `dp8390.c` | `NEC` |
| `ne0` | NE1000, NE2000 and their clones | `if_ne.c`, `dp8390.c` | `NNE` |

Each count in `sys/conf/PC` is 1, and a count of 0 leaves that driver
out of the kernel. Together the three drivers take about 11K of the
kernel's code and 1K of the network's data. The drivers are compiled
with the network and run as part of it, as the PDP-11's interface
drivers do. All three use the routine in `if_eth.c` that puts an
Ethernet header on a packet and queues the packet. Each of upstream's
drivers has its own copy of that routine.

At boot `netstart` (`net_sys.c`) looks for one kind of card after
another. It looks for the 3C509s and 3C529s first, because it finds them
without touching any other card's ports. The 3C503s come next, and the
NE1000s and NE2000s last. Each driver claims the ports of the cards it
finds (`portclaim`), and the later probes leave claimed ports alone
(`portbusy`). The disk drivers have claimed their ports by then. The
table of claimed ports belongs to the kernel (`machdep.c`), and the
network reaches the table with `SKcall`. The 3C503's probe only reads
until it has seen the card's gate array at 0x400 above the card, while
the NE2000's probe writes to the ports it tries. If no card is found the
kernel says `no Ethernet card found`.

The NE2000's driver finds the card's interrupt request line itself
(`ne_findirq` in `if_ne.c`). It has the card make a request, and looks in
the PC's two interrupt controllers (8259s) for a line that had no request
before, has one during, and has none afterwards. It does this twice. A
real 8259 forgets a request when the card lowers its line, but QEMU's
keeps the request until it is served. So if the one new request is still
there afterwards, the driver accepts that line on the first try.

`/etc/rc` runs `/etc/netstart`, which sets up the interface that
`/etc/rc.conf` names, with the address, netmask and gateway that
`/etc/rc.conf` gives. `netsetup` asks for those settings and writes them
to `/etc/rc.conf`, along with the first interface of the three that the
system found. It writes the machine's name to `/etc/hosts` and the name
server to `/etc/resolv.conf`
([installing](install.md#after-installing)). It also asks whether to set
the clock from the Internet as the system starts ([the
clock](#the-clock)). With `-h` it asks for the machine's name alone, for
an install from diskettes. The install diskette's `install` uses the same
interface. As shipped, `/etc/rc.conf` has no address, and only the
loopback interface runs.

Each card's interrupt handler is in the network, so the kernel calls the
handler through `KScall`. The driver gives `setirq` the handler marked
with `SUPERFUN`, in the same way that `timeout` is given a function for
`softclock`, and `intr` sees the mark ([processes](processes.md)).
`setirq` refuses an interrupt line that already has a handler. The
second serial port takes its line, 3, when the port is first opened, so
the port fails to open with `EBUSY` if a card has that line. On an AT's
bus every card's request to the 8259, the PC's interrupt controller, is
edge-triggered, so each driver makes sure a request is not lost while
the card still wants service. Once a second, a watchdog does any work
whose interrupt was lost. On Micro Channel the requests are
level-triggered ([booting](boot.md#micro-channel)).

### DHCP

With `address=dhcp` in `/etc/rc.conf`, `/etc/netstart` runs `dhclient`
(`usr/src/sbin/dhclient`), which was written for this port because
2.11BSD has no DHCP. `dhclient` gets a lease from the network's DHCP
server, sets the interface's address and netmask and the default route,
and writes the name servers to `/etc/resolv.conf`. It sends the
machine's name to the server, and puts the address on the name's line of
`/etc/hosts`, where `netsetup` wrote 127.0.0.1. Then `dhclient` stays in
the background and renews the lease. It uses no stdio, so that the
program, 10K, fits on the install diskette.

`dhclient` works through an ordinary UDP socket. Other systems' clients
read and write whole Ethernet frames through BPF, a kernel interface
that 2.11BSD does not have. Four things make the socket enough:

- While it has no lease, `dhclient` gives the interface the address
  0.0.0.0 and the broadcast address 255.255.255.255. The kernel sends a
  broadcast to the interface's own broadcast address
  (`in_pcbconnect`), so the request goes out from 0.0.0.0 to
  255.255.255.255, as DHCP requires. The route the kernel adds for
  network 0 is the default route, which carries the request to the
  interface.
- `dhclient` asks the server to broadcast its answers. The kernel takes
  a packet for 255.255.255.255 as its own, but would drop one sent to
  an address the interface does not have yet.
- The DHCP server knows a machine by its Ethernet address. The ioctl
  `SIOCGIFHWADDR`, which is not upstream's, gives a program an Ethernet
  interface's address (`arphwaddr`, `netinet/if_ether.c`).
- To renew a lease that its own server no longer answers for, `dhclient`
  must broadcast to 255.255.255.255 from an interface that has an
  address. The kernel would send that packet to the router alone, by the
  default route. So `dhclient` adds a route to the host 255.255.255.255
  by way of the interface for as long as it takes to send the packet.

The kernel treats an interface at 0.0.0.0 as one with no address yet:

- ARP ignores the packets that arrive on the interface, and does not
  announce 0.0.0.0 (`in_arpinput`, `arpwhohas`). A machine that checks
  whether an address is free sends ARP requests from 0.0.0.0 too.
  Upstream's code would take each request as a duplicate of the
  interface's address, say so on the console, and answer.
- `ipintr` forwards nothing that arrived on the interface. Without its
  address the kernel cannot tell the network's broadcasts from packets
  for another network, and `ipforwarding` is on.

While `dhclient` holds a lease and has nothing to ask, it sets its
socket's receive buffer to nothing. Servers broadcast their answers to
other machines too, all of those answers arrive on port 68, and what a
socket keeps takes up the network's memory. For its long waits
`dhclient` counts seconds down with `alarm`, which a change of the
system's clock does not disturb. `select` and `sleep` would wait until a
time of day.

### The DP8390: the NE2000 and the 3C503

The NE2000 and the 3C503 are built round a National Semiconductor
DP8390, or a clone of one, with buffer memory. The memory holds a buffer
for the frame being sent and a ring where the controller puts the frames
it receives. `dp8390.c` drives the controller as National's later data
sheets say, which the clones follow. The card's own driver finds the
card and moves data to and from the card's memory, through the routines
that the driver puts in the `dp_softc` (`dp8390var.h`).

### The NE1000 and NE2000

On the NE1000 and NE2000, frames go in and out through the card's data
port, by what the controller calls remote DMA. Cards sold as
NE2000-compatible differ from each other and from the NE2000, so the
driver tests what the card does instead of going by its name. The
opening comment of [`if_ne.c`](../usr/src/sys/i286if/if_ne.c) says how.
The driver looks for the card at 0x300, 0x280, 0x320, 0x340 and 0x360
(`neport`). It also finds the card's interrupt line unless `neirq` sets
the line, and uses 3 if it finds none. The driver prints what it found:

    ne0 at 0x300 irq 3: 00:86:b0:12:34:56, 16K, 8-bit

A card at 0x320 uses ports up to 0x33f, which overlap the AHA-1542's
0x330 and 0x334. An NE card at 0x320 and an AHA-1542 cannot be in one
machine. Without an AHA-1542, the SCSI driver's probe reads the NE
card's ports at 0x330 and 0x334, sees no adapter there, and leaves them
alone.

The driver has run on five kinds of NE1000 and NE2000 that 86Box
emulates. Some of them are 8 bits wide and some 16, with 8K or 16K of
memory. The driver has run at each port in the list, and on lines 3, 5,
7, 10 and 11. `tests/system` uses the 8-bit NE2000, and `NETCARD`
selects another.

The driver also accepts two things that emulations derived from Bochs's
NE2000 do: a 32K memory layout, and an address PROM that gives each byte
only once. The PicoMEM's NE2000 is one of these emulations, an 8-bit
card whose data port is a byte wide however the controller is set. The
driver has run on two real cards, the PicoMEM and a D-Link DE-220PT,
which is a 16-bit card. 86Box's 16-bit cards take a byte anywhere in
their memory, as a real 16-bit card does not, so only a real card tests
that the driver uses a 16-bit card 16 bits at a time.

### The 3C503

The 3C503 has 8K of memory, which shows in a window in the PC's memory,
at 0xC8000, 0xCC000, 0xD8000 or 0xDC000 as the card's jumpers say.
`if_ec.c` copies frames through the window, and `gdtalloc` gives the
window a segment. The driver passes over a card whose jumpers turn the
window off, as NetBSD's driver does. Such a card could move data through
a FIFO in its gate array instead, but no emulator has that FIFO, so
using it could not be tested. The driver uses the 16-bit card, which has
16K, in the same way as the 8-bit one.

The card's port is one of eight that jumpers choose, and the driver
looks at each. The driver chooses the card's interrupt line. It takes
the first of 5, 9 (2 on an 8-bit card), 3 and 4 that has no handler,
unless `ecirq` sets the line. The driver uses the BNC connector unless
`ecaui` is 1, which selects the AUI connector. It prints what it found:

    ec0 at 0x300 irq 5: 02:60:8c:12:34:56, 8K at 0xCC000, BNC

The gate array holds the controller's interrupt back until it is told
to let it through. The probe has it held back, and `ecattach` lets it
through once the line has a handler.

86Box's 3C503 requests its interrupt on the line that 86Box's own
settings give, whatever the driver chose, so `tests/harness/runtest.py`
sets that line to 5. It also requests the interrupt while the gate array
holds it back, unless 86Box has `tests/harness/86box-3c503.patch` ([the
emulator](../tests/README.md#the-emulator)). The driver has run on
86Box's 3C503, the 8-bit card, at 0x300 with its window at 0xCC000,
through all of `tests/network` (`NETCARD=3c503`), with that patch and
without it.

### The 3C509

The 3C509 has no jumpers. Its port, interrupt line and connector are in
an EEPROM that 3Com's configuration program sets. After a reset a 3C509
answers only at an ID port, 0x110 on this system as in NetBSD. `if_ep.c`
wakes every 3C509 in the machine through the ID port, then reads each
card's EEPROM and tells the card to answer at its port. A 3C509B made
for Plug and Play is found the same way. The driver's opening comment
says how. Frames go through the card's two FIFOs, 16 bits at a time, and
an 8-bit slot splits each access in two. The card starts to send a frame
only when the whole frame is in the FIFO, so a slow 286 cannot leave the
card short in mid-frame. The driver prints what it found:

    ep0 at 0x300 irq 10: 00:20:af:12:34:56, 10baseT

The driver has run on 86Box's 3C509B, with the EEPROM it ships with:
port 0x300, line 10 and Plug and Play on, through all of
`tests/network` (`NETCARD=3c509b`). It has also run on a real 3C509B-C,
from the install diskette and in the installed system.

### The 3C529

The 3C529 is the 3C509 for Micro Channel, the bus of the PS/2 Model 50
and many later PS/2s. It has no ID port. The machine's Reference Diskette
chooses the card's port, interrupt line and connector, and the BIOS puts
them in the registers of the card's slot each time the machine starts.
`if_ep.c` looks in each slot for the IDs that the 3C529s have, and reads
the settings from the slot's registers (`mcapos` in `machdep.c`) and the
Ethernet address from the card's EEPROM. After that it runs the card as
it runs a 3C509. If the setup program has turned the card off, the driver
prints `ep in slot 1: not set up` and does not use it.

The driver has run on 86Box's 3C529 in a Model 50, at port 0x200 and line
3, through all of `tests/network` and `tests/system` (`NETCARD=3c529`).
`tests/kernel` also starts the Model 50 with the card at port 0xA00 and
line 10. No real 3C529 has been tried.

## SLIP

SLIP carries IP over a serial port to one other machine. Its interface
is `sl0`, and its driver is upstream's, `usr/src/sys/net/if_sl.c` (`NSL`
is 1 in `sys/conf/PC`). The program `slattach` attaches a port to `sl0`.
It sets the port's speed, switches the line to SLIP's line discipline,
and then waits, keeping the port open. `/etc/netstart` runs `ifconfig`
and `slattach` with the settings in `/etc/rc.conf`
([configuring](configuring.md#slip)). The far end can be any SLIP
implementation of the period. A frame ends with the byte 0300, and 0300
and 0333 inside a frame are escaped with 0333. Headers are not
compressed. A frame holds at most 1006 bytes, and IP fragments a longer
packet to fit.

The SLIP driver is in the network, and the terminal belongs to the
kernel. The driver reaches the terminal's structure through SS, with
`KSPACE` pointers, where the PDP-11's driver uses `mfkd` and `mtkd`. The
driver calls `putc`, `b_to_q`, `q_to_b`, `unputc` and `ttstart` on the
terminal's queues through `SKcall`. The kernel's table of line
disciplines calls the driver through `KScall` (`sys/tty_conf.c`).
`locc`, which the driver uses to find the characters to escape, is the
network's own, in `net_sys.c`, as the PDP-11's is in `net_xxx.s`.

What changed for the 286 is where the work is done. Upstream's driver
takes each character in the serial port's interrupt, through `KScall`.
When a frame has ended, the driver makes the frame into mbufs and puts
the mbufs on IP's queue. In the same interrupt it takes the next packet
from its own queue and puts it on the terminal's queue. Those queues and
the mbufs are protected by `splimp`, which on the PDP-11, as on the VAX,
is above the terminals' priority level. On the 286 `splimp` is below, so
that a serial port's interrupt is delayed only briefly while the
Ethernet card's driver copies whole frames at `splimp`. A PC's serial
port holds one character, where the PDP-11's multiplexers held 64. So
the serial interrupt does only the work that needs neither of those
queues:

- The kernel puts each character on the terminal's raw queue, as the
  terminal's own line discipline does, up to 2048 of them. When a frame
  has ended, it requests the network's software interrupt.
- `slstart`, which the port's interrupt calls when a character has gone
  out, sends the next one. When the terminal's queue is down to 64
  characters and packets are waiting, `slstart` also requests the
  network's software interrupt.

`slintr` does the rest in that software interrupt, at `splnet`. `slintr`
passes the characters on the raw queue to upstream's `slinput`, which
makes each frame into mbufs on IP's queue. It also puts the waiting
packets on the terminal's queue, one at a time, until the queue holds
500 characters. Doing this work in the software interrupt also closes a
race in upstream's driver, where a
packet that the interrupt started could be mixed in among the characters
of a packet that `sloutput` was putting on the queue. NetBSD's later
driver also does its work in a software interrupt.

At 9600 the line loses nothing. At higher speeds, a port that holds one
character, as a PS/2's 16450 does, loses characters. Something keeps the
terminals' interrupts off for longer than the next character takes to
arrive, and IP drops the damaged packet, for TCP to send again. In the
emulator, running `tests/slip`'s workload, 2 of 6 pings came back at
19200, and `rcp` still copied its file to the far end and back. At 38400
no pings came back, and `rcp` lost its connection. What keeps the
interrupts off has not been found yet. One thing that did keep them off,
at any speed, was copying a process into its slot
([processes](processes.md#slots-the-user-structure-and-kernel-stack)). A
16550's FIFO holds 16 characters. The serial driver does not use the
FIFO yet.

`tests/slip` runs the line at 9600 against the test harness, which
sends each packet back to the system ([what each suite
checks](../tests/README.md#what-each-suite-checks)).

## The network's programs

The table lists the other programs that use the network. `ntest`, which
checks `ntp`'s arithmetic, comes with them. All of them are small-model
programs, with one segment of code and one of data.

| Where | Programs |
|---|---|
| `/bin` | `rcp` |
| `/usr/ucb` | `finger`, `ftp`, `rlogin`, `rsh`, `ruptime`, `rwho`, `safe_finger`, `talk`, `tcpdchk`, `tcpdmatch`, `tftp`, `try-from`, `whois` |
| `/usr/libexec` | `fingerd`, `ftpd`, `ntalkd`, `rexecd`, `rlogind`, `rshd`, `tcpd`, `tftpd` |
| `/usr/sbin`, `/sbin` | `nc`, `ntp`, `ntpd`, `ntpdc`, `rwhod`, `timed`, `timedc`, `traceroute`; `routed` |

The source of `ntalkd` is in the tree as `talkd`. As upstream installs
them, `rcp`, `rlogin`, `rsh`, `timedc` and `traceroute` run as root, so
that they can bind a reserved port or open a raw socket. `talk` runs
with the group `tty`.

The package `rcmds` has `rcp`, `rlogin`, `rsh`, `rdist`, `rwho` and
`ruptime`, with their servers `rexecd`, `rlogind`, `rshd` and `rwhod`.
`ntpd` and `ntpdc` are in the package `ntp`. The rest are in the `base-`
packages.

`talk` draws its two windows with upstream's `libcurses`. `tcpd` and its
four companions share `libwrap`, which upstream's Makefile also builds
for them. `tcpdmatch` and `tcpdchk` define some of `libwrap`'s functions
themselves, and take only the rest from `libwrap`.

Some of the programs have functions of their own that format a message
and pass on whatever arguments the message takes, such as `error` in
`rcp` and `reply` in `ftpd`. The port makes these functions variadic,
for the cross compiler.

The 286 needed these changes and settings:

- `timed` keeps its Internet checksum routine in a directory for the
  machine. The PDP-11's routine is C whose assembly an `ed` script
  finishes. The 286's, `timed/i286/cksum.c`, is in C alone.
- Where a program has a branch for the PDP-11 because of its 16-bit
  `int`, the 286 takes that branch. This applies to the value `timed`
  and `timedc` use for a host that does not answer, the mask on
  `routed`'s hash, and the size of the buffer `ntpdc` asks for.
- `rwhod` writes what it receives to a file for `rwho` and `ruptime`. It
  converts the numbers from the network's byte order first, on the 286
  as on the VAX and the PDP-11.
- Some programs keep a lot on the stack, and are linked with a 16K
  stack. `rshd` and `rexecd` hold a 5K command line there, `ftp` and
  `ftpd` hold what a pattern expands to, and `tcpd` and its companions
  hold a rule's options and a banner.
- `ftpd` names its system in answer to `SYST` only where `unix` is
  defined. `ftp` then sends files as they are, without being told to.
  `unix` is defined on this system, as on the PDP-11 ([the
  compiler](toolchain.md#the-compiler-on-the-system)).

### The clock

With `ntpdate=YES` in `/etc/rc.conf`, `/etc/rc` runs `ntp -sf` once,
after `/etc/netstart`. The servers it asks are the ones that
`ntpdatehosts` names, which is `pool.ntp.org` as shipped. `ntp` asks
each in turn and sets the clock from the first that answers.
`settimeofday` sets the machine's clock chip with it ([the time of
day](processes.md#the-time-of-day)). The switch is named after NetBSD's,
whose `/etc/rc.d/ntpdate` does the same. It works this way for these
reasons:

- `ntp` is upstream's program of 1989 and sends version 1 of the
  protocol. Today's servers still answer it: `pool.ntp.org`,
  `time.apple.com`, `time.google.com`, `time.cloudflare.com` and
  `time.nist.gov` all did in December 2026.
- `-f` is needed because without it `ntp -s` refuses a correction of
  more than 1000 seconds. A machine with a flat clock battery needs a
  larger correction than that, and so does one whose clock DOS left on
  local time.
- `/etc/rc` gives `ntp` 30 seconds, then stops it. `ntp` takes 21
  seconds to give up on a server that does not answer, and then prints a
  message. A name server that does not answer would keep `ntp` waiting
  for 125 seconds. On a machine with no address, `ntp` says so at once.
- The clock is set before `cron` starts, because `cron` runs its tables
  for every minute that a clock set forward skips.
- `named`, if this machine runs it, starts later. A machine that is
  its own name server needs addresses in `ntpdatehosts`.
- `ntp` is in `base-net`, so that the switch works on every installed
  system. `ntpd` and `ntpdc` are in the package `ntp`.
- Upstream's `ntp -s` took the time even of a server that said its own
  clock was not set, because the test for that lacked its parentheses
  and tested another bit. The port adds the parentheses.
- `ntpd` is not used to set the clock. It is a daemon that computes in
  floating point, and upstream's note in `kern_time.c` says that its
  small adjustments round to nothing on a clock of 50 or 60 ticks a
  second, after which `ntpd` sets the time outright.
- The names of the time servers are not taken from the DHCP server's
  answer.

Some of upstream's programs behave in ways that surprised the author of
the tests. The port leaves this behaviour as it is:

- `routed -s` on a machine with one interface never sends its routes,
  since all of them go through the interface it would send them on. So
  `routed` does not hear itself, takes the interface to be dead after
  three minutes, and deletes the network's route from the kernel.
  `routed -q` only listens, and leaves the interface alone. Upstream's
  `rc.conf` says not to run `routed` at all.
- `ntpd` passes over a peer that is the machine itself, such as the one
  upstream's `ntp.conf` names. `ntpdc` waits for ever on an `ntpd` that
  has no peers, because its alarm does not interrupt the read.
- When one `rlogin` runs inside another, `~.` is taken by the first
  `rlogin`, and ends both.
- `fingerd` runs with `-s`, so it answers a request that names no user
  with `must provide username`.
- `nc -r`, which uses ports in a random order, asks for 64K of memory, a
  size that comes to 0 in a 16-bit `int`.
- `safe_finger` is meant to stop reading after 100000 bytes, but counts
  them in an `int`, so what stops it is its one-minute limit.
- `tcpd` knows a client's user only if the client runs `identd`
  ([identd](../usr/src/libexec/identd/README.286)), which `inetd.conf`
  leaves off, as upstream's does.
- Anonymous `ftp` is confined to the home directory of the user `ftp`,
  so it cannot reach the files outside that directory. Those include
  `/bin/ls`, which `dir` runs, and `/etc/syserrlst`, without which an
  error is `Unknown error: 2`.
- The Bourne shell has no functions, and a here document for a command
  put in the background is gone before the command reads it.

`inetd.conf` has upstream's lines, but only those for `ftpd` and
`telnetd` are on. The rest are off, ready to be turned on, much as
FreeBSD ships its file with every line off. `ftpd`, `telnetd`, `rshd`
and `rlogind` are started through `tcpd`, and `fingerd` runs as
`nobody`.

`tcpd` goes by `/etc/hosts.allow` and `/etc/hosts.deny`. Upstream's
`hosts.allow` lets in its example domain and the hosts whose names have
no dot, and its `hosts.deny` refuses the rest. On a network without
names, that refuses everyone but the machine itself. The port's
`hosts.allow` lets in everyone, as the system did before it had `tcpd`,
and says how to narrow that. `hosts.equiv` names `localhost`.

As upstream's does, `/etc/rc` starts `rwhod`, `routed`, `timed` and
`ntpd` if `/etc/rc.conf` says to. None of them is on as shipped.

`tests/network` has the system run these programs on the loopback
interface. The daemons that talk to the whole network are run on the
Ethernet card as well. The checks are in `tests/network/checks`, along
with those of `named`, `identd` and `rdist`. `rlogin` and `talk` are run
at terminals.

## Described elsewhere

Other documents describe these parts of the network:

- [`named`](../usr/src/usr.sbin/named/README.286) and
  [`identd`](../usr/src/libexec/identd/README.286)
- mail and `sendmail`'s SMTP server, in [sendmail's
  notes](../usr/src/usr.sbin/sendmail/README.286)
- [`wget`](../usr/src/local/wget/README.286), which fetches files over
  HTTP and FTP, and HTTPS through a proxy
- [`tinyirc`](../usr/src/local/tinyirc/README.286), an IRC client
- [`uweb`](../usr/src/local/uweb/README.286), a web server
- [`unfsd`](../usr/src/local/unfsd/README.286), an NFS server, with
  `portmap` and the RPC library that both use
- [`mount_nfs`](../usr/src/sbin/mount_nfs/README.286), the NFS client
- [`rn`](../usr/src/new/rn/README.286), which reads news from an NNTP
  server, and [`nntpd`](../usr/src/new/nntp/README.286), which serves
  news
- `netstat`, `arp` and `route -f`, which read the network tables through
  `/dev/kmem`, in [programs that read the
  kernel](porting.md#programs-that-read-the-kernel)

Unix-domain sockets carry datagrams to `syslogd`, at `/dev/log`
([syslogd](../usr/src/usr.sbin/syslogd/README.286)), and `lpr`'s
requests to `lpd` over a stream socket (`tests/lp`).

## Not tried

`syslogd` receiving messages from other machines on its UDP port has not
been tried, nor has sending messages to another machine.
