#!/usr/bin/env python3
"""Check that two assemblers made the same object from one file.

usage: objcmp.py NASM.o AS.o

NASM.o is NASM's output (-f obj, the format the cross tools use).  AS.o
is the system's own assembler's output for the same source
(usr/src/bin/as/i286, a.out.h).  The two match if:
- the text, data and bss are the same, byte for byte;
- the same words in them are relocated, in the same way and against
  the same target;
- they define the same global symbols, with the same values;
- they ask for the same common storage.

The two object formats store the value added to a relocated address
differently.  NASM lists every name it was told is external, while the
system's assembler lists only those that are used.  The comparison
allows for both.

Each NASM segment belongs to the text, data or bss according to its
class.  Segments of one class follow each other in the order the file
names them, as in the system's assembler.  A segment of any other class
is a named segment in both formats.  It is compared by name, together
with the group it is in.  When a program runs, the data and bss are one
segment, which NASM calls DGROUP.  Likewise the segments of any other
group are one segment, so a selector for one of them is the selector
of the group.  The program's entry point (..start) is a symbol in one
format and not in the other, so it is not compared.

Exit status is 0 if the objects match.  Otherwise the differences are
printed.
"""
import struct
import sys

SECT = {"CODE": 1, "DATA": 2, "BEGDATA": 2, "BSS": 3}
R_OFF, R_SEG, R_PCREL, R_EXT = 1, 2, 3, 0x10
N_EXT, N_GRPNAME, N_SEGNAME = 0x20, 0x1D, 0x1E


class Obj:
    """One object file.  A segment is 1, 2 or 3 for the text, data and
    bss, or the name of a named segment."""
    def __init__(self):
        self.data = {1: bytearray(), 2: bytearray(), 3: bytearray()}
        self.size = {1: 0, 2: 0, 3: 0}
        self.group = {}         # a named segment's group
        self.relocs = set()     # (sect, addr, kind, target, addend)
        self.globals = set()    # (name, sect, value)
        self.commons = set()    # (name, size)

    def normalize(self):
        """Map each selector relocation to what it selects.  The data,
        the bss and DGROUP all map to the program's data segment.  A
        segment in a group maps to the group's name."""
        rel = set()
        for sect, addr, kind, target, field in self.relocs:
            if kind == R_SEG:
                if target == 3:
                    target = 2
                elif isinstance(target, str) and target in self.group:
                    target = "group " + self.group[target]
                if target == "group DGROUP":
                    target = 2
            rel.add((sect, addr, kind, target, field))
        self.relocs = rel


