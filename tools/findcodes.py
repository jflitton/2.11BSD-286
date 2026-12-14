#!/usr/bin/env python3
"""Write the database that `find NAME` searches, /var/db/find.codes, for
the file systems of a disk, byte for byte as the system's updatedb
would write it there.

usage: findcodes.py OUT ROOT [DIR=FS ...]
       findcodes.py -d DATABASE

ROOT is the root file system and each FS is one mounted on DIR, as
fsck.py reads them: a file system image, or a disk image with :LETTER
after it for the partition (by default a).  /usr/adm/weekly runs
updatedb (usr/src/usr.bin/find/updatedb.csh) as nobody, and the
database lists what find / -print lists for that user, whose uid,
group and other groups come from ROOT's /etc/passwd and /etc/group.
find prints every name it comes to, and goes into a directory only if
nobody may search it and read it (find.c's descend).  find does not
follow symbolic links, and it goes into a mounted file system at DIR.

The names are put in the order sort -f puts them in, with each / made
the lowest character first, as updatedb does.  updatedb then adds a
last name, the one before it with .xxx after it, because find never
reads the last name in the database.  The 128 pairs of characters that
are most common, as bigram, sort, uniq -c, sort -nr and awk pick them,
head the file, and code writes each name after them as the number of
characters it shares with the name before and the rest, with each pair
from the table as one byte (bigram.c, code.c).

The second form prints the names in DATABASE, as find reads them, the
added last name too.
"""
import importlib.util
import os
import re
import struct
import sys

ESC, OFFSET = 30, 14            # code.c's RESET and its offset of counts
NOBODY = "nobody"               # the user /usr/adm/weekly runs updatedb as


