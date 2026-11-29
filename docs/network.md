# The network

2.11BSD's networking is compiled into the kernel. It includes sockets,
the Internet protocols (IP, ICMP, UDP and TCP), ARP, raw sockets, the
routing table and Unix-domain sockets. Along with them come the loopback
interface, SLIP on a serial port, eight pseudo-terminals, and a driver
for NE1000 and NE2000 Ethernet cards and their many clones.
`tests/system` configures the loopback interface, pings it, and logs in
over it with `telnet` to `telnetd`, which `inetd` starts. Then it sets
up the Ethernet interface, pings the network's gateway, logs in from the
host with `telnet`, and sends a file each way.

The code is upstream's, as the PDP-11 runs it, with changes where it
assumed the PDP-11's address spaces. The 286-specific support it needs
is in `usr/src/sys/i286`: `net_mac.h`, `mch_net.s`, `net_sys.c`,
`net_data.c`, and the checksum routine, `mch_cksum.s`, with the C it was
written from beside it (`in_cksum.c`). The Ethernet card's driver is
`usr/src/sys/i286if/if_ne.c`.

## Its data segment

On the PDP-11 the network runs in supervisor mode, in its own address
space, and the kernel and the network call each other through `KScall`
and `SKcall` ([memory model](memory-model.md)). The network's data space
there is 64K, the same size as a segment here, and holds its variables
and its mbufs. So here the network has its own data segment,
`NET_GROUP`, and every pointer within it is near, as within the PDP-11's
supervisor space. The network's files are compiled with `-nd=NET`, which
names the segment, and the kernel's Makefile lists them as `NET`.

As built, the segment is 57K: 256 mbufs of 128 bytes, 20 clusters of 1K,
and about 6K of variables, including ARP's table. Upstream's 170 mbufs
and 12 clusters are what the PDP-11 had room for; six users on telnet at
once ran out of them ([performance](performance.md)). With the network
in a segment of its own, the kernel's own data segment grew by 6 bytes.
Where upstream chose a value for 16-bit machines, the 286 uses the
PDP-11's value: at most 15 packets in an interface's queue, and 8K in a
socket buffer, whose counts are 16 bits.

## Its stack

The network runs on the kernel's stacks: the process's kernel stack
during a system call, and the interrupt stack during the network's
software interrupt. So in the network's code DS is the network's own
segment and SS is always the kernel's (`-zu` tells the compiler that the
two differ), and the network reaches the kernel's data through SS.
A pointer into the kernel's data through SS is declared with `KSPACE`
(`machine/machparam.h`). In the network, `KSPACE` is Open Watcom's
`__based(__segname("_STACK"))`; in the kernel it is nothing.
The network uses such pointers to reach:

- `u`, through `netuptr`, a copy of `uptr` that `KScall` keeps;
- the `struct uio` of a read or write;
- a sysctl's lengths;
- anything else a system call keeps on its stack.

The alternative was to give the network a stack in its own segment, so
that SS and DS were the same there. But the network sleeps, inside
`soreceive` and similar routines, so it would need a stack for every
slot, copied with the slot when processes take turns in it. The
interrupt entry would also have to switch stacks when it found the
processor on one of those stacks. Running on the kernel's stacks has a
cost instead wherever the network takes the address of one of its local
variables. A trial compile found about 16 such places, because the
network's data is mostly in mbufs.

In the network, the address of a local variable is far: SS and an
offset. Passed where a far pointer is expected, as to `bcopy`, it is
correct. Used as a near pointer, it would be an offset in the wrong
segment. The compiler gives no warning when a cast makes it near, as in
`(caddr_t)&local`, or when the far pointer is passed to a function with
no prototype, which then gets two bytes it does not expect. Each such
place was found and changed:

- Routines that take a local's address as a pointer argument declare
  that argument `KSPACE`: the address family's hash routine (`&h` in
  `rtalloc`), the protocols' option routines (`sosetopt`'s `&m0`), and
  `ip_insertoptions` (`&len`).
- `rtinit` takes its addresses as `ANYSPACE` (far) pointers, with a
  prototype in `route.h`, because some callers pass locals and some pass
  the network's data. A pointer that starts at a list head on the stack
  and walks down the list's links, as in `m_copy` and `sosend`, is also
  `ANYSPACE`.
- Locals that are really the network's own data moved off the stack.
  The spare routes in `ip_output` and `rtredirect` are static (both
  routines run at `splnet` and do not sleep), and `rtinit`'s entry and
  `sorflush`'s copy of a socket buffer are in mbufs.
- Casts of locals' addresses to near pointers were removed (`in_ifinit`,
  `ip_dooptions`, `ifconf`).

