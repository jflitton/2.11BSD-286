#!/usr/bin/env python3
"""Estimate how deep a program's calls go into its stack, from its
code, and say which programs may need more stack than they have.

usage: stackuse.py [-a] FILE|DIRECTORY...

Each FILE, and each file under each DIRECTORY, is a program in the
system's format with its symbol table (docs/executable-format.md).  In
a directory, files that are not such programs are skipped.  The stack
is the size the header gives, which ld's -stack sets; a program that
goes past it gets SIGSEGV (docs/processes.md).  tools/build/build.sh
runs stackuse.py on OUT/syms, where the build keeps each program with
its symbols, and warns of each program that stackuse.py prints.

The estimate is the deepest chain of direct calls among the program's
functions:

- A function uses what its first instructions push and reserve: the
  registers it saves, and ENTER's frame or push bp; mov bp,sp; sub
  sp,N.  And its return address: 2 bytes in the small model, 4 in the
  others.
- A call is a near call (E8) or a far call (9A), read from the code
  an instruction at a time.  A call through a pointer is not seen, so
  a function called only that way, such as a signal handler, counts as
  if nothing called it.
- A static function has no symbol in a program from the cross
  compiler, or one linked with ld -X.  It is found from its prologue
  or from a call to it, and named by its address, segment:offset.
- A function that can call itself, directly or through others, counts
  once.  The program's input decides how many times such a function
  calls itself.
- Not counted: the arguments each call pushes, a few bytes each.

So the estimate can be low, and it can be high when the deepest chain
is one the program never takes.

Prints a line for each program whose estimate is more than its stack,
or for each program with -a: its stack, the estimate, and the chain,
each function with the bytes it uses.  A * marks a function that can
call itself.
"""
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kprof    # noqa: E402

A_SMALL = 1             # usr/src/sys/h/exec.h
A_LOWSTACK = 1
PUSH = set(range(0x50, 0x58)) | {0x06, 0x0E, 0x16, 0x1E}
SAVE = set(range(0x50, 0x58)) | {0x06, 0x1E}    # what a prologue pushes
# Making a frame: ENTER size,0, or push bp; mov bp,sp.
ENTER = re.compile(rb"\xc8..\x00|\x55\x89\xe5|\x55\x8b\xec", re.S)


def word(code, i):
    return struct.unpack_from("<H", code, i)[0]


def frame(code, at):
    """The bytes that the first instructions of the function at AT in
    CODE push and reserve."""
    n = 0
    i = at
    while i < len(code):
        op = code[i]
        if op in PUSH:                              # push reg
            n, i = n + 2, i + 1
        elif op == 0x6A:                            # push imm8
            n, i = n + 2, i + 2
        elif op == 0x68:                            # push imm16
            n, i = n + 2, i + 3
        elif op == 0xC8 and i + 4 <= len(code):     # enter size,0
            n, i = n + 2 + word(code, i + 1), i + 4
        elif code[i:i + 2] in (b"\x8b\xec", b"\x89\xe5"):   # mov bp,sp
            i += 2
        elif code[i:i + 2] == b"\x83\xec" and i + 3 <= len(code):
            n, i = n + struct.unpack_from("<b", code, i + 2)[0], i + 3
        elif code[i:i + 2] == b"\x81\xec" and i + 4 <= len(code):
            n, i = n + word(code, i + 2), i + 4     # sub sp,n
        else:
            break
    return n


