# The network

For anyone changing the network code or its drivers: how 2.11BSD's
networking, which runs in a separate address space on the PDP-11, runs
beside the 286's kernel, and what the Ethernet and SLIP drivers do.

The networking is compiled into the kernel: sockets, the Internet
protocols (IP, ICMP, UDP and TCP), ARP, raw sockets, the routing table
and Unix-domain sockets. Along with them come the loopback interface,
SLIP on a serial port, eight pseudo-terminals, and drivers for three
kinds of Ethernet card: the NE1000 and NE2000 and their many clones,
3Com's 3C503, and 3Com's 3C509.

The code is upstream's, as the PDP-11 runs it, with changes where
upstream's code assumed the PDP-11's address spaces. The 286-specific
support the network code needs is in `usr/src/sys/i286`: `net_mac.h`,
`mch_net.s`, `net_sys.c`, `net_data.c`, and the checksum routine,
`mch_cksum.s`, with the C that `mch_cksum.s` was written from beside it
(`in_cksum.c`). The Ethernet cards' drivers are
in `usr/src/sys/i286if`.

## Its data segment

On the PDP-11 the network runs in supervisor mode, in its own address
space, and the kernel and the network call each other through `KScall`
and `SKcall` ([memory model](memory-model.md)). The network's data space
on the PDP-11 is 64K, the same size as a 286 segment, and holds the
network's variables and mbufs. So on the 286 the network has its own data
segment, `NET_GROUP`, and every pointer within it is near, as within the
PDP-11's supervisor space. The network's files are compiled with
`-nd=NET`, which names the segment, and the kernel's Makefile lists the
network's files as `NETOBJ`.

As built, the segment is 57K: 256 mbufs of 128 bytes, 20 clusters of 1K,
and about 6K of variables, including ARP's table. Upstream's 170 mbufs
and 12 clusters are what the PDP-11 had room for; six users on telnet at
once ran out of them ([performance](performance.md)). Where upstream
chose a value for 16-bit machines, the 286 uses the PDP-11's value: at
most 15 packets in an interface's queue, and 8K in a socket buffer,
whose counts are 16 bits.

## Its stack

The network runs on the kernel's stacks: the process's kernel stack
during a system call, and the interrupt stack during the network's
software interrupt. So in the network's code DS is the network's own
segment and SS is always the kernel's, and the network reaches the
kernel's data through SS. A pointer into the kernel's data through SS
is declared with `KSPACE` (`machine/machparam.h`). In the network,
`KSPACE` is `__ss` to the system's own compiler and
`__based(__segname("_STACK"))` to Open Watcom; in the kernel it is
nothing. The network uses such pointers to reach:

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

In the network, the address of a local variable is far: SS and an
offset. Passed where a far pointer is expected, as to `bcopy`, the
address is correct. Used as a near pointer, the address would be an
offset in the wrong segment. The compiler gives no warning when a cast
makes the address near, as in
`(caddr_t)&local`, or when the far pointer is passed to a function with
no prototype, which then gets two bytes it does not expect. Each such
place is handled in one of these ways:

- A routine that takes a local's address declares that argument
  `KSPACE`.
- A routine that may be given either a local or the network's data
  takes an `ANYSPACE` (far) pointer, with a prototype. So does a pointer
  that starts at a list head on the stack and walks down the list's
  links.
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
  reaches the data with a `KSPACE` pointer: `socreate`'s and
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
that would take pointers to its data: `printf`, which passes one
character at a time to the kernel's `putchar`; `panic`; `uiomove`; and
`sysctl_int`. `net_mac.h` renames them `netprintf` and so on, because
the kernel and the network are linked into one image. `net_mac.h` also
renames the network's mbuf free list to `mfreelist`, because the list's
upstream name is also the name of a kernel routine. The network calls
`suser`, `ufalloc` and `ufavail`, kernel routines it has no copies of,
through `SKcall`.