`tools/netcheck.py` (below) keeps count of the places that remain.

## Calls between the two

`KScall(func, nbytes, args...)` calls a network routine from the kernel,
and `SKcall` calls a kernel routine from the network (`mch_net.s`). Each
pushes the `nbytes` of arguments again for the routine, sets DS to the
routine's segment, and restores the caller's DS after the call.
`KScall` also sets `netuptr`. Both restore the value of `netuptr` that
they found, because processes that run while the network sleeps may
call the network themselves. The macros through which the PDP-11 code
calls them (`SOBIND`, `SLEEP` and the rest) are in `machine/net_mac.h`,
with a prototype for each routine. Both sides see the prototypes, so
what the caller passes and what the routine takes come from one
declaration, and the compiler checks each definition against it.

A pointer passed from one side to the other means nothing on the other
side, unless that side only hands it back, as the kernel does with a
socket and the network does with a process. Where the PDP-11 kernel
passes the address of something on its stack, which both sides could
read there, this port does the following:

- If the network only reads or writes the data in place, it reaches the
  data with a `KSPACE` pointer: `socreate`'s and `sogetopt`'s results,
  `soreceive`'s uio and its names and rights, and `sosend`'s uio.
- If the network would pass the data down through its protocols, the
  `k*` entry points in `net_sys.c` copy it to or from a network mbuf
  around the real call. This covers the kernel's fake mbufs holding a
  name, an option or rights, and the buffers of an ioctl and of a
  `stat`. The kernel passes an ioctl's command without its size, so the
  socket's own ioctls are handled in the entry point itself. For an
  interface, route or protocol ioctl, the kernel's whole buffer, 256
  bytes, is copied to a cluster and back.
- Where the network passes the address of one of its locals, the macro
  casts it to a kernel near pointer. That is correct, because the local
  is on the kernel's stack. `unpbind` and `unpconn` take the path, which
  is in a network mbuf, as a far pointer.

As on the PDP-11, the network has its own copies of the kernel routines
that would take pointers to its data: `printf`, which passes one
character at a time to the kernel's `putchar`; `panic`; `uiomove`; and
`sysctl_int`. `net_mac.h` renames them `netprintf` and so on, because
the kernel and the network are linked into one image. It also renames
the network's mbuf free list to `mfreelist`, because the list's upstream
name is also the name of a kernel routine. The network calls `suser`,
`ufalloc` and `ufavail`, kernel routines it has no copies of, through
`SKcall`.

The network never refers to a kernel variable by name, because the
compiler would take the variable's address in the network's own
segment. It reads `time`, `lbolt` and `selwait` through `ktime`,
`klbolt` and `kselwait`, which hold their addresses in the kernel's
segment (`mch_net.s`). The kernel reads and writes a socket's process
group with `mfsd` and `mtsd`, which reach into the network's segment.

The network calls a few kernel routines directly, the ones that do not
depend on DS:

- the copy routines, `bcopy`, `bzero` and `bcmp`, which take far
  pointers;
- the `spl` routines;
- `insque`, `remque` and `strlen`, which work on the caller's data;
- port I/O;
- the compiler's long arithmetic.

Each of these reaches the kernel's data through SS, and also its own
arguments when it reads them without a stack frame.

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
compiler, and checks the kernel's object files. It reads the cross
compiler's objects through `wdis`, and the system's own compiler's
objects through their symbols and relocation. It fails the build if it
finds:

- the network calling a kernel routine directly that is not on its list
  of routines that do not depend on DS, or referring to a kernel
  variable;
- the kernel calling a network routine directly, or referring to a
  network variable;
- a network function that forms a near address on its stack, with
  nothing about SS beside it, a different number of times from the
  count in the script's `BARE` table. The places that remain are
  `KSPACE` pointers on purpose, and near pointers handed to the kernel;
  each was read and found correct. When a count changes, the code is to
  be read again before the table is changed.

The last check applies to the cross compiler. The system's own compiler
makes the address of a local a near `__ss` pointer, which is what
`KSPACE` is with that compiler. So the address is formed the same way
whether it stays an `__ss` pointer or a cast makes it an ordinary
pointer, and only the compiler knows which. When SS is not DS, the
compiler prints "pointer into SS made near, in FUNC" for each such
pointer that a cast, an assignment or an argument makes near, or that is
passed to a function with no prototype. The kernel's Makefile saves
these messages for each file beside its object file. netcheck counts
them by function against its `SSNEAR` table. That table holds the casts
above, and the `KSPACE` pointers that reach a function through one of
upstream's function pointers, which have no prototype, such as the hash
routine and the protocols' option and sysctl routines.

