#!/usr/bin/env python3
"""Write the files tests/programs/checks gives gunzip and gzip, into DIR.

usage: gzfiles.py DIR

gz.txt is about 56K of text, more than deflate's 32K window, in which
the same lines come again 28K later.  Each .gz is made here by Python's
zlib, so that gunzip is held to another program's output:

    gz.gz     gz.txt at level 9, with every field a header may have:
              extra data, a name, a comment and the header's CRC
    parts.gz  gz.txt as four members: at level 6, empty, at level 0 in
              stored blocks, and at level 9
    hi.gz     two short lines, in one block of deflate's fixed codes

and five that are wrong, made from the first 2K of gz.txt:

    crc.gz    the CRC in the trailer
    len.gz    the length in the trailer
    short.gz  the last 100 bytes missing
    junk.gz   a line of text after the member
    bad.gz    a block type that deflate does not have
"""

import struct
import sys
import zlib


def text():
    """Lines of words and numbers.  Block a is 20K, block b 8K, and
    the text is a, b, a, b."""
    words = ["pear", "apple", "fig", "banana", "cherry", "plum", "lime"]
    x = 12345
    lines = []
    size = 0
    while size < 28 * 1024:
        x = (x * 1103515245 + 12345) & 0x7FFFFFFF
        line = "%d %s %d\n" % (len(lines), words[x % len(words)], x % 100003)
        lines.append(line)
        size += len(line)
    a = b = ""
    for line in lines:
        if len(a) < 20 * 1024:
            a += line
        else:
            b += line
    return (a + b + a + b).encode()


HEADER = b"\x1f\x8b\x08\x00" + struct.pack("<I", 0) + b"\x00\x03"


def member(data, level=6, header=HEADER):
    c = zlib.compressobj(level, zlib.DEFLATED, -15, 9)
    return (header + c.compress(data) + c.flush() +
            struct.pack("<II", zlib.crc32(data), len(data)))


def full_header():
    """Flags FHCRC, FEXTRA, FNAME and FCOMMENT, then each field."""
    h = b"\x1f\x8b\x08" + bytes([2 | 4 | 8 | 16])
    h += struct.pack("<I", 1700000000) + b"\x02\x03"
    extra = b"AB" + struct.pack("<H", 4) + b"data"
    h += struct.pack("<H", len(extra)) + extra
    h += b"gz.txt\x00" + b"a comment\x00"
    return h + struct.pack("<H", zlib.crc32(h) & 0xFFFF)


def main():
    out = sys.argv[1]
    data = text()
    small = member(data[:2048], 9)
    # The first block's header is in the 3 bits after the gzip header.
    # Type 3 is reserved.
    n = len(HEADER)
    files = {
        "gz.txt": data,
        "gz.gz": member(data, 9, full_header()),
        "parts.gz": member(data[:10000]) + member(b"") +
                    member(data[10000:30000], 0) + member(data[30000:], 9),
        "hi.gz": member(b"hello, world\nhello again\n", 9),
        "crc.gz": small[:-8] + bytes([small[-8] ^ 1]) + small[-7:],
        "len.gz": small[:-4] + struct.pack("<I", 2049),
        "short.gz": small[:-100],
        "junk.gz": small + b"junk\n",
        "bad.gz": small[:n] + bytes([small[n] | 6]) + small[n + 1:],
    }
    for name, b in files.items():
        with open("%s/%s" % (out, name), "wb") as f:
            f.write(b)


main()