def _opcodes():
    """For each first byte of an instruction: whether a ModR/M byte
    follows it, and how many bytes of immediate data or address follow
    that."""
    modrm = set(range(0x80, 0x90)) | set(range(0xD0, 0xD4)) \
        | set(range(0xD8, 0xE0)) | {0x62, 0x63, 0x69, 0x6B, 0xC0, 0xC1,
                                    0xC4, 0xC5, 0xC6, 0xC7, 0xF6, 0xF7,
                                    0xFE, 0xFF}
    imm = dict.fromkeys(range(0x70, 0x80), 1)
    imm.update(dict.fromkeys(range(0xB0, 0xB8), 1))
    imm.update(dict.fromkeys(range(0xB8, 0xC0), 2))
    imm.update(dict.fromkeys(range(0xE0, 0xE8), 1))
    for op in range(0x00, 0x40, 8):
        modrm |= {op, op + 1, op + 2, op + 3}
        imm[op + 4], imm[op + 5] = 1, 2
    imm.update({0x68: 2, 0x69: 2, 0x6A: 1, 0x6B: 1, 0x80: 1, 0x81: 2,
                0x82: 1, 0x83: 1, 0x9A: 4, 0xA0: 2, 0xA1: 2, 0xA2: 2,
                0xA3: 2, 0xA8: 1, 0xA9: 2, 0xC0: 1, 0xC1: 1, 0xC2: 2,
                0xC6: 1, 0xC7: 2, 0xC8: 3, 0xCA: 2, 0xCD: 1, 0xD4: 1,
                0xD5: 1, 0xE8: 2, 0xE9: 2, 0xEA: 4, 0xEB: 1})
    return [op in modrm for op in range(256)], \
        [imm.get(op, 0) for op in range(256)]


MODRM, IMM = _opcodes()
PREFIX = {0x26, 0x2E, 0x36, 0x3E, 0xF0, 0xF2, 0xF3}
DISP = [(1, 1, 1, 1, 1, 1, 3, 1), (2,) * 8, (3,) * 8, (1,) * 8]


def length(code, i):
    """The length of the 286 instruction at I in CODE, which has room
    after its end for any instruction to finish."""
    n = i
    while code[n] in PREFIX and n < i + 4:
        n += 1
    op = code[n]
    n += 1
    if op == 0x0F:                      # LAR, LSL, LGDT and the others
        n += 1
        if code[n - 1] <= 3:
            m = code[n]
            n += DISP[m >> 6][m & 7]
    elif MODRM[op]:
        m = code[n]
        n += DISP[m >> 6][m & 7]
        if op in (0xF6, 0xF7) and not m & 0x30:     # TEST rm,imm
            n += 1 if op == 0xF6 else 2
    return n + IMM[op] - i


def targets(code, start, end, seg):
    """The places (segment, offset) that the code from START to END of
    segment SEG calls directly.  The code is read an instruction at a
    time, so data among it can be read as instructions."""
    found = set()
    i = start
    while i < end:
        # wlink makes a far call to the same segment push cs; ds call
        # near, the prefix keeping it five bytes long.
        p = i
        while code[p] in PREFIX and p < i + 4:
            p += 1
        if code[p] == 0xE8:
            found.add((seg, (p + 3 + struct.unpack_from("<h", code, p + 1)[0])
                       & 0xFFFF))
        elif code[p] == 0x9A:
            off, sel = struct.unpack_from("<HH", code, p + 1)
            # A far call's selector names an LDT slot, at user level.
            if sel & 7 == 7:
                found.add((sel >> 3, off))
        i += length(code, i)
    return found


def ends(code, at):
    """Whether the instruction before AT in CODE can end a function: a
    return, a jump, or HLT."""
    if code[at - 1] in (0xC3, 0xCB, 0xF4):
        return True
    if at >= 3 and code[at - 3] in (0xC2, 0xCA, 0xE9):
        return True
    if at >= 2 and code[at - 2] == 0xEB:
        return True
    # A jump through a register or memory: FF /4 or FF /5, with no
    # displacement, one byte, or two.
    for n, mods in ((2, (0x00, 0xC0)), (3, (0x40,)), (4, (0x80, 0x00))):
        if at >= n and code[at - n] == 0xFF:
            m = code[at - n + 1]
            direct = m & 0xC7 == 0x06
            if (m >> 3 & 7 in (4, 5) and m & 0xC0 in mods
                    and direct == (n == 4 and m & 0xC0 == 0)):
                return True
    return False


def prologues(code):
    """Where functions seem to start in CODE: each saves registers and
    makes a frame, and the code before it ends a function, perhaps with
    a zero byte after that pads to a word."""
    found = set()
    for m in ENTER.finditer(code):
        at = m.start()
        while at >= 4:
            if ends(code, at) or (code[at - 1] == 0 and ends(code, at - 1)):
                found.add(at)
                break
            if code[at - 1] not in SAVE:
                break
            at -= 1
    return found