netcheck's first run found three protocols calling the kernel's
`sysctl_int`, whose arguments would have been in the wrong segment. The
count found the places listed above.

Three more mistakes of the same kind came up during the work, and
netcheck does not catch them:

- `caddr_t KSPACE p` declares a based variable of type `caddr_t`, not a
  based pointer. A based pointer is `char KSPACE *p`.
- Assembly that reads its arguments through BX, which defaults to DS,
  reads them from the wrong segment when the network calls it.
- The cross compiler passes a `KSPACE` pointer to a function with no
  prototype, such as `SKcall`, as a far pointer of four bytes. So the
  macros that pass the kernel one of its own structures through
  `SKcall` first make the pointer near with `(int)`. Without that, SLIP's
  `q_to_b` was given the segment as its buffer and the offset as its
  count, and wrote over the interrupt table.

## The loopback interface and pseudo-terminals

`NLOOP` is 1 (`sys/PC/loop.h`) and `NPTY` is 8 (`sys/conf/PC`).
`/etc/rc` configures `lo0`
as 127.0.0.1 and starts `inetd`, which answers `telnet`, `ftp`,
`rlogin`, `rsh`, `finger` and the other services in
`usr/src/etc/inetd.conf`. `/etc/hosts` names only
`localhost`. The pseudo-terminals are `/dev/ptyp0` to `ptyp7` and
`/dev/ttyp0` to `ttyp7`. `/etc/ttys` lists the `ttyp` devices, marked
off, so that `who` shows who is logged in on one. The network's
programs are described in [the C library and
programs](userland.md#the-networks-programs).

`telnetd` asks the client for its terminal type and window size. It
gives the pseudo-terminal that size and sets `TERM` to that type.
Upstream's `telnetd` took the size only from a client that offered it
without being asked, as BSD's `telnet` does. A terminal type that the
termcap lacks is often a newer name for a type it has, made by adding to
the name: `xterm-256color` and `xterm-ghostty` are xterms. So `telnetd`
shortens such a name one part at a time, at each `-`, until the termcap
knows it. If the termcap never does, `telnetd` leaves the name as it
came. Upstream's `telnetd` set the erase and kill characters from an
uninitialized variable. They are now `gettytab`'s, DEL and ^U, which
`login` sets again anyway. A terminal emulator's Backspace key sends
DEL. Upstream's `telnetd` also set the modes that echoing needs after it
had started `login`. Setting a pseudo-terminal's modes from the server
side discards whatever is waiting to be read from it. On a busy machine
that was `login`'s prompt, so the user saw the banner and nothing after
it. The modes are now set before `login` is started
([performance](performance.md)).
Root's `.profile` and `.login` make ^H the erase character only on the
console screens, whose Backspace key sends ^H ([the
console](console.md)).

## The Ethernet card

`if_ne.c` drives the NE1000, the NE2000, and the cards and emulations
that clone them. These have a National Semiconductor DP8390, or a clone
of one, with buffer memory that only the controller can reach. Frames go
in and out through the card's data port, by what the controller calls
remote DMA. The driver is compiled with the network and runs as part of
it, as the PDP-11's interface drivers do.

Cards sold as NE2000-compatible differ from each other and from the
NE2000. So at boot the driver tests what the card does instead of going
by its name:

- Its I/O address: the first card that answers at 0x300, 0x280, 0x320,
  0x340 or 0x360 (`neport`). Before writing anything that matters, the
  driver checks that a DP8390 is there: its tally counters must read
  zero after they have been read once. Then the card is reset.
- Its station address, read a byte at a time from the PROM at the start
  of the card's memory. A card with a 16-bit data path gives each byte
  twice, and an 8-bit card gives it once; the driver accepts either.
- The width of its data port. The driver uses 16-bit transfers only if
  the PROM bytes came doubled and a check passes: 64 bytes written 16
  bits at a time are read back a byte at a time, and the other way
  round. A card that is 8 bits wide behind a 16-bit interface would pass
  a check made 16 bits both ways, but would lay out its memory wrongly,
  with a byte in every other location. An NE2000 emulated on an 8-bit
  card is such a card, and so is 86Box's 8-bit NE2000. Otherwise the
  driver transfers a byte at a time, with the 286's `rep insb` and
  `rep outsb` if a check of those instructions passes, and with a loop
  if not.
- How much buffer memory there is, and where: 32K at 0x4000, as some
  emulations have; 16K at the same address, as the NE2000 has; 8K at
  0x2000, as the NE1000 has; or memory starting at 0x100, as on
  Cabletron's cards. For each size, every 8K is written before any of it
  is read back, so that memory that repeats is not mistaken for more
  memory.
- Its interrupt request line, unless `neirq` sets it. The driver makes
  the card request an interrupt by completing a remote write. The line
  that shows as requesting in the 8259s' request registers at that
  moment, and not before or after, is the card's. The line is still
  masked, because it has no handler yet. (The usual method, a remote
  read of zero bytes, makes some emulations only pulse the line, which
  leaves nothing in the register.) If no line is found, the driver uses
  3.

The driver prints what it found:

    ne0 at 0x300 irq 3: 00:86:b0:12:34:56, 16K, 8-bit

The driver runs the controller as National's later data sheets say,
which the clones follow:

- When the receive ring overflows, the driver recovers as the data
  sheets prescribe. It stops the controller, waits for any frame going
  out to stop too, takes the frames in the ring with the transmitter in
  loopback, and sends again whatever the stop cut off. Nothing new is
  sent meanwhile.
- A frame header that cannot be valid, which some clones write now and
  then, makes the driver drop everything the ring holds.
- The card's interrupt request to the 8259 is edge-triggered. If the
  card still needs service when the handler is done, the card's
  interrupt mask is cleared and set again, which makes a new edge.
- A watchdog runs once a second. It does the work of any lost interrupt,
  reports this if it keeps happening (the interrupt line is most likely
  wrong), and restarts a card whose frame has not gone out within three
  seconds.

Frames are copied directly between the card and mbufs, into clusters
when they are long, and one frame is sent at a time. A received ARP
frame goes to `arpinput` at once, at `splimp`, as on the PDP-11, and an
IP frame goes to IP's queue. ARP, `netinet/if_ether.c`, needed two
changes of the kind described above. The locals of `arpwhohas` and
`in_arpinput` whose addresses ARP passes as near pointers are static,
since neither routine is entered twice at once. And `arpresolve`
takes the output routine's locals as far pointers.

The card's interrupt handler is in the network, so the kernel calls it
through `KScall`. The driver gives `setirq` the handler marked with
`SUPERFUN`, in the same way that `timeout` is given a function for
`softclock`, and `intr` sees the mark ([processes](processes.md)).
`setirq` refuses a line that already has a handler. The second serial
port takes its line, 3, when it is first opened, so it fails to open
with `EBUSY` if a card has that line.

A card at 0x320 uses ports up to 0x33f, which overlap the AHA-1542's
0x330 and 0x334. The two cannot be in one machine, and the SCSI driver's
probe goes wrong on such a card.

`/etc/rc.conf` sets the machine's name and the interface's address,
netmask and gateway. `/etc/rc` reads it and runs `/etc/netstart`, which
sets the interface up with `ifconfig` and adds the default route with
`route`. As shipped, `/etc/rc.conf` has no address, and only the
loopback interface runs ([the C library and programs](userland.md)).

The driver has run on five kinds of 86Box NE1000 and NE2000, which
between them are 8 and 16 bits wide and have 8K or 16K of memory. It has
run at each port in the list, and on lines 3, 5, 7, 10 and 11.
`tests/system` uses the 8-bit NE2000; `NETCARD` selects another. The
32K layout and the PROM bytes given only once are what emulations
derived from Bochs's NE2000 do. The PicoMEM has one of these: it is an 8-bit
card whose data port is a byte wide however the controller is set. The
driver has not run on a PicoMEM, nor on any real card.

## SLIP

`sl0` carries IP over a serial port to one other machine, using
upstream's driver, `usr/src/sys/net/if_sl.c` (`NSL` is 1 in
`sys/conf/PC`). `slattach` attaches the port to it: it sets the port's
speed, switches the line to SLIP's line discipline, and then waits,
keeping the port open. `/etc/rc.conf` gives the port, its speed and the
addresses of the two ends. `/etc/netstart` runs `ifconfig` and
`slattach` with them, as the comment in upstream's `/etc/netstart`
describes:

    slline=tty01
    slspeed=9600
    sladdress=192.168.1.1
    sldest=192.168.1.2

