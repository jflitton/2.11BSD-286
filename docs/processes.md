# Processes and the kernel

This page explains how the kernel runs processes. It covers how a
process is confined to ring 3, the 286's least privileged level, how it
enters the kernel, what its memory is, and how the kernel switches
between processes. Read it before you read or change the kernel.
`tests/kernel` runs all of this, with a test program as `/etc/init`.
`tests/user` checks a process's protection more closely, under a
stand-in for the kernel.

## A process's segments

Each process has a local descriptor table. Segment N of its executable
uses slot N of that table, so segment N's selector is `(N << 3) | 7`.
That is the value that linking wrote into the program ([executable
format](executable-format.md)). A small-model program runs with CS =
0x0F and DS = SS = ES = 0x17.

A process's memory is that list of segments, 31 at most, and nothing
else. There is no fixed text, data and stack as on the PDP-11. The
kernel keeps two tables with an entry for every slot of every process
(`pseg` and `ldt`, `sys/i286/seg.h`). `pseg` holds what the kernel
knows about the segment, and `ldt` holds the descriptor the processor
uses. Both are far arrays outside the kernel's data segment.

- Code segments are shared. All the code segments of one executable lie
  one after another in a single piece of memory, which belongs to the
  file's text structure. Every process running the program has
  descriptors that point into that piece. The descriptors are ring 3,
  readable and not writable.
- Every other segment is the process's own. It is a separate piece of
  memory, ring 3 and writable, which `fork` copies.
- A descriptor's limit is the segment's exact size in bytes.

The segment that the executable names as its data segment holds the
program's stack at its bottom, then its data, then its arguments and
environment, and above those the break. The stack has the fixed size
that the executable gives. `sbrk` moves the end of that one segment, to
the byte. The segment grows in place if the memory after it is free,
and is moved if not. Nothing a program can address lies past the
break, so a stray reference there causes a fault.

A stack that grows too far passes offset 0 and wraps to the top of the
segment, beyond the break, so the processor faults (exception 12 or 13)
and the program gets `SIGSEGV`, instead of the stack overwriting the
data. A handler for `SIGSEGV` cannot run then, since there is no room on
the stack for it, and the program dies of `SIGILL`, unless the handler
has a stack of its own (`sigaltstack`). A segment that reaches nearly to
64K is the exception. There the wrapped stack lands in the heap, and the
overflow goes on without a fault. The build warns of a program whose
deepest calls may need more stack than it has (`tools/stackuse.py`).

A process can ask for more segments than its program started with
([`segalloc(2)`](../usr/src/man/man2/segalloc.2)). A piece of more than
64K takes consecutive slots, so the piece's selectors are 8 apart, which
is what a `__huge` pointer's arithmetic and `SEGADDR` (`<segment.h>`)
expect.