def load_fsck():
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "fsck.py")
    spec = importlib.util.spec_from_file_location("fsck", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


fsck = load_fsck()


def open_fs(arg):
    path, letter = arg, "a"
    m = re.match(r"(.*):([a-h])$", arg)
    if m:
        path, letter = m.groups()
    return fsck.Fs(fsck.partition(path, letter))


def text(fs, path):
    n = fs.lookup(path)
    if n is None:
        sys.exit("%s is not in the root" % path)
    return fs.read(n, fs.inode(n)).decode("latin-1")


def ids(root):
    """nobody's uid, and the groups su gives it: its own, and each group
    that names it in /etc/group."""
    for line in text(root, "/etc/passwd").splitlines():
        f = line.split(":")
        if len(f) > 3 and f[0] == NOBODY:
            uid, groups = int(f[2]), {int(f[3])}
            break
    else:
        sys.exit("/etc/passwd has no %s" % NOBODY)
    for line in text(root, "/etc/group").splitlines():
        f = line.split(":")
        if len(f) > 3 and NOBODY in f[3].split(","):
            groups.add(int(f[2]))
    return uid, groups


def allowed(ip, uid, groups, bits):
    """Whether the kernel's access() lets uid do bits (4, read; 1,
    search) to the inode: the owner's bits, or else the group's, or
    else everyone's (sys/ufs_fio.c)."""
    mode = ip["mode"]
    if ip["uid"] == uid:
        return mode >> 6 & bits == bits
    if ip["gid"] in groups:
        return mode >> 3 & bits == bits
    return mode & bits == bits


def names(root, mounts):
    """What find / -print prints, run as nobody, in no order."""
    uid, groups = ids(root)
    out = []

    def walk(fs, n, path):
        out.append(path or "/")
        ip = fs.inode(n)
        if ip["mode"] & fsck.IFMT != fsck.IFDIR:
            return
        # find chdirs into it (search), then checks it can read it
        if not (allowed(ip, uid, groups, 1) and allowed(ip, uid, groups, 4)):
            return
        for name, m in fs.entries(n, fs.read(n, ip)):
            if name in (".", ".."):
                continue
            sub = path + "/" + name
            if sub in mounts:
                walk(mounts[sub], fsck.ROOTINO, sub)
            else:
                walk(fs, m, sub)

    walk(root, fsck.ROOTINO, "")
    return out


def signed(b):
    """A char as the system's compiler has it."""
    return b - 256 if b >= 128 else b


def fold(b):
    """sort.c's fold table: a lower case letter is its capital."""
    return b - 32 if 97 <= b <= 122 else signed(b)


def sort_f(lines):
    """sort -f: compare folded, then as they are (sort.c's cmp, cmpa)."""
    return sorted(lines, key=lambda s: ([fold(b) for b in s],
                                        [signed(b) for b in s]))


def file_list(found):
    """updatedb's list: tr / \\001, sort -f, tr \\001 /, and the last
    name again with .xxx after it."""
    out = [s.replace(b"\1", b"/")
           for s in sort_f(s.replace(b"/", b"\1") for s in found)]
    return out + [out[-1] + b".xxx"]


def prefix(a, b):
    n = 0
    while n < len(a) and n < len(b) and a[n] == b[n]:
        n += 1
    return n


def bigrams(paths):
    """The table: bigram | sort | uniq -c | sort -nr | awk '{ if (NR <=
    128) print $2 }' | tr -d '\\012'."""
    count = {}
    old = b" "
    for p in paths:
        j = prefix(old, p)
        while j + 1 < len(p):
            count[p[j:j + 2]] = count.get(p[j:j + 2], 0) + 1
            j += 2
        old = p
    # sort -nr: the larger count first, and for equal counts the whole
    # line, which is the pair after the count, compared in reverse
    order = sorted(count.items(),
                   key=lambda kv: (-kv[1], [-signed(b) for b in kv[0]]))
    table = b""
    for pair, n in order[:128]:
        fields = re.split(rb"[ \t]+", (b"%4d " % n + pair).strip(b" \t"))
        table += fields[1] if len(fields) > 1 else b""
    return table


def code(paths):
    table = bigrams(paths)[:256]
    look = table.split(b"\0")[0]        # strindex stops at a NUL
    out = bytearray(table.ljust(256, b"\0"))
    old, oldcount = b" ", 0
    for p in paths:
        p = bytes(b & 0o177 for b in p)
        p = bytes(b"?"[0] if b < 0o40 or b == 0o177 else b for b in p)
        n = prefix(old, p)
        diff = n - oldcount
        if diff < -14 or diff > 14:
            out += bytes([ESC]) + struct.pack("<h", diff + OFFSET)
        else:
            out.append(diff + OFFSET)
        j = n
        while j < len(p):
            if j + 1 == len(p):
                out.append(p[j])
                break
            k = look.find(p[j:j + 2])
            if k >= 0 and k % 2 == 0:
                out.append(k // 2 | 0o200)
            else:
                out += p[j:j + 2]
            j += 2
        old, oldcount = p, n
    return bytes(out)


def decode(data):
    """Every name in a database, as find.c's fastfind reads them."""
    table = data[:256]
    out, path, count, i = [], bytearray(), 0, 256
    while i < len(data):
        c = data[i]
        i += 1
        if c == ESC:
            count += struct.unpack_from("<h", data, i)[0] - OFFSET
            i += 2
        else:
            count += c - OFFSET
        del path[count:]
        while i < len(data) and data[i] > ESC:
            c = data[i]
            i += 1
            if c < 0o200:
                path.append(c)
            else:
                path += table[2 * (c & 0o177):2 * (c & 0o177) + 2]
        out.append(bytes(path))
    return out


def main():
    args = sys.argv[1:]
    if len(args) == 2 and args[0] == "-d":
        for p in decode(open(args[1], "rb").read()):
            sys.stdout.buffer.write(p + b"\n")
        return
    if len(args) < 2 or any("=" not in a for a in args[2:]):
        sys.exit(__doc__)
    root = open_fs(args[1])
    mounts = {}
    for a in args[2:]:
        d, fs = a.split("=", 1)
        mounts["/" + d.strip("/")] = open_fs(fs)
    found = [s.encode("latin-1") for s in names(root, mounts)]
    with open(args[0], "wb") as f:
        f.write(code(file_list(found)))


if __name__ == "__main__":
    main()
