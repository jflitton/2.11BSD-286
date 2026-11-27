#!/usr/bin/env python3
"""Make a library of the system's object files, as ar and ranlib would.

usage: ar.py LIB.a FILE.o ...
       ar.py -t LIB.a

LIB.a is made new from the files, in the order given, with the table
of contents that ranlib makes and ld wants (__.SYMDEF) first.  The
archive format is ar(5) and the table's is ranlib(5), as
usr/include/ar.h and ranlib.h define them.  The objects are the
system's own (a.out.h), as its assembler writes them
(usr/src/bin/as/i286).  This script is for the build host, which has
the system's assembler and linker compiled for it, but not ar and
ranlib.  On the system, ar and ranlib make the same library.

Every member's date and owner are 0, and its mode is 644, so the same
files always make the same library.  A member that is not an object,
libU77's ioinit.f, has no entries in the table, since ranlib skips
it.  A library of the cross compiler's objects (OMF), which the
system's Makefiles make when the system is built with the cross
compiler (tools/build), has no table: that linker builds its own
(tools/cc).

-t lists a library's members, and the symbols the table has for each.
"""
import os
import struct
import sys

ARMAG = b"!<arch>\n"
ARFMAG = b"`\n"
SYMDEF = "__.SYMDEF"
A_OBJECT = 0x0186
N_EXT, N_TYPE = 0x20, 0x1F


def fail(msg):
    sys.stderr.write("ar.py: %s\n" % msg)
    sys.exit(1)


def header(name, size):
    """The 60-byte header before a member.  A name that is too long for
    the header, or has a blank in it, goes before the member's contents
    instead."""
    raw = name.encode()
    if len(raw) > 16 or b" " in raw:
        first = b"#1/%-13d" % len(raw)
        size += len(raw)
        extra = raw
    else:
        first = b"%-16s" % raw
        extra = b""
    h = first + b"%-12d%-6d%-6d%-8o%-10d" % (0, 0, 0, 0o644, size) + ARFMAG
    assert len(h) == 60
    return h, extra


def symbols(path, data):
    """The names an object defines for other files, including its common
    storage, in the order of its symbol table."""
    if len(data) < 60:
        fail("%s: not an object file" % path)
    (magic, _m, nseg, _es, _eo, _d, _s, _u,
     nsyms, nstrs) = struct.unpack_from("<HHHHHHHHLL", data, 0)
    if magic != A_OBJECT or not 3 <= nseg <= 31:
        fail("%s: not an object file" % path)
    off = 24 + 12 * nseg
    for i in range(nseg):
        _t, nrel, filesz, _mem = struct.unpack_from("<HHLL", data, 24 + 12 * i)
        off += filesz + (filesz & 1) + 6 * nrel
    strs = data[off + nsyms:off + nsyms + nstrs]
    names = []
    for k in range(nsyms // 8):
        strx, ntype, _seg, val = struct.unpack_from("<LBbH", data, off + 8 * k)
        if not strx or not ntype & N_EXT:
            continue
        if ntype & N_TYPE == 0 and not val:
            continue
        names.append(strs[strx:strs.index(b"\0", strx)])
    return names


def ours(data):
    """Whether DATA is one of the system's own objects."""
    return len(data) >= 2 and struct.unpack_from("<H", data, 0)[0] == A_OBJECT


def make(lib, files):
    write(lib, [(os.path.basename(f), open(f, "rb").read()) for f in files])


def write(lib, contents):
    """Make LIB new from the members, each a (name, contents) pair, in
    order, with the table first if any member is one of the system's
    objects."""
    members = []            # (header, contents, names)
    seen = set()
    table = any(ours(data) for _name, data in contents)
    for name, data in contents:
        if name in seen:
            fail("%s: two members of that name" % name)
        seen.add(name)
        h, extra = header(name, len(data))
        members.append((h, extra + data,
                        symbols(name, data) if ours(data) else []))
    if not table:
        out = bytearray(ARMAG)
        for h, data, _names in members:
            out += h + data + (b"\n" if len(data) & 1 else b"")
        with open(lib, "wb") as f:
            f.write(out)
        return
    nsym = sum(len(m[2]) for m in members)
    strlen = sum(len(n) + 1 for m in members for n in m[2])
    ransize = 4 + 8 * nsym + 4 + strlen
    pad = ransize & 1
    ransize += pad
    first = len(ARMAG) + 60 + ransize
    out = bytearray(ARMAG)
    out += header(SYMDEF, ransize)[0]
    out += struct.pack("<L", 8 * nsym)
    pos = first
    strx = 0
    for h, data, names in members:
        for n in names:
            out += struct.pack("<LL", strx, pos)
            strx += len(n) + 1
        pos += len(h) + len(data) + (len(data) & 1)
    out += struct.pack("<L", strlen)
    for _h, _data, names in members:
        for n in names:
            out += n + b"\0"
    if pad:
        out += b"\n"
    assert len(out) == first
    for h, data, _names in members:
        out += h + data
        if len(data) & 1:
            out += b"\n"
    with open(lib, "wb") as f:
        f.write(out)


def read(lib):
    """Each member of LIB except the table, as (name, contents)."""
    b = open(lib, "rb").read()
    if b[:8] != ARMAG:
        fail("%s: not a library" % lib)
    pos = 8
    out = []
    while pos + 60 <= len(b):
        h = b[pos:pos + 60]
        if h[58:60] != ARFMAG:
            fail("%s: bad header at %d" % (lib, pos))
        size = int(h[48:58])
        name = h[:16].rstrip().decode()
        data = pos + 60
        n = 0
        if name.startswith("#1/"):
            n = int(name[3:])
            name = b[data:data + n].decode()
        if name != SYMDEF:
            out.append((name, b[data + n:pos + 60 + size]))
        pos += 60 + size + (size & 1)
    return out


def table(lib):
    b = open(lib, "rb").read()
    if b[:8] != ARMAG:
        fail("%s: not a library" % lib)
    pos = 8
    syms = {}
    while pos + 60 <= len(b):
        h = b[pos:pos + 60]
        if h[58:60] != ARFMAG:
            fail("%s: bad header at %d" % (lib, pos))
        size = int(h[48:58])
        name = h[:16].rstrip().decode()
        data = pos + 60
        if name.startswith("#1/"):
            n = int(name[3:])
            name = b[data:data + n].decode()
            data += n
        if name == SYMDEF:
            n = struct.unpack_from("<L", b, data)[0] // 8
            strs = data + 4 + 8 * n + 4
            for k in range(n):
                strx, off = struct.unpack_from("<LL", b, data + 4 + 8 * k)
                s = b[strs + strx:b.index(b"\0", strs + strx)].decode()
                syms.setdefault(off, []).append(s)
        else:
            print("%s: %s" % (name, " ".join(syms.get(pos, []))))
        pos += 60 + size + (size & 1)


def main():
    a = sys.argv[1:]
    if len(a) == 2 and a[0] == "-t":
        table(a[1])
    elif len(a) >= 2 and not a[0].startswith("-"):
        make(a[0], a[1:])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