The network never refers to a kernel variable by name, because the
compiler would take the variable's address in the network's own segment.
The network reads `time`, `lbolt`, `selwait` and `cfreecount` through
`ktime`, `klbolt`, `kselwait` and `kcfreecount`, which hold their
addresses in the kernel's segment (`mch_net.s`). The kernel reads and
writes a socket's process group with `mfsd` and `mtsd`, which reach into
the network's segment.

The network calls a few kernel routines directly, the ones that do not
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
local near, and fails when a count changes; each counted place was read
and found correct. netcheck's opening comment says how netcheck sees each
mistake in either compiler's objects.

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

`NLOOP` is 1 (`sys/PC/loop.h`) and `NPTY` is 8 (`sys/conf/PC`).
`/etc/rc` configures `lo0` as 127.0.0.1 and starts `inetd`, which
answers `telnet` and `ftp`, and the other services in
`usr/src/etc/inetd.conf` once their lines are turned on. `/etc/hosts`
names only `localhost`. The pseudo-terminals are `/dev/ptyp0` to `ptyp7`
and `/dev/ttyp0` to `ttyp7`. `/etc/ttys` lists the `ttyp` devices,
marked off, so that `who` shows who is logged in on a pseudo-terminal.
`telnetd` gives a login the client's terminal type and window size
([telnetd](../usr/src/libexec/telnetd/README.286)), and the network's
other programs are [below](#the-networks-programs).

## The Ethernet cards

Three drivers each make an interface of the cards of one kind:

| Interface | Cards | Driver | `sys/conf/PC` |
|---|---|---|---|
| `ep0` | 3Com EtherLink III: 3C509, 3C509B | `if_ep.c` | `NEP` |
| `ec0` | 3Com EtherLink II: 3C503 | `if_ec.c`, `dp8390.c` | `NEC` |
| `ne0` | NE1000, NE2000 and their clones | `if_ne.c`, `dp8390.c` | `NNE` |

Each count in `sys/conf/PC` is 1. A count of 0 leaves the driver out of
the kernel; together the three take about 11K of the kernel's code and
1K of the network's data. The drivers are compiled with the network and
run as part of it, as the PDP-11's interface drivers do. The three
drivers share `if_eth.c`, the routine that puts an Ethernet header on a
packet and queues it, which each of upstream's drivers has a copy of.

At boot `netstart` (`net_sys.c`) looks for the 3C509s first, which are
found through a port of their own and without touching any card's
ports, then the 3C503s, then the NE1000s and NE2000s. Each driver
claims the ports of the cards it finds (`portclaim`), and the later
probes leave claimed ports alone (`portbusy`). The disk drivers have
already claimed their ports: the table of claimed ports is the kernel's
(`machdep.c`), and the network reaches the table with `SKcall`. The
3C503's probe only reads until it has seen the card's gate array at
0x400 above the card, while the NE2000's probe writes to the ports it
tries. If no card is found the
kernel says `no Ethernet card found`.

`/etc/rc` runs `/etc/netstart`, which sets up the interface that
`/etc/rc.conf` names, with the address, netmask and gateway that
`/etc/rc.conf` gives. `netsetup` asks for those settings and writes them
to `/etc/rc.conf`, with the first interface of the three that the
system found, the name in `/etc/hosts`
and the name server in `/etc/resolv.conf`
([installing](install.md#after-installing)). It also asks whether to
set the clock from the Internet as the system starts
([the clock](#the-clock)). The install diskette's
`install` uses the same interface. As shipped, `/etc/rc.conf` has no
address, and only the loopback interface runs.

### DHCP

With `address=dhcp` in `/etc/rc.conf`, `/etc/netstart` runs `dhclient`
(`usr/src/sbin/dhclient`), which is this port's own program: 2.11BSD
has no DHCP. `dhclient` gets a lease from the network's DHCP server,
sets the interface's address and netmask and the default route, and
writes the name servers to `/etc/resolv.conf`. It sends the machine's
name to the server, and puts the address on the name's line of
`/etc/hosts`, where `netsetup` wrote 127.0.0.1. Then it stays in the
background and renews the lease. It uses no stdio, so that its 10K fit
on the install diskette.

`dhclient` works through an ordinary UDP socket. Other systems' clients
read and write whole Ethernet frames, through BPF, which 2.11BSD does
not have. Four things make the socket enough:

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
  address. The kernel would send that to the router alone, by the
  default route. `dhclient` adds a route to the host 255.255.255.255 by
  way of the interface for as long as it takes to send.

The kernel treats an interface at 0.0.0.0 as one with no address yet:

- ARP ignores what it hears, and does not announce 0.0.0.0
  (`in_arpinput`, `arpwhohas`). A machine that checks whether an
  address is free sends ARP requests from 0.0.0.0 too. Upstream's code
  would take each as a duplicate of the interface's address, say so on
  the console, and answer.
- `ipintr` forwards nothing that arrived on the interface. Without its
  address the kernel cannot tell the network's broadcasts from packets
  for another network, and `ipforwarding` is on.

While `dhclient` holds a lease and has nothing to ask, it sets its
socket's receive buffer to nothing. Servers broadcast answers to other
machines too, port 68 gets them all, and what a socket keeps is the
network's memory. Its long waits count seconds down with `alarm`, which
a change of the system's clock does not disturb; `select` and `sleep`
wait until a time of day.

Each card's interrupt handler is in the network, so the kernel calls the
handler through `KScall`. The driver gives `setirq` the handler marked
with `SUPERFUN`, in the same way that `timeout` is given a function for
`softclock`, and `intr` sees the mark ([processes](processes.md)).
`setirq` refuses a line that already has a handler. The second serial
port takes its interrupt line, 3, when the port is first opened, so the
port fails to open with `EBUSY` if a card has that line. Every card's
request to the 8259 is edge-triggered, so each driver makes sure a
request is not lost while the card still wants service, and a watchdog
does any work whose interrupt was lost, once a second.

### The DP8390: the NE2000 and the 3C503

The NE2000 and the 3C503 are built round a National Semiconductor
DP8390, or a clone of one, with buffer memory that holds a buffer for
the frame being sent and a ring where the controller puts the frames it
receives. `dp8390.c` drives the controller, as National's later data
sheets say, which the clones follow; the card's driver finds the card
and moves data to and from the card's memory, through the routines the
card's driver puts in the `dp_softc` (`dp8390var.h`).

### The NE1000 and NE2000

On these, frames go in and out through the card's data port, by what
the controller calls remote DMA. Cards sold as NE2000-compatible differ
from each other and from the NE2000, so the driver tests what the card
does instead of going by its name.
[`if_ne.c`](../usr/src/sys/i286if/if_ne.c)'s opening comment says how.
The driver looks for the card at 0x300, 0x280, 0x320, 0x340 and 0x360
(`neport`), and finds the card's interrupt line unless `neirq` sets it,
using 3 if it finds none. The driver prints what it found:

    ne0 at 0x300 irq 3: 00:86:b0:12:34:56, 16K, 8-bit

A card at 0x320 uses ports up to 0x33f, which overlap the AHA-1542's
0x330 and 0x334. An NE card at 0x320 and an AHA-1542 cannot be in one
machine. Without an AHA-1542, the SCSI driver's probe reads the NE
card's ports at 0x330 and 0x334, sees no adapter there, and leaves them
alone.

The driver has run on five kinds of 86Box NE1000 and NE2000, which
between them are 8 and 16 bits wide and have 8K or 16K of memory. The
driver has run at each port in the list, and on lines 3, 5, 7, 10 and 11.
`tests/system` uses the 8-bit NE2000; `NETCARD` selects another. The 32K
layout and the PROM bytes given only once are what emulations derived
from Bochs's NE2000 do. The PicoMEM's NE2000 is one of these emulations:
an 8-bit card whose data port is a byte wide however the controller is
set. The driver has also run on two real cards: the PicoMEM, and a D-Link
DE-220PT, a 16-bit card. 86Box's 16-bit cards take a byte anywhere in
their memory, as a real 16-bit card does not, so only a real card tests
that the driver uses a 16-bit card 16 bits at a time.

### The 3C503

The 3C503 has 8K of memory, which shows in a window in the PC's memory,
at 0xC8000, 0xCC000, 0xD8000 or 0xDC000 as the card's jumpers say.
`if_ec.c` copies frames through the window, and `gdtalloc` gives the
window a segment. A card whose jumpers turn the window off is passed
over, as NetBSD's driver passes it over: the card's other way of moving
data, a FIFO in its gate array, is one that no emulator has, so that way
could not be tested.
The 16-bit card, with 16K, is used as the 8-bit one is.

The card's port is one of eight that jumpers choose, and the driver
looks at each. The card's interrupt line is the driver's choice: 5, 9 (2
on an 8-bit card), 3 or 4, the first without a handler, unless `ecirq`
sets it. The driver uses the BNC connector unless `ecaui` is 1, which
selects the AUI connector. It prints what it found:

    ec0 at 0x300 irq 5: 02:60:8c:12:34:56, 8K at 0xCC000, BNC

86Box's 3C503 requests its interrupt on the line its own settings give,
whatever the driver chose, so `tests/harness/runtest.py` sets 86Box's
setting to 5.
The driver has run on 86Box's 3C503, the 8-bit card, at 0x300 with its
window at 0xCC000, through all of `tests/network` (`NETCARD=3c503`). The
driver has not yet run on a real card.

### The 3C509

The 3C509 has no jumpers: its port, interrupt line and connector are in
an EEPROM that 3Com's configuration program sets. After a reset a 3C509
answers only at an ID port, 0x110 on this system as in NetBSD. `if_ep.c`
wakes every 3C509 in the machine through the ID port, then reads each
card's EEPROM and tells the card to answer at its port. A 3C509B made
for Plug and Play is found the same way. The driver's opening comment
says how. Frames go through the card's two FIFOs, 16 bits at a time; an
8-bit slot splits each access in two. The card starts to send a frame
only when the whole frame is in the FIFO, so a slow 286 cannot leave the
card short in mid-frame. The driver prints what it found:

    ep0 at 0x300 irq 10: 00:20:af:12:34:56, 10baseT

The driver has run on 86Box's 3C509B, with the EEPROM it ships with:
port 0x300, line 10 and Plug and Play on, through all of
`tests/network` (`NETCARD=3c509b`). It has also run on a real 3C509B-C,
from the install diskette and in the installed system.

## SLIP

`sl0` carries IP over a serial port to one other machine, using
upstream's driver, `usr/src/sys/net/if_sl.c` (`NSL` is 1 in
`sys/conf/PC`). `slattach` attaches the port to `sl0`: `slattach` sets
the port's speed, switches the line to SLIP's line discipline, and then
waits, keeping the port open. `/etc/netstart` runs `ifconfig` and
`slattach` with the settings in `/etc/rc.conf`
([configuring](configuring.md#slip)). The far end can be any SLIP
implementation of the period: a frame ends with 0300, 0300 and 0333
inside a frame are escaped with 0333, headers are not compressed, and a
frame holds at most 1006 bytes, with IP fragmenting a longer packet to
fit.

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

These programs use the network, besides those described above. With
them is `ntest`, `ntp`'s check of its own arithmetic. All are
small-model programs.

| Where | Programs |
|---|---|
| `/bin` | `rcp` |
| `/usr/ucb` | `finger`, `ftp`, `rlogin`, `rsh`, `ruptime`, `rwho`, `safe_finger`, `talk`, `tcpdchk`, `tcpdmatch`, `tftp`, `try-from`, `whois` |
| `/usr/libexec` | `fingerd`, `ftpd`, `ntalkd`, `rexecd`, `rlogind`, `rshd`, `tcpd`, `tftpd` |
| `/usr/sbin`, `/sbin` | `nc`, `ntp`, `ntpd`, `ntpdc`, `rwhod`, `timed`, `timedc`, `traceroute`; `routed` |

`ntalkd` is `talkd` in the tree. As upstream installs them, `rcp`,
`rlogin`, `rsh` and `traceroute` run as root, to bind a reserved port or
open a raw socket, and so does `timedc`; `talk` runs with the group
`tty`.

`talk` draws its two windows with upstream's `libcurses`. `tcpd` and its
four companions share `libwrap`, which upstream's Makefile also builds
for them. `tcpdmatch` and `tcpdchk` define some of `libwrap`'s functions
themselves, and take only the rest from `libwrap`.

For the cross compiler, the programs' own functions that format a
message and pass on whatever arguments the message takes, such as `error` in
`rcp` and `reply` in `ftpd`, are variadic.

What the machine needed:

- `timed` keeps its Internet checksum in a directory for the machine.
  The PDP-11's is C whose assembly an `ed` script finishes; the 286's is
  `timed/i286/cksum.c`, in C alone.
- These take the PDP-11's branch, where that branch exists for the
  16-bit `int`: the value `timed` and `timedc` use for a host that does not
  answer, the mask on `routed`'s hash, and the size of the buffer
  `ntpdc` asks for.
  `rwhod` writes what it receives to a file for `rwho` and `ruptime`,
  with the numbers converted from the network's byte order, on the 286
  as on the VAX and the PDP-11.
- On the stack, `rshd` and `rexecd` hold a 5K command line, `ftp` and
  `ftpd` what a pattern expands to, and `tcpd` and its companions a
  rule's options and a banner. They are linked with a 16K stack.
- `ftpd` names its system in answer to `SYST`, and `ftp` then sends
  files as they are without being told to, only where `unix` is
  defined. `unix` is defined on this system, as on the PDP-11
  ([the compiler](toolchain.md#the-compiler-on-the-system)).

### The clock

With `ntpdate=YES` in `/etc/rc.conf`, `/etc/rc` runs `ntp -sf` once,
after `/etc/netstart`, with the servers that `ntpdatehosts` names:
`pool.ntp.org` as shipped. `ntp` asks each in turn and sets the clock
from the first that answers. `settimeofday` sets the machine's clock
chip with it ([the time of day](processes.md#the-time-of-day)). The
switch is named after NetBSD's, whose `/etc/rc.d/ntpdate` does the
same. The reasons for its details:

- `ntp` is upstream's program of 1989 and sends version 1 of the
  protocol. Today's servers still answer it: `pool.ntp.org`,
  `time.apple.com`, `time.google.com`, `time.cloudflare.com` and
  `time.nist.gov` all did in December 2026.
- `-f` is needed. Without it `ntp -s` refuses a correction of more
  than 1000 seconds, which is the correction a machine with a flat
  clock battery needs, and one whose clock DOS left on local time.
- `/etc/rc` gives `ntp` 30 seconds, then stops it. A server that does
  not answer takes `ntp` 21 seconds to give up on, which it does with a
  message. A name server that does not answer would keep it 125
  seconds. A machine with no address is told at once.
- The clock is set before `cron` starts. `cron` runs its tables for
  every minute that a clock set forward skips.
- `named`, if this machine runs it, starts later. A machine that is
  its own name server needs addresses in `ntpdatehosts`.
- `ntp` is in `base-net`, so that the switch works on every installed
  system. `ntpd` and `ntpdc` are in the package `ntp`.
- `ntp -s` took the time of a server that said its own clock was not
  set: upstream's test of that lacked its parentheses, and tested
  another bit. The parentheses are added.
- `ntpd` is not used for this. It is a daemon that computes in
  floating point, and upstream's note in `kern_time.c` says that its
  small adjustments round to nothing on a clock of 50 or 60 ticks a
  second, after which it sets the time outright.
- The servers are not taken from the DHCP server's answer.

Upstream behaviour that the test's author did not expect, left as it
is:

- `routed -s` on a machine with one interface never sends its routes,
  since all of them go through the interface it would send them on. So
  it does not hear itself, takes the interface to be dead after three
  minutes, and deletes the network's route from the kernel. `routed -q`
  only listens, and leaves the interface alone. Upstream's `rc.conf`
  says not to run `routed` at all.
- `ntpd` passes over a peer that is the machine itself, such as the one
  upstream's `ntp.conf` names. `ntpdc` waits for ever on an `ntpd` that
  has no peers, because its alarm does not interrupt the read.
- When one `rlogin` runs inside another, `~.` is taken by the first
  `rlogin`, and ends both.
- `fingerd` runs with `-s`, so it answers a request that names no user
  with `must provide username`.
- `nc -r`, for ports in a random order, asks for 64K, which comes to
  none. `safe_finger` stops reading after 100000 bytes, counted in an
  `int`; its one-minute limit is what stops it.
- `tcpd` knows a client's user only if the client runs `identd`
  ([identd](../usr/src/libexec/identd/README.286)), which `inetd.conf`
  leaves off, as upstream's does.
- Anonymous `ftp` is confined to the home directory of the user `ftp`,
  and files outside it are not there: `/bin/ls` for `dir`, and
  `/etc/syserrlst`, without which an error is `Unknown error: 2`.
- The Bourne shell has no functions, and a here document for a command
  put in the background is gone before the command reads it.

`inetd.conf` has upstream's lines, but only `ftpd` and `telnetd` are on,
as FreeBSD ships its file with every line off. `ftpd`, `telnetd`,
`rshd` and `rlogind` are started through `tcpd`, `fingerd` runs as
`nobody`, and the rest have lines ready to be turned on. `tcpd`
goes by `/etc/hosts.allow` and `/etc/hosts.deny`. Upstream's
`hosts.allow` lets in its example domain and the hosts whose names have
no dot, and its `hosts.deny` refuses the rest. On a network without
names, that is everyone but the machine itself. The port's `hosts.allow`
lets in everyone, as before there was a `tcpd`, and says how to narrow
that. `hosts.equiv` names `localhost`. As upstream's does, `/etc/rc`
starts `rwhod`, `routed`, `timed` and `ntpd` if `/etc/rc.conf` says to;
none is on as shipped.

`tests/network` has the system run these programs on the loopback
interface, and, for the daemons that talk to the whole network, on the
Ethernet card. The checks are in `tests/network/checks`, with those of
`named`, `identd` and `rdist`, and `rlogin` and `talk` are run at
terminals.

## Described elsewhere

- [`named`](../usr/src/usr.sbin/named/README.286) and
  [`identd`](../usr/src/libexec/identd/README.286);
- mail and `sendmail`'s SMTP server, in
  [sendmail's notes](../usr/src/usr.sbin/sendmail/README.286);
- [`wget`](../usr/src/local/wget/README.286), which fetches files over
  HTTP and FTP, and HTTPS through a proxy;
- [`rn`](../usr/src/new/rn/README.286), which reads news from an NNTP
  server, and [`nntpd`](../usr/src/new/nntp/README.286), which serves
  news;
- `netstat`, `arp` and `route -f`, which read the network tables
  through `/dev/kmem`, in [programs that read the
  kernel](porting.md#programs-that-read-the-kernel).

Unix-domain sockets carry datagrams to `syslogd`, at `/dev/log`
([syslogd](../usr/src/usr.sbin/syslogd/README.286)), and `lpr`'s
requests to `lpd` over a stream socket (`tests/lp`).

## Not tried

`syslogd` receiving messages from other machines on its UDP port has not
been tried, nor has sending messages to another machine.