The kernel marks each slot of a piece (`PS_ALLOC`, plus `PS_MORE` on all
but the last slot). This way `segsize` and `segfree` accept only an
address that `segalloc` returned, and never a segment the program
started with. Memory from `segalloc` belongs to the process like the
rest of its memory. It counts against the same limit (`maxmem`,
[swapping](#swapping)), `fork` copies it, it is swapped with the
process, it is written to a core file, and it is freed at `exec` and
`exit`.

A selector that `segfree` or a shrinking `segsize` removes may still be
in DS or ES when the call returns. The kernel puts the null selector in
that register, as it does for any selector that is no longer valid. A
piece that holds the stack is not freed (`EBUSY`).

`segalloc` lets a small-model or medium-model program keep a large
amount of data behind `__far` pointers without being converted. `ve`
keeps the part of the file it edits that is in memory this way
([ve](../usr/src/local/ve/README.286)). The large model's `malloc` also
gets its memory this way ([memory model](memory-model.md)).

The global descriptor table has one slot, `GDT_LDT`, that points to the
running process's local descriptor table.

A process runs with interrupts enabled and I/O privilege level 0. The
processor then refuses the process the following, and each refusal is a
fault that the kernel receives:

| the process tries | exception |
|---|---|
| `CLI`, `STI`, `IN`, `OUT`, `HLT`, `LMSW` and the other privileged instructions | 13 |
| loading any selector from the global descriptor table, or calling or jumping through one | 13, with the selector as the error code |
| `INT` with any number other than the system call's, 3 or 4 | 13 |
| reading or writing past the end of a segment, or writing to a code segment | 13 |
| moving the stack pointer outside the stack segment, then pushing | 12 |
| a 386 instruction | 6 |

`POPF` cannot turn interrupts off or raise the I/O privilege level,
because the processor ignores those bits from ring 3.

## Entering the kernel

When a process is interrupted, faults or makes a system call, the
processor switches to the kernel stack named in the task state segment
and pushes the process's SS, SP, flags, CS and IP there.
`sys/i286/mch_trap.s` pushes the remaining registers to make a
`struct trapframe` (`sys/i286/frame.h`).

The kernel stack is empty whenever the process is running, so the
process's frame is always at the top of its kernel stack. The kernel
finds a process's registers there. The kernel also starts a process this
way. It fills in the frame as if the process had been interrupted at its
first instruction, and returns through the frame.

`USERMODE(tf->tf_cs)` says whether a frame was saved from a process.

On the way back to a process, the kernel reloads the selectors in the
frame. If one of them is no longer valid, the resulting fault happens in
the kernel. `trap` knows the three instructions where this can happen.
`trap` puts the null selector in DS or ES, and sends the process a
segmentation violation.

The same fault can happen on the way back to the kernel itself, after an
interrupt that arrived while the kernel was running. Then no process is
to blame. The kernel does not preserve ES. ES holds whatever the last
far pointer loaded into it, and after a copy to or from a process that
is the process's selector. That selector stays in ES when the kernel
goes on to another process, or when the process executes a program with
fewer segments. An interrupt saves ES and then cannot restore it, since
the process now running has no such segment. `trap` sees that the frame
is the kernel's, puts the null selector in ES and continues. The
interrupted code was not using ES, or it would have loaded ES since.

### A 386 or a later processor

The system runs on a 386 or a 486 as it does on a 286, and uses nothing
that a 286 lacks. Those processors have two more segment registers, FS
and GS, which a program can load although the compiler never does. A
segment register keeps the descriptor it was loaded with until it is
loaded again, whatever happens to the segment meanwhile. The kernel
reloads DS and ES on the way back to a process, but it does not save FS
and GS. A process could load one of them, then free the segment or have
the kernel move it, and still reach the memory where the segment was.

So the start-up code finds out whether the processor is a 386 or later
(`cpu386`, `mch_start.s`), and on such a processor every entry to the
kernel loads the null selector into FS and GS. Whatever a process loaded
there is gone by the time the process goes on. A program can still use
the two registers between one entry and the next, which is of no use to
it, since a clock interrupt is an entry too. `tests/kernel` checks this
on its boot with a 486.

The start-up code also finds out which processor it is, with the tests
that Intel gives, and puts 286, 386, 486, 586 or 686 in `cputype`.
`sysctl hw.model` prints it, as `80286` or `80486`. Nothing else in the
system depends on it.

## System calls

```
        mov     ax, number
        mov     bx, first argument word     ; then CX, DX, SI, DI, BP
        int     0x30
```

Arguments are passed in registers, one word each, in the order BX, CX,
DX, SI, DI, BP. A `long` is two words, low word first. In every memory
model a pointer is two words, offset and then selector. In a model with
near pointers, the stub (the C library's code for the call) passes DS as
the selector (CS for a pointer to a function), or 0 for a null pointer.
The kernel therefore sees one argument layout. It never needs to know a
program's model to find or widen an argument.

`mch_trap.s` pushes the registers one at a time so that those six are
next to each other in the frame, in argument order. `syscall` copies the
six words from there to `u.u_arg`. `syscall` copies the words instead of
using them in place because the kernel's system call code changes its
arguments as the call runs, and a call that is interrupted and restarted
must find the process's registers as the process left them.

A call with more than six words of arguments takes one argument instead:
the far address of all of them. The kernel copies the arguments in.

On success the kernel returns with the carry flag clear and the result
in AX, or in DX:AX for a `long` or a second value. On error it returns
with carry set and the error number in AX. The stub stores the error
number in `errno` and returns -1. Every other register is unchanged.

The system call gate leaves interrupts enabled. Apart from 3
(breakpoint) and 4 (`INTO`), the system call gate is the only gate a
process may use.

The kernel takes a structure that holds pointers with every pointer far.
These are `struct iovec`, `struct msghdr`, `struct sigaction` and
`struct sigaltstack`. A program declares these structures with its own
model's pointers, and the library for a model with near pointers
converts the structures. `struct ifconf` cannot be converted this way,
because an `ioctl` passes it, so its pointer is far in every model ([the
network](network.md)). The one exception to the rule is the lists of
arguments and environment strings given to `execve`, which may be long.
The kernel reads the lists in the form the calling program's model uses,
which is either near pointers in the list's own segment or far pointers.

The C library's `mkstubs` (`usr/src/lib/libc/i286/sys/mkstubs.c`) writes
the stubs for each model from `syscalls.tab`, beside it, and checks each
against the kernel's own table. `vfork`'s stub is different, because the
child runs on its parent's stack until it executes another program. So
the stub leaves nothing on the stack, and keeps its return address in a
register across the call.

## A program's start

`execve` reads the executable's header and segment table, attaches or
loads the code, creates each data segment and reads its contents, and
copies the arguments and environment above the data. The arguments and
environment are laid out as at the top of a PDP-11 program's stack: the
argument count, the pointers to the arguments, a null pointer, the
pointers to the environment strings, a null pointer, the strings, and a
word of zero. Each pointer is the size of a data pointer in the
program's model. Because the arguments and environment are not on the
stack, the stack size a program is linked with only has to cover the
program's own needs. The program starts with:

| | |
|---|---|
| CS:IP | the entry point |
| DS, ES, SS | the data segment |
| SP | pointing at `main`'s arguments: the argument count, the address of the pointers to the arguments, and the address of the pointers to the environment strings |
| BX | the break, above the arguments and environment |
| the rest | 0 |

`execve` refuses a program without `A_LOWSTACK` in its header, which was
made before the stack moved below the data
([executable format](executable-format.md)). It also refuses a program
whose header gives a segment more than 64K of memory. The sizes in the
file are unsigned.

The stack is at offset 0, so no object a program can point at is at
offset 0, where the object's address would be the same as a null
pointer. The stack's last word is at offset 0. That word is zero until
the stack is nearly full, so a null string pointer reads as `""`.

## The process's memory, from the kernel

An address in a process is a selector and an offset, 32 bits in all,
while the kernel's own pointers are 16 bits. Such an address has the
type `uaddr_t` (`sys/i286/seg.h`), a far pointer that the kernel never
dereferences directly. `uaddr_t` is used wherever such an address is
passed: system call argument structures, `copyin`, `copyout` and their
relatives, `struct uio` and `struct iovec`, and `namei`'s path name. The
PDP-11 uses `caddr_t` for both kinds of address.

`copyin` and `copyout` (`sys/i286/mch_copy.s`) do the copying. They do
no checking themselves:

- They set the two privilege bits of the selector to ring 3 before
  loading it. The processor then refuses any segment the process could
  not have loaded itself: every kernel segment, and everything else in
  the global descriptor table.
- The processor's own limit and write-protection checks catch a bad
  offset, a length that runs past the end, and a write to a code
  segment.

Either way the result is a fault inside the kernel. Before touching the
process's memory, the copy routines put a recovery address in
`nofault`. On a fault in those routines with `nofault` set, `trap`
resumes at that address, and the routine returns `EFAULT`. This costs
the successful path two stores.

`nofault` belongs to the routine that set it, and an interrupt may
arrive while `nofault` is set. So `intr` clears `nofault` while a
handler runs and puts it back after. It must, because a handler's own
fault is not the routine's, and because `bcopy`, which handlers call,
clears `nofault` as it returns. A fault on the interrupt's way back,
when a stale selector in ES will not load, is dealt with before
`nofault` is looked at. `trap` sends a fault to `nofault` only if it
happened in the copy routines.

In `tests/user` a process passes every selector of the global
descriptor table to system calls that read and write through them, and
all are refused.

The kernel's side of a copy is a far pointer too, so the same routines
work for the kernel's data segment and for memory outside it. The
arguments of `bcopy`, `bzero` and `bcmp` are far pointers as well ([what
that
needs](abi.md#far-pointers-in-the-kernel-and-what-the-compiler-does-not-check)).

## Slots: the user structure and kernel stack

A process's user structure and kernel stack form one piece of memory of
3,584 bytes. The structure, 878 bytes, is at the bottom, and the stack
grows down toward it from the top. While the process runs, that piece
is in the kernel's data segment, in a *slot*. `u` is `*uptr`, and
`uptr` points at that piece. The kernel has a few slots (6 as
configured, `NSLOT` in `sys/conf/PC`). The first slot is used only by
the swapper.

A kernel stack is full of pointers into itself and into the user
structure, so a process can only ever run in the slot it was given when
it was created. Switching between processes in different slots needs no
copying at all. Processes given the same slot take turns in it. When one
process is to run and another is in the slot, the one in the slot is
copied out to memory of its own (`p_addr`) and the one to run is copied
in. For each, only the user structure and the part of the stack in use
are copied. A new process gets the slot with the fewest processes.

`swtch` goes from one process to another by way of the swapper, as
2.11BSD does everywhere. This makes the copying safe, because the
swapper does it, and the swapper's stack is in a slot that nothing is
ever copied over. Control reaches the swapper at the level that `sleep`
raised, which holds off every interrupt. The copying takes a millisecond
or more. That is longer than one character takes to arrive at a serial
port at 9600 baud, and the port holds only one character. So the
terminal and clock interrupts are let in during the copy. Their handlers
run on a stack of their own and touch neither the slot nor the memory
the process is copied to or from.

Switching uses `setjmp` and `longjmp` (`sys/i286/mch_swtch.s`), which
save and restore SI, DI, BP, SP and a return address. A `longjmp` to
another process changes `uptr` and the kernel stack pointer in the task
state segment. If the process is not the last one to have run,
`longjmp` also changes the local descriptor table.

Each kernel stack has a guard word just below it. For a process's stack
the guard word is the last word of the user structure, `u_stack[0]`. The
interrupt stack has a word of its own below it. Both are set to
`STKGUARD` (`sys/i286/machdep.c`). A stack that grows too far overwrites
its word. Each switch from one process to another checks the running
process's word and the interrupt stack's, and the system panics with
`kernel stack overflow` or `interrupt stack overflow` if either has
changed. This check finds an overflow after it has happened, and only
one that writes to the guard word.

When the kernel starts, it fills the stacks with `STKGUARD` too. The
deepest word that holds something else shows how far a stack has
reached. `tools/kstack.py` reads that depth from the emulator at the end
of a test's run ([`tools/kstack.py`](../tools/README.md)). On 2 December
2026 the suites used at most 1,662 of a process's 2,706 bytes
(`tests/kernel`'s system calls) and 740 of the interrupt stack's 2,048
(`tests/slip`). The figures change a little from run to run, with when
the interrupts come.

The interrupt stack is larger than the tests need because interrupts
nest on it. The network's software interrupt can be interrupted by a
disk, which a network card can interrupt, then a serial line, then the
clock. The tests do not reach that depth, but a busy machine could.
`INTSTACK` (`sys/i286/mch_defs.inc`) sets the interrupt stack's size.

### A new process

On the PDP-11, every process's kernel stack is at the same address, and
a child starts on a copy of its parent's kernel stack. On the 286 a
child cannot, because the copy would be in a different slot, and every
pointer in it would point into the parent's slot. So a child starts on a
stack that holds only a copy of the frame its parent entered the kernel
with. The child first runs `childret` (`sys/i286/trap.c`), which puts
`fork`'s return value for a child in that frame and returns through it.
`newproc` therefore returns only once, in the parent.

The first process has no parent frame. It is given `icode`, a few
instructions that execute `/etc/init`, as its own code segment.

## Swapping

A process is swapped as a whole, as in 2.11BSD. Each of its own segments
is written to the swap device and its memory is freed. The code is
released if no other process in memory is using it. The user structure
and kernel stack are written last, and their memory is freed too. They
take 7 clicks. (The kernel counts memory in clicks of 512 bytes, one
sector of the swap device.) So a process that is swapped out has no
memory at all, and its `p_addr` is where its user structure is on the
swap device. The kernel needs nothing from the swap device meanwhile,
because the segment tables are the kernel's own.

A process that is in its slot when it is swapped out is copied out of
the slot first (`uout`, `sys/i286/machdep.c`). A process that swaps
itself out is running in its slot. The process runs on in its slot until
it gives up the processor, and comes back at the place it saved before
the swap (`u_ssave`), as on the PDP-11. A user structure is in memory
while either `SLOAD` or `SLOCK` is set in `p_flag`, and on the swap
device when neither is. `ps` and the other programs that read a user
structure look on the swap device for a process that is swapped out, as
upstream's do.

Swapping a process in takes a piece of memory for its code, for each
of its own segments, the biggest first, and last for its user structure
(`swapmem`, `sys/sys/vm_swap.c`). Memory is taken first-fit, so the
small pieces go where the big ones leave room, not into the 64K a big
piece needs. 2.11BSD's own `swapin` says in a comment that taking the
largest first would be better.

This system keeps each pipe's 8K in memory, where 2.11BSD keeps it on
disk. That 8K can sit where a process needs memory. So when a process
does not fit, empty pipes give their memory back (`pipefree`,
`sys/sys/sys_pipe.c`), and a pipe's next write takes the memory again.
Then `swapin` tries once more. If the process still does not fit and
nothing in memory can be swapped out, the swapper brings in another
runnable process that fits, so that it can run and give its memory back
(`swapany`, `sys/sys/vm_sched.c`). 2.11BSD's swapper waits instead,
which on this system would stop every process.

A process may be as large as the memory that is free when the system
starts, or 2 MB (`MAXMEM`) if that is less. The kernel prints the limit
as `user mem` (`maxmem`, `sys/sys/init_main.c`). On the PDP-11 the limit
is 300K, less than any machine's memory, so 2.11BSD never has to ask
whether a process fits. On the 286 the memory is also in three places,
below the kernel, after the kernel and above 1M, and each segment must
lie in one of them. So `exec`, `sbrk`, `segalloc` and `segsize` work out
whether the process would fit with every other process swapped out,
placing its pieces as `swapin` would (`memfits`, `sys/sys/vm_proc.c`).
If it would not, they fail with `ENOMEM`, and a program too large for
the machine is told there is no memory. Without this check, such a
program would swap itself out and never come back.

With 1 MB this matters. 553K is free, with room for seven pieces of 64K
at most. The 16-bit `compress` needs 466K, and six of its pieces are 64K
each.

A process that cannot get memory to grow a segment, or to load a
program's code, swaps itself out. It is brought back when there is
room, with the segment at its new size. When there is no memory for the
child, `fork` writes the child's segments to the swap device directly
from the parent's, and then the child's user structure.

Getting memory can sleep, and so does writing to the swap device.
While `fork` makes a child, and while a process waits for the memory to
grow a segment, the swapper leaves that process where it is (`SLOCK`,
as during a transfer straight to or from the process's memory). `fork`
copies or writes the child from the addresses the parent's segments had
when it began, and a segment that is growing has its new size before it
has its new memory. `expandswap`, set in a kernel file with
`tools/kpatch.py`, is for testing this: each process that needs new
memory for a segment first asks the swapper to put it out, and the
swapper must refuse.

`fork` does not fail for want of memory, as 2.11BSD's does not. In
2.11BSD, when nothing is free, the parent's user structure and stack are
written out as the child's. On this system the child's user structure
and stack are not a copy of the parent's ([a new
process](#a-new-process)), and they need 3,584 bytes to be made in. When
not even that is free, the structure is made in a buffer from the buffer
pool and written to the swap device from there, and the one frame of its
stack from a second buffer (`unewout`, `sys/i286/machdep.c`). Until it
is written, the buffer is where `ps` finds the structure. A `vfork`
child is then written from the parent's memory, which is freed.
`forkswap`, set in a kernel file with `tools/kpatch.py`, makes every new
process this way, for testing.

The swap area is made of the swap device's space, then the space of each
partition added since the system started with
[`swapon(2)`](../usr/src/man/man2/swapon.2). (`swapon` is 4.3BSD's call,
in the slot 2.11BSD left for it.) A swap address is a sector number.
Each device's addresses start a little past the end of those before it,
so the swap map never joins two devices' space into one piece, and
`swap` and `exec`'s arguments find the device from the address (`swdev`,
`sys/vm_swp.c`). The addresses reach 65535 sectors, 32 MB, in all. The
install diskette's swap is 256K of memory, and `install` adds the hard
disk's swap partition.

## Which process runs

The scheduler is 2.11BSD's (`sys/kern_synch.c`), with three faults in
it fixed. Each kept a process waiting while others ran. Two were in
what the kernel does for a process that has slept more than a second,
and the third in what a new process starts with.

A sleeping process has the priority it went to sleep with, such as 30
while it waits for a child to end. That is better than the priority of
any process that is running its own program, which is 50 or more, so a
process that wakes finishes its work in the kernel before the others go
on. For a process that had slept more than a second, `updatepri`
replaced that priority with a program's. The code came from 4.3BSD,
where a process has a second field for its program's priority, and
2.11BSD has only the one. When two processes have the same priority,
the one made ready last runs first (`swtch`). So `init`, woken to
collect a process whose parent had ended, waited behind every newer
process. The shell leaves one such process each time it runs a pipeline
of three commands, and a loop of those pipelines filled the process
table in a few seconds. `updatepri` now leaves the priority of a
sleeping process alone.

Once a second the kernel lowers each process's count of the processor
time it has had, which is what its priority is worked out from. It
skips a process that has slept more than a second. `wakeup` set the
time slept back to zero and `setrun` did not. `setrun` is what ends a
sleep by its timeout, as in `select` and `sleep(3)`. After such a sleep
the count only rose, the process got the worst priority, and it stopped
running whenever two others had work to do. `setrun` sets the time
slept to zero now, as 4.4BSD's does.

A process's priority is worked out from that count: the more time a
process has had, the worse its priority. In 2.11BSD a new process
starts with a count of zero, which is the best priority a program can
have. A process that kept starting short programs, as a shell does in a
loop, so kept every process that computes from running for as long as
the loop went on. A process computing beside such a loop got under 2%
of the processor. Now a new process starts with its parent's count
(`newproc`), and when a process ends its parent takes on its count, if
that is more than the parent's own (`exit`). The count of a shell and
the short programs it runs one after another then rises as one
process's would. 4.4BSD does the first half the same way. For the
second it adds the child's count to the parent's, which counts the
parent's own time again for each child and soon gives a shell in a loop
the worst priority.

Two parents take on no count. One is a parent that has slept more than
a second when the child ends: a child that ran that long has paid for
its own time. Without this rule `inetd` took on the count of an `ftpd`
that had sent a file, and was slow to answer the next connection. The
other is `init`, which has to get back to its `wait` at once, and
collects processes that are not its doing.

When two processes have the same priority, the one made ready last
still runs first, as in 2.11BSD. Giving the tie to the process that had
waited longest was tried and is worse. A process that has just been
woken then waits behind the others once it is back in its program: a
process doing 33 ms of work at a time waited up to a second, where it
never waits now, and the telnet tests of `bench` ran 8% slower.

`tests/programs` checks the three fixes, with `wake-priority`,
`sleep-spin` and `fair-share`. `tests/soak` is the load that showed
them.

## Interrupts and their priority

The 286 has no interrupt priority levels of its own, so the kernel keeps
the level in a variable, `cpl`. The `spl` routines change `cpl` and
nothing else, so each is a handful of instructions. An interrupt request
whose level is not above `cpl` is deferred. Its line is masked at the
interrupt controller and recorded in `ipending`, and its handler runs
when `splx` or `spl0` lowers the level far enough. The clock's deferred
work (`softclock`) and the network's software interrupt (`netintr`, [the
network](network.md)) are requested and run the same way. A device's
handler is registered with `setirq`, which refuses a line that already
has a handler. The Ethernet cards' handlers are in the network code.
Each is marked in the same way as the functions given to `timeout`, and
is called through `KScall`, which gives it the network's data segment.

`splnet()` and the others raise the level and never lower it. Those
named with an underscore, `_splnet()` and the rest, set the level,
lower or higher, as the PDP-11 versions do. Upstream calls them where
it means to set the level. After a panic, `boot` and `tsleep` lower the
level so that disk interrupts come in while the disks are brought up to
date. `boot` also turns the processor's interrupts on, since an
exception in the kernel arrives with the processor's interrupts off.

A process runs at level 0. The PDP-11 does this by restoring the PS on
the way back to user mode. On the 286, `userret`, which every return
path to a process passes through, lowers the level.

Interrupt handlers run on a stack of their own, so a process's kernel
stack does not need room for them. On the way back to a process, if
another process should run, the kernel switches to it at that point.

## Counting

The kernel keeps upstream's statistics (`UCB_METER`), which `vmstat` and
`iostat` read ([programs that read the
kernel](porting.md#programs-that-read-the-kernel)). Each clock tick is
charged to user time, nice time, system time or idle time
(`gatherstats` in `sys/kern_clock.c`):

- A tick in a process's own code is user time or nice time, depending
  on the process's nice value.
- A tick in the kernel interrupted at level 0 with no process running
  is idle time. This is the kernel waiting in `idle()`.
- Any other tick in the kernel is system time.

On the PDP-11 the interrupted level is in the processor status word that
the interrupt saved. On the 286, `intr` records the interrupted level
for the clock (`intrcpl`). `idle()` sets `noproc`, which says that no
process is running, as the PDP-11 version does.

Traps and system calls are counted in `trap.c`. Interrupts, including
the software interrupts of the clock and the network, are counted in
`intr` and `spllower`. Context switches are counted in `swtch`, and
swaps where they happen. The disk drivers count each transfer and how
much data it moved. They also mark the drive busy while the transfer
lasts, and the clock counts that busy time too (`dk_xfer`, `dk_wds`,
`dk_busy`, `dk_time`).

## The time of day

The kernel takes the time once, as it starts, from the battery-backed
clock chip (`toyclk`, `clock.c`), and counts ticks from then on. The
chip keeps universal time, in BCD (two decimal digits to a byte) and by
the 24-hour clock, as the BIOS leaves it. What sets the chip, and when,
follows NetBSD (`kern_time.c`, `kern_todr.c`, `x86/isa/rtc.c`):

- `settimeofday` sets the chip from the new time (`resettodr`,
  `clock.c`). So `date`, `ntp -sf` and `timed` all set it. The chip is
  told to leave its registers alone (the SET bit of register B) while
  the seconds, minutes, hours, day of the week, day, month and
  two-digit year are written.
- `adjtime` moves the time without setting the chip. `boot` sets the
  chip before a restart or a halt if `adjtime` has been called since the
  chip was last set, unless the disks are not to be written
  (`RB_NOSYNC`) or the kernel has panicked. If `adjtime` was not called,
  the chip is left alone, because it counts by its own crystal, while
  the kernel loses any tick it misses.
- As the kernel starts, it does not believe a chip with no valid date,
  or one two days or more behind the root file system's last write. The
  kernel says so and takes the file system's time (`init_main.c`). This
  happens on a machine whose clock battery is flat.

The kernel does not write the century. The century is not one of the
chip's registers but a byte of the CMOS memory, at 0x32 on an AT and at
0x37 on a PS/2, and each of these machines keeps something else at the
other's address. `toyclk` does not read the century either, and takes a
year below 70 to be in this century. NetBSD writes the century only when
it finds it wrong. OpenBSD also sets the chip every 30 minutes. This
kernel does not, because that would replace the chip's count with the
kernel's. FreeBSD and OpenBSD can keep the chip in local time. This
kernel cannot, so DOS on the same machine shows universal time.

## Signals

To deliver a signal, the kernel resumes the process in the trampoline
code that the process named when it installed the handler. The
trampoline is the library's, for the process's memory model. If the
address the process named is not in one of its own code segments, the
process gets `SIGILL` instead (`sendsig`, `sys/i286/machdep.c`). The
handler's address is in DX:AX. On the process's stack are the signal
number, a code, the far address of a `struct sigcontext`, and that
context, which holds all the registers the process had. The trampoline
calls the handler and then calls `sigreturn` with the context.

`sigreturn` restores the registers from the context, which the process
may have changed. It refuses a context in which:

- CS is not one of the process's own code segments;
- SS is not one of its own writable data segments; or
- DS or ES is neither null nor a segment the process can read.

`sigreturn` also does not let the flags turn interrupts off or give the
process the I/O ports.

## The 287

When the system starts, the 287's driver, `npx` (`i286at/npx.c`), looks
for a 287 as FreeBSD's does. `npx` resets the 287 and has the 287 store
its control word and its status word, without waiting for the 287 to
answer. A 287 that is there stores what `fninit` leaves in those words,
and without a 287 the memory keeps what it held. The kernel prints one
of these lines:

```
npx0: at 0xf0 irq 13
npx0: not found, emulated
```

`sysctl hw.floatingpoint` is 1 with a 287 and 0 without.

The 287's registers belong to the last process that used it. When the
kernel switches to any other process, it tells the processor to trap on
the next 287 instruction. On that trap the kernel saves the registers
of the process that last used the 287 and loads those of the process
now running. A process that never uses the 287 costs nothing at a
switch.

A process starts with every 287 exception masked, as `fninit` leaves
them, so dividing by zero gives an infinity and no signal. A process
that unmasks an exception in the control word gets `SIGFPE` when the
exception happens, with code 16, the 287's exception. On an
AT-compatible machine, the PS/2 included, the error does not reach the
processor as exception 16. It is interrupt request 13, and the machine
holds the 287 busy until port 0xF0 is written, so the next 287
instruction of any process waits until the kernel has seen the error.
The kernel writes the port, clears the 287's exception flags, so that
the process can go on using the 287, and sends the signal (`npxintr`).
The error belongs to the process whose registers are in the 287. If
those registers were saved before the interrupt came, loading them again
raises the error again.

### Without a 287

Without a 287, the kernel has the processor trap on every 287
instruction and every `wait`. The trap goes to the emulator
(`i286/fpsim.c`, with its arithmetic in `i286/mch_fpsim.s`). The
emulator runs the instruction on the process's 287 registers, which it
keeps in the user structure as `fsave` stores them, and goes on with the
287 instructions that follow, so that a run of them costs one trap. The
instructions that compiled programs use most, on ordinary numbers, run
in assembly (`fpfast`). The rest, and any operand or result that needs
more, run in the C code. 2.11BSD's PDP-11 kernel ran floating point the
same way on a machine without floating-point hardware (`FPSIM`), and
Linux and FreeBSD did on a 386 without a 387. `vmstat -s` counts the
traps as floating point simulator faults. A core dump, `ptrace` and
`adb` see the registers as they would see a 287's.

The emulator gives the 287's results, to the bit. That includes its
precision and rounding control, its exceptions and their masked
responses, and its projective infinity. The emulator differs from a 287
in four ways:

- A denormal or unnormal operand is normalized first, as a 387 does.
- An unmasked exception leaves the destination and the stack as they
  were. The process gets `SIGFPE` when the instruction ends, with the
  exception flags cleared, as `npxintr` leaves them.
- `fptan` leaves 1 in ST(0) and the tangent in ST(1), as a 387 does.
- The transcendental instructions take operands outside the 287's limits,
  as a 387 does. For `fptan` this goes only so far, because the emulator
  doesn't first subtract multiples of pi from the angle. The 287's limit
  is pi/4. The emulator's tangent is correct up to about 10 radians, loses
  precision beyond that, and is wrong above about 20.

The emulator goes back to the process after 256 instructions, or sooner
if another process is to run, and the next trap carries on. Otherwise a
program whose 64K code segment holds nothing but 287 instructions would
keep the kernel for good.

The kernel variable `fpslow` keeps the emulator from the assembly, so
that the C code runs every instruction. `tests/fpu` sets it with
`tools/kpatch.py` for one of its boots, to check the C code against the
same results.

An emulated instruction is slower than the 287's. A loop of floating
point in `awk` takes about 17 times as long as with a 287, and
`tests/fpu/fpcheck.c` takes about 11 times as long. A program that uses
floating point now and then, as `w` does for the load averages, does not
notice.

A kernel built without the emulator (`FPSIM NO`,
[configuring](configuring.md#the-287)) sends `SIGFPE` with code 7, the
processor's exception, to a process that uses the 287 on a machine
without one, as FreeBSD does.

## Not settled

It is not known how large the kernel stacks need to be. The tests use at
most 61% of a process's kernel stack and 36% of the interrupt stack
(above), but a path that no test takes may use more.