`/etc/ttys` must have the port marked off. The far end can be any SLIP
implementation of the period: a frame ends with 0300, 0300 and 0333
inside a frame are escaped with 0333, headers are not compressed, and a
frame holds at most 1006 bytes, with IP fragmenting a longer packet to
fit.

The SLIP driver is in the network, and the terminal belongs to the
kernel. The driver reaches the terminal's structure through SS, with
`KSPACE` pointers, where the PDP-11's driver uses `mfkd` and `mtkd`. It
calls `putc`, `b_to_q`, `q_to_b`, `unputc` and `ttstart` on the
terminal's queues through `SKcall`. The kernel's table of line
disciplines calls the driver through `KScall` (`sys/tty_conf.c`).
`locc`, which the driver uses to find the characters to escape, is the
network's own, in `net_sys.c`, as the PDP-11's is in `net_xxx.s`.

What changed for the 286 is where the work is done. Upstream's driver
takes each character in the serial port's interrupt, through `KScall`.
When a frame has ended, the driver makes it into mbufs and puts it on
IP's queue. In the same interrupt it takes the next packet from its own
queue and puts it on the terminal's queue. Those queues and the mbufs
are protected by `splimp`, which on the PDP-11, as on the VAX, is above
the terminals' priority level. On the 286 it is below, so that a serial port's
interrupt is delayed only briefly while the Ethernet card's driver
copies whole frames at `splimp`. A PC's serial port holds one character,
where the PDP-11's multiplexers held 64. So the serial interrupt does
only the work that needs neither of those queues:

- The kernel puts each character on the terminal's raw queue, as the
  terminal's own line discipline does, up to 2048 of them. When a frame
  has ended, it requests the network's software interrupt.
- `slstart`, which the port's interrupt calls when a character has gone
  out, sends the next one. When the terminal's queue is down to 64
  characters and packets are waiting, `slstart` also requests the
  network's software interrupt.

`slintr` does the rest in that software interrupt, at `splnet`. It
passes the characters on the raw queue to upstream's `slinput`, which
makes each frame into mbufs on IP's queue. It also puts the waiting
packets on the terminal's queue, one at a time, until the queue holds
500 characters. This also closes a race in upstream's driver, where a
packet that the interrupt started could be mixed in among the characters
of a packet that `sloutput` was putting on the queue. NetBSD's later
driver also does its work in a software interrupt.

At 9600 the line loses nothing. At higher speeds, a port that holds one
character, as a PS/2's 16450 does, loses characters. Something keeps the
terminals' interrupts off for longer than the next character takes to
arrive, and IP drops the damaged packet, for TCP to send again. In the
emulator, running `tests/slip`'s workload, 2 of 6 pings came back at
19200, and `rcp` still copied its file there and back. At 38400 no pings
came back, and `rcp` lost its connection. What keeps the interrupts off
has not been found yet. One thing that did, at any speed, was copying a
process into its slot
([processes](processes.md#slots-the-user-structure-and-kernel-stack)).
A 16550's FIFO holds 16 characters. The serial driver does not use it
yet.

`tests/slip` boots the system with `sl0` on COM2 at 9600, and the test
harness at the other end of the line. The harness sends back each
packet with its source and destination addresses swapped, which leaves
the checksums valid. So whatever the system sends to the far end's
address comes back as if from that address, and the system talks to
itself across the line. The system pings the far end, with packets that
fit in a frame and packets that IP fragments in two, and copies `sh`
there and back with `rcp`. Neither the interface nor IP may count an
error.

## Not done

- In the Ethernet driver:
  - two transmit buffers, so that one frame is copied to the card while
    the other goes out, which the card's 16K would allow;
  - the multicast filter;
  - the workaround for early DP8390s that need a remote read before each
    remote write.
- `syslogd` receiving messages from other machines on its UDP port has
  not been tried, nor has sending messages to another machine.
  The rest of the network software is described elsewhere:
  - the network programs in [the C library and
    programs](userland.md#the-networks-programs);
  - `named` and `identd` in [named, identd and
    rdist](userland.md#named-identd-and-rdist);
  - mail and `sendmail`'s SMTP server in [mail](userland.md#mail);
  - `rn`, which reads news from an NNTP server, in [kermit, rn and
    inews](userland.md#kermit-rn-and-inews);
  - `nntpd`, which serves news, in [the NNTP
    server](userland.md#the-nntp-server).

  `netstat`, `arp` and `route -f` read the network tables through
  `/dev/kmem` ([programs that read the
  kernel](userland.md#programs-that-read-the-kernel)).
- Unix-domain sockets carry datagrams to `syslogd`, at `/dev/log`
  ([the log](userland.md#the-log-and-what-the-clock-runs)). Unix-domain
  stream sockets have not been tried.
- `recvmsg` and `sendmsg` in the C library. The kernel's `struct
  msghdr` holds far pointers now, as `struct iovec` does.
- Mbuf copies and the network card's transfers in assembly, as the
  checksum is ([memory model](memory-model.md)).
- Most of this has run in the emulator only. On a real machine, the
  system has also been logged in to over the network.