def read_omf(path):
    b = open(path, "rb").read()
    o = Obj()
    lnames = [None]
    segs = [None]               # (sect, base)
    grps = [None]
    exts = [None]
    last = None                 # (sect, offset) of the last LEDATA
    i = 0

    def index(body, p):
        if body[p] & 0x80:
            return ((body[p] & 0x7F) << 8) | body[p + 1], p + 2
        return body[p], p + 1

    def name(body, p):
        n = body[p]
        return body[p + 1:p + 1 + n].decode("latin-1"), p + 1 + n

    while i + 3 <= len(b):
        t = b[i]
        n = struct.unpack_from("<H", b, i + 1)[0]
        body = b[i + 3:i + 3 + n - 1]
        i += 3 + n
        if t in (0x80, 0x88):                   # THEADR COMENT
            pass
        elif t == 0x9A:                         # GRPDEF
            g, p = index(body, 0)
            grps.append(lnames[g])
            while p < len(body):
                p += 1                          # 0xFF: a segment follows
                k, p = index(body, p)
                if isinstance(segs[k][0], str):
                    o.group[segs[k][0]] = lnames[g]
        elif t == 0x96:                         # LNAMES
            p = 0
            while p < len(body):
                s, p = name(body, p)
                lnames.append(s)
        elif t == 0x98:                         # SEGDEF
            acbp = body[0]
            p = 1
            if acbp >> 5 == 0:
                p += 3
            length = struct.unpack_from("<H", body, p)[0]
            p += 2
            segname, p = index(body, p)
            cls, p = index(body, p)
            sect = SECT.get(lnames[cls], lnames[segname])
            if acbp & 2:
                length = 0x10000
            if sect not in o.size:
                o.size[sect] = 0
                o.data[sect] = bytearray()
            base = o.size[sect]
            segs.append((sect, base))
            o.size[sect] = base + length
            if sect != 3:
                o.data[sect] += bytearray(length)
        elif t == 0x8C:                         # EXTDEF
            p = 0
            while p < len(body):
                s, p = name(body, p)
                _, p = index(body, p)
                exts.append(s)
        elif t == 0xB0:                         # COMDEF
            p = 0
            while p < len(body):
                s, p = name(body, p)
                _, p = index(body, p)
                p += 1
                v = body[p]
                p += 1
                if v == 0x81:
                    v = struct.unpack_from("<H", body, p)[0]
                    p += 2
                elif v == 0x84:
                    v = int.from_bytes(body[p:p + 3], "little")
                    p += 3
                elif v == 0x88:
                    v = struct.unpack_from("<L", body, p)[0]
                    p += 4
                exts.append(s)
                o.commons.add((s, v))
        elif t == 0x90:                         # PUBDEF
            _, p = index(body, 0)
            seg, p = index(body, p)
            if seg == 0:
                p += 2
            while p < len(body):
                s, p = name(body, p)
                off = struct.unpack_from("<H", body, p)[0]
                p += 2
                _, p = index(body, p)
                if seg:
                    o.globals.add((s, segs[seg][0], segs[seg][1] + off))
                else:
                    o.globals.add((s, 0, off))
        elif t == 0xA0:                         # LEDATA
            seg, p = index(body, 0)
            off = struct.unpack_from("<H", body, p)[0]
            p += 2
            sect, base = segs[seg]
            off += base
            o.data[sect][off:off + len(body) - p] = body[p:]
            last = (sect, off)
        elif t == 0x9C:                         # FIXUPP
            p = 0
            while p < len(body):
                if not body[p] & 0x80:
                    sys.exit("%s: a thread in a FIXUPP" % path)
                locat = (body[p] << 8) | body[p + 1]
                fix = body[p + 2]
                p += 3
                segrel = locat & 0x4000
                loctype = (locat >> 10) & 0xF
                where = last[1] + (locat & 0x3FF)
                frame = (fix >> 4) & 7
                if not fix & 0x80 and frame < 3:
                    _, p = index(body, p)
                method = fix & 3
                datum, p = index(body, p)
                if not fix & 4:
                    sys.exit("%s: a FIXUPP with a displacement" % path)
                sect = last[0]
                d = o.data[sect]
                field = struct.unpack_from("<H", d, where)[0]
                if method == 0:
                    target = segs[datum][0]
                    field = (field + segs[datum][1]) & 0xFFFF
                elif method == 2:
                    target = exts[datum]
                elif loctype == 2:
                    target = "group " + grps[datum]
                else:
                    sys.exit("%s: a FIXUPP against a group" % path)
                if loctype == 2:
                    kind = R_SEG
                    field = 0
                elif loctype in (1, 5):
                    kind = R_OFF if segrel else R_PCREL
                else:
                    sys.exit("%s: a FIXUPP of type %d" % (path, loctype))
                struct.pack_into("<H", d, where, 0)
                o.relocs.add((sect, where, kind, target, field))
        elif t in (0x8A, 0x8B):                 # MODEND
            break
        else:
            sys.exit("%s: record %#x" % (path, t))
    return o


