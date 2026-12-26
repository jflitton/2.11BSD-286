#!/usr/bin/env python3
"""Say how much of a program's data segment is free.

usage: dsfree.py EXECUTABLE [MINIMUM]

EXECUTABLE is in the system's format (docs/executable-format.md).  The
program's data segment is the one DS holds when the program starts.
A segment is at most 64K, so what is free is 65,536 bytes less the
segment's size in memory and the stack the header asks for.  The
kernel's build prints this for the kernel, whose near variables and
tables all share that one segment (sys/conf/param.c).

With MINIMUM, fewer free bytes than that is an error.  The build of the
kernel as shipped gives one (sys/conf/Make.host), so that a change
which uses up the room stops the build.
"""
import struct
import sys

HDR = "<HHHHHHHHLL"
SEG = "<HHLL"


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    path = sys.argv[1]
    minimum = int(sys.argv[2]) if len(sys.argv) == 3 else 0
    b = open(path, "rb").read()
    (magic, _model, nseg, _eseg, _eoff, dseg, stack, _r, _syms,
     _strs) = struct.unpack_from(HDR, b, 0)
    if magic != 0x0286:
        sys.exit("%s: not an executable" % path)
    if not 1 <= dseg <= nseg:
        sys.exit("%s: no data segment" % path)
    _kind, _r, _filesz, memsz = struct.unpack_from(
        SEG, b, struct.calcsize(HDR) + (dseg - 1) * struct.calcsize(SEG))
    free = 0x10000 - memsz - stack
    print("%s: %d bytes of the data segment free" % (path, free))
    if free < minimum:
        sys.exit("%s: that is less than %d.  Make room in the data segment"
                 " (sys/conf/param.c)" % (path, minimum))


if __name__ == "__main__":
    main()
