#!/usr/bin/env python3
"""Say how much of each kernel stack the running kernel has used, read
from outside the machine.

tests/harness/runtest.py calls report() at the end of a run when STACKS
in the environment names the kernel that ran.

When the kernel starts, it fills its stacks with STKGUARD (startup, in
usr/src/sys/i286/machdep.c): the kernel stack in each slot, from the last
word of the user structure up, and the interrupt stack, from the word
below the interrupt stack up.  The deepest word that no longer holds that
value is as far as the stack has reached since then.  The limits:

- A slot is shared by the processes given it, so its figure is the
  most that any of them used.  The first slot is the swapper's.
- The top of the first slot's stack, where the kernel was running when
  it filled the stacks, is not filled, and does not count.
- A word that was reserved but never written, or written with the
  same value, looks unused.  So a figure can be a few bytes low, or
  more below a local array that was not filled.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kprof    # noqa: E402


def database(ask, exe, dseg):
    """The physical address of the kernel's data segment, segment DSEG of
    EXE, or None if the machine is not running that kernel."""
    r = ask("regs")
    slot = kprof.GDT_KERNEL + dseg - 1
    if not r["cr0"] & 1 or r["gdtr_limit"] < slot * 8 + 7:
        return None
    d = bytes.fromhex(ask("memr %d 8" % (r["gdtr_base"] + slot * 8))["data"])
    limit, lo, mid, access = struct.unpack_from("<HHBB", d)
    if limit != exe.segs[dseg - 1][3] - 1 or access & 0x98 != 0x90:
        return None
    return lo | mid << 16


def used(m, start, fill):
    """How many bytes at the top of M a stack has used: the words from
    START up that hold FILL are the ones it has not reached."""
    o = start
    while o < len(m) and struct.unpack_from("<H", m, o)[0] == fill:
        o += 2
    return len(m) - o


def report(ask, kernel):
    """What the kernel KERNEL, running in the machine that ASK sends
    requests to, has used of each stack: a line for each slot, then one
    for the interrupt stack."""
    exe = kprof.Exe(kernel)
    dseg, uslot = exe.syms["_uslot"]
    nslot, usize, ubytes = (exe.word(n) for n in ("_nslot", "_usize", "_ubytes"))
    _seg, guard = exe.syms["_intguard"]
    _seg, top = exe.syms["_intstack"]
    base = database(ask, exe, dseg)
    if base is None:
        return "the machine is not running %s\n" % kernel
    slots = bytes.fromhex(ask("memr %d %d" % (base + uslot, nslot * ubytes))["data"])
    intr = bytes.fromhex(ask("memr %d %d" % (base + guard, top - guard))["data"])
    fill = struct.unpack_from("<H", intr)[0]
    out = []
    for n in range(nslot):
        s = slots[n * ubytes:(n + 1) * ubytes]
        if struct.unpack_from("<H", s, usize - 2)[0] != fill:
            out.append("slot %d: overflowed\n" % n)
        else:
            out.append("slot %d: %d of %d bytes\n" % (n, used(s, usize, fill), ubytes - usize))
    out.append("interrupt stack: %d of %d bytes\n" % (used(intr, 2, fill), top - guard - 2))
    return "".join(out)