def read_obj(path):
    b = open(path, "rb").read()
    (magic, model, nseg, _e, _o, _d, _s, _u,
     nsyms, nstrs) = struct.unpack_from("<HHHHHHHHLL", b, 0)
    if magic != 0x0186 or nseg < 3:
        sys.exit("%s: not an object" % path)
    o = Obj()
    off = 24 + 12 * nseg
    nrel = {}
    data = {}
    for s in range(1, nseg + 1):
        _t, n, filesz, memsz = struct.unpack_from("<HHLL", b, 24 + 12 * (s - 1))
        nrel[s] = n
        data[s] = (bytearray(b[off:off + filesz]), memsz)
        off += filesz + (filesz & 1)
    rels = {}
    for s in range(1, nseg + 1):
        rels[s] = [struct.unpack_from("<HHH", b, off + 6 * k)
                   for k in range(nrel[s])]
        off += 6 * nrel[s]
    strs = b[off + nsyms:off + nsyms + nstrs]
    syms = []
    key = {1: 1, 2: 2, 3: 3}
    for k in range(nsyms // 8):
        strx, ntype, seg, val = struct.unpack_from("<LBbH", b, off + 8 * k)
        nm = strs[strx:strs.index(b"\0", strx)].decode("latin-1")
        syms.append((nm, ntype, seg, val))
        if ntype == N_SEGNAME:
            key[seg] = nm
    for nm, ntype, seg, val in syms:
        if ntype == N_GRPNAME:
            o.group[key[seg]] = nm
        elif ntype == N_EXT and val:
            o.commons.add((nm, val))
        elif ntype & N_EXT and ntype != N_EXT and nm[:2] != "..":
            # the type gives the segment: N_TEXT is 2, the text is 1
            t = ntype & 0x1F
            o.globals.add((nm, key[seg] if seg else
                           t - 1 if 2 <= t <= 4 else 0, val))
    for s in range(1, nseg + 1):
        d, memsz = data[s]
        if s != 3:
            d += bytearray(memsz - len(d))
        o.data[key[s]] = d
        o.size[key[s]] = memsz
    for s in range(1, nseg + 1):
        d = o.data[key[s]]
        prev = -1
        for addr, sym, rtype in rels[s]:
            if addr <= prev:
                sys.exit("%s: relocation out of order" % path)
            prev = addr
            kind = rtype & 0xF
            field = struct.unpack_from("<H", d, addr)[0]
            if rtype & R_EXT:
                target = syms[sym][0]
            else:
                target = key[sym]
            if kind == R_PCREL:
                field = (field + addr + 2) & 0xFFFF
            struct.pack_into("<H", d, addr, 0)
            o.relocs.add((key[s], addr, kind, target, field))
    return o


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    a = read_omf(sys.argv[1])
    b = read_obj(sys.argv[2])
    a.normalize()
    b.normalize()
    bad = 0
    names = {1: "text", 2: "data", 3: "bss"}
    for s in sorted(set(a.size) | set(b.size), key=str):
        if s not in a.size or s not in b.size:
            print("segment %s is %s's only" % (s, "NASM" if s in a.size
                                               else "as"))
            bad = 1
        elif a.size[s] != b.size[s]:
            print("%s: %d bytes and %d" % (names.get(s, s), a.size[s],
                                           b.size[s]))
            bad = 1
        elif a.data[s] != b.data[s]:
            for k in range(len(a.data[s])):
                if a.data[s][k] != b.data[s][k]:
                    break
            print("%s: differ at %#x: %s and %s" %
                  (names.get(s, s), k, a.data[s][k:k + 8].hex(),
                   b.data[s][k:k + 8].hex()))
            bad = 1
    if a.group != b.group:
        print("groups: %s and %s" % (a.group, b.group))
        bad = 1
    for what, x, y in (("relocation", a.relocs, b.relocs),
                       ("global", a.globals, b.globals),
                       ("common", a.commons, b.commons)):
        if x != y:
            for r in sorted(x - y, key=str)[:5]:
                print("%s only NASM has: %s" % (what, (r,)))
            for r in sorted(y - x, key=str)[:5]:
                print("%s only as has: %s" % (what, (r,)))
            bad = 1
    sys.exit(bad)


if __name__ == "__main__":
    main()