def analyze(path):
    """(stack, estimate, chain) for the program at PATH: the chain is
    [(name, bytes, can call itself)].  None if the program has no stack
    below its data."""
    exe = kprof.Exe(path)
    (_magic, model, _nseg, _es, _eo, _ds, stack, flags, _sy, _st) = \
        struct.unpack_from(kprof.HDR, exe.b, 0)
    if not flags & A_LOWSTACK or not stack:
        return None
    ret = 2 if model == A_SMALL else 4
    code = {}
    for seg in exe.text:
        _code, off, filesz, _memsz = exe.segs[seg - 1]
        # With room after the end for an instruction to finish.
        code[seg] = exe.b[off:off + filesz] + bytes(8)
    names = {(seg, at): name
             for seg, lst in exe.text.items() for at, name in lst}
    named = set(names)
    # The cross compiler leaves its static functions out of the symbol
    # table, as ld -X does.  Find where each starts from its first
    # instructions, and from the calls to it, and name it by its
    # address.  A function found from a call is read for its own calls
    # in turn.
    for seg in code:
        for at in prologues(code[seg]):
            names.setdefault((seg, at), "%d:%04x" % (seg, at))
    for _pass in range(5):
        callees = {}
        for seg in code:
            lst = sorted(at for s, at in names if s == seg)
            for k, at in enumerate(lst):
                end = lst[k + 1] if k + 1 < len(lst) else len(code[seg]) - 8
                callees[(seg, at)] = targets(code[seg], at, end, seg)
        new = {t for ts in callees.values() for t in ts
               if t not in names and t[0] in code
               and t[1] < len(code[t[0]]) - 8}
        if not new:
            break
        for t in new:
            names[t] = "%d:%04x" % t
    called = set()
    size = {}
    for f in callees:
        callees[f] &= callees.keys()
        called |= callees[f]
        size[f] = frame(code[f[0]], f[1]) + ret
    if not callees:
        return stack, 0, []

    # The deepest chain from each function.  A function already on the
    # chain being followed counts nothing more.
    memo, best, onpath = {}, {}, set()
    sys.setrecursionlimit(max(sys.getrecursionlimit(), 4 * len(callees) + 100))

    def depth(f):
        if f in memo:
            return memo[f]
        if f in onpath:
            return 0
        onpath.add(f)
        d = 0
        for g in callees[f]:
            e = depth(g)
            if e > d:
                d, best[f] = e, g
        onpath.discard(f)
        memo[f] = size[f] + d
        return memo[f]

    # A chain starts at a function with a name, or at one that the
    # program calls.  Data can look like the start of a function.
    top = max((f for f in callees if f in called or f in named),
              key=lambda f: (depth(f), names[f]))

    def recursive(f):
        seen, todo = set(), list(callees[f])
        while todo:
            g = todo.pop()
            if g == f:
                return True
            if g not in seen:
                seen.add(g)
                todo.extend(callees[g])
        return False

    chain, f = [], top
    while f is not None and f not in [c for c, _ in chain]:
        chain.append((f, size[f]))
        f = best.get(f)
    return stack, memo[top], [(names[f], n, recursive(f)) for f, n in chain]


def show(path, r):
    stack, deep, chain = r
    name = os.path.basename(path)
    print("%s: stack %d, deepest calls %d: %s" % (
        name, stack, deep, " > ".join(
            "%s%s %d" % (n[1:] if n.startswith("_") else n,
                         "*" if rec else "", b)
            for n, b, rec in chain)))


def main():
    a = sys.argv[1:]
    every = False
    if a and a[0] == "-a":
        every = True
        a = a[1:]
    if not a or any(x.startswith("-") for x in a):
        sys.exit(__doc__)
    for x in a:
        if os.path.isdir(x):
            paths = sorted(os.path.join(d, f) for d, _dn, fn in os.walk(x)
                           for f in fn)
        else:
            paths = [x]
        for p in paths:
            try:
                r = analyze(p)
            except (OSError, ValueError, struct.error) as e:
                if p == x:
                    sys.exit("stackuse: %s" % e)
                continue
            if r is None:
                if p == x:
                    sys.exit("stackuse: %s: has no stack below its data" % p)
                continue
            if every or r[1] > r[0]:
                show(p, r)


if __name__ == "__main__":
    main()
