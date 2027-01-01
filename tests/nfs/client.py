#!/usr/bin/env python3
"""Check unfsd and portmap from the host, as an NFS client.

usage: client.py PHASE [NAME ...]

The ports that reach the system's are in the environment, as
tests/harness/runtest.py --forward sets them: TCP_2049, TCP_111 and
UDP_111.  setup.sh made what is exported.  run.sh runs the phases in
order, and does something on the system between them:

  first     every request, with what is right and with what is wrong
  restart   the server has been stopped and started: the handles that the
            first phase left in handles.json still have to work
  exports   /etc/exports was changed and the server sent SIGHUP

Each check is a function.  With a NAME, only those checks run.
"""
import json
import os
import random
import struct
import sys
import time
import traceback

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nfs3                                                     # noqa: E402
from nfs3 import (AUTH_NONE, BLK, CHR, DIR, FIFO, LNK, MOUNT, NFS, PMAP,
                  REG, SOCK, Client, RpcError, opaque, u32, u64)  # noqa: E402

PORT = int(os.environ["TCP_2049"])
CHECKS = {"first": [], "restart": [], "exports": []}
NOBODY, NOGROUP = 32767, 31


def check(phase):
    def add(f):
        CHECKS[phase].append(f)
        return f
    return add


def eq(got, want, what=""):
    if got != want:
        raise AssertionError("%s%r, not %r" % (what and what + ": ", got, want))


def ok(res):
    """RES, which must be a success."""
    eq(res.status, "OK")
    return res


def fails(name, call, *args, **kw):
    """CALL must end with the RPC error NAME."""
    try:
        res = call(*args, **kw)
    except RpcError as e:
        eq(str(e), name)
    else:
        raise AssertionError("%r, not %s" % (res, name))


alice = Client(PORT, 100, 31)
bob = Client(PORT, 101, 10, (10, 12, 13))
root = Client(PORT, 0, 0, (0, 1, 2))
FH = {}


def fh(path):
    """The handle of the exported directory PATH."""
    if path not in FH:
        FH[path] = ok(alice.mnt(path)).fh
    return FH[path]


def mode(a):
    return a.mode & 0o7777


# portmap

@check("first")
def portmap():
    port = int(os.environ["TCP_111"])
    udp = int(os.environ["UDP_111"])
    c = Client(port, cred=AUTH_NONE)
    c.call(PMAP, 2, 0).end()
    nfs3.pmap_udp(udp, 0).end()
    for prog, vers, proto, want in (
            (NFS, 3, 6, 2049), (MOUNT, 3, 6, 2049), (MOUNT, 1, 6, 2049),
            (PMAP, 2, 6, 111), (PMAP, 2, 17, 111),
            (NFS, 3, 17, 0), (200001, 1, 6, 0)):
        args = u32(prog, vers, proto, 0)
        eq(c.call(PMAP, 2, 3, args).u32(), want, "%d over TCP" % prog)
        eq(nfs3.pmap_udp(udp, 3, args).u32(), want, "%d over UDP" % prog)
    for r in c.call(PMAP, 2, 4), nfs3.pmap_udp(udp, 4):
        got = []
        while r.bool():
            got.append(tuple(r.u32() for _ in range(4)))
        r.end()
        eq(sorted(got), [(PMAP, 2, 6, 111), (PMAP, 2, 17, 111),
                         (NFS, 3, 6, 2049), (MOUNT, 1, 6, 2049),
                         (MOUNT, 3, 6, 2049)])
    # only the machine itself may change the list
    for proc in 1, 2:
        fails("PROC_UNAVAIL", c.call, PMAP, 2, proc, u32(200001, 1, 6, 999))
        fails("PROC_UNAVAIL", nfs3.pmap_udp, udp, proc, u32(NFS, 3, 6, 0))
    fails("PROC_UNAVAIL", c.call, PMAP, 2, 5, u32(NFS, 3, 0) + opaque(b""))
    fails("PROC_UNAVAIL", c.call, PMAP, 2, 0x10003, u32(NFS, 3, 6, 0))
    fails("PROG_MISMATCH 2 2", c.call, PMAP, 3, 0)
    fails("GARBAGE_ARGS", c.call, PMAP, 2, 3, u32(NFS))
    eq(c.call(PMAP, 2, 3, u32(NFS, 3, 6, 0)).u32(), 2049)
    c.close()


# The mount protocol

@check("first")
def rpc_errors():
    alice.null()
    alice.call(MOUNT, 3, 0).end()
    fails("PROG_UNAVAIL", alice.call, 200001, 1, 0)
    fails("PROG_MISMATCH 3 3", alice.call, NFS, 2, 0)
    fails("PROG_MISMATCH 3 3", alice.call, NFS, 4, 0)
    fails("PROG_MISMATCH 1 3", alice.call, MOUNT, 4, 0)
    fails("PROC_UNAVAIL", alice.call, NFS, 3, 22)
    fails("PROC_UNAVAIL", alice.call, NFS, 3, 0x10001)
    fails("PROC_UNAVAIL", alice.call, MOUNT, 3, 6)


@check("first")
def mount():
    res = ok(alice.mnt("/nfs/rw"))
    eq(res.flavors, [1])
    eq(ok(alice.getattr(res.fh)).attr.type, DIR)
    for path, want in (
            ("/nfs/rw/pub", "OK"), ("/nfs/rw/", "OK"), ("/nfs//rw/./pub/..", "OK"),
            ("/nfs/linktorw", "OK"), ("/nfs/with space", "OK"),
            ("/nfs/rw/none", "NOENT"), ("/nfs/rw/groupfile", "NOTDIR"),
            ("/nfs/rw/../rw2", "ACCES"), ("/nfs/rw2", "ACCES"),
            ("/nfs/rw2/none", "ACCES"), ("/nfs", "ACCES"), ("/", "ACCES"),
            ("/etc", "ACCES"), ("nfs/rw", "ACCES"), ("", "ACCES"),
            ("/nfs/other", "ACCES"), ("/nfs/sec", "ACCES"),
            ("/nfs/rw/" + "x" * 300, "NAMETOOLONG")):
        eq(alice.mnt(path).status, want, path[:30])
    eq(alice.mnt("/nfs/linktorw").fh, res.fh)
    eq(alice.mnt("/nfs/rw", vers=1).status, "INVAL")
    fails("GARBAGE_ARGS", alice.mnt, "/" + "x" * 1023)


@check("first")
def mount_lists():
    alice.umntall()
    eq(alice.mounts(), [])
    for path in "/nfs/rw", "/nfs/ro", "/nfs/rw", "/nfs/none":
        alice.mnt(path)
    eq(sorted(alice.mounts()), [("10.0.2.2", "/nfs/ro"), ("10.0.2.2", "/nfs/rw")])
    alice.umnt("/nfs/rw")
    eq(alice.mounts(), [("10.0.2.2", "/nfs/ro")])
    alice.umnt("/nfs/nothing")
    alice.umntall()
    eq(alice.mounts(), [])
    want = [("/nfs/rw", ["*"]), ("/nfs/ro", ["*"]), ("/nfs/root", ["10.0.2.0/24"]),
            ("/nfs/all", ["10.0.2.2"]), ("/nfs/sec", ["*"]),
            ("/nfs/other", ["10.9.9.0/255.255.255.0", "localhost"]),
            ("/nfs/with space", ["10.0.2.2"])]
    eq(alice.exports(), want)
    eq(alice.exports(vers=1), want)


# Attributes

@check("first")
def getattr_():
    d = fh("/nfs/rw")
    a = ok(alice.getattr(d)).attr
    eq((a.type, mode(a), a.uid, a.gid), (DIR, 0o755, 100, 31))
    res = ok(alice.lookup(d, "groupfile"))
    a = res.attr
    eq((a.type, mode(a), a.nlink, a.uid, a.gid, a.size, a.used),
       (REG, 0o640, 1, 0, 10, 24, 1024))
    eq(ok(alice.getattr(res.fh)).attr, a)
    eq(ok(alice.lookup(d, "outlink")).attr.type, LNK)


@check("first")
def setattr_():
    d = fh("/nfs/rw")
    f = ok(alice.create(d, "attrs", mode=0o644)).fh
    res = ok(alice.setattr(f, mode=0o4751))
    eq(mode(res.wcc[1]), 0o4751)
    eq(mode(ok(alice.getattr(f)).attr), 0o4751)
    eq(bob.setattr(f, mode=0o777).status, "PERM")
    eq(bob.setattr(f, size=0).status, "ACCES")
    # a user may give a file to a group of theirs, and to nobody else
    eq(alice.setattr(f, uid=101).status, "PERM")
    eq(alice.setattr(f, gid=10).status, "PERM")
    g = ok(bob.create(ok(alice.lookup(d, "pub")).fh, "bobs", mode=0o600)).fh
    eq(ok(bob.setattr(g, gid=12)).wcc[1].gid, 12)
    eq(ok(bob.setattr(g, uid=101, gid=12)).wcc[1].uid, 101)
    eq(bob.setattr(g, uid=70000).status, "INVAL")
    # the size
    ok(alice.write(f, 0, b"0123456789"))
    eq(ok(alice.setattr(f, size=4)).wcc[1].size, 4)
    eq(alice.readall(f), b"0123")
    eq(ok(alice.setattr(f, size=3000)).wcc[1].size, 3000)
    eq(alice.readall(f), b"0123" + b"\0" * 2996)
    eq(alice.setattr(f, size=1 << 31).status, "FBIG")
    eq(alice.setattr(f, size=1 << 40).status, "FBIG")
    eq(alice.setattr(d, size=0).status, "ISDIR")
    # the owner can shorten a file without write permission
    ok(alice.setattr(f, mode=0))
    eq(ok(alice.setattr(f, size=0)).wcc[1].size, 0)
    ok(alice.setattr(f, mode=0o644))
    # the times
    a = ok(alice.setattr(f, atime=86400, mtime=172800)).wcc[1]
    eq((a.atime[0], a.mtime[0]), (86400, 172800))
    a = ok(alice.setattr(f, mtime=0x7FFFFFF0)).wcc[1]
    eq((a.atime[0], a.mtime[0]), (86400, 0x7FFFFFF0))
    a = ok(alice.setattr(f, atime="server", mtime="server")).wcc[1]
    eq(abs(a.mtime[0] - a.ctime[0]) <= 2, True)
    eq(bob.setattr(f, mtime=1).status, "PERM")
    # a user who may write the file may set its times to now, as touch does
    eq(bob.setattr(f, atime="server", mtime="server").status, "ACCES")
    ok(alice.setattr(f, mode=0o666))
    ok(bob.setattr(f, atime="server", mtime="server"))
    # nothing to set
    ok(alice.setattr(f))
    # the guard
    c = ok(alice.getattr(f)).attr.ctime
    eq(alice.setattr(f, guard=(c[0] - 5, c[1]), mode=0o600).status, "NOT_SYNC")
    ok(alice.setattr(f, guard=c, mode=0o600))
    eq(alice.remove(d, "attrs").status, "OK")


@check("first")
def setattr_symlink():
    """chmod and utimes follow a symbolic link; these requests must not."""
    d = fh("/nfs/rw")
    link = ok(alice.lookup(d, "outlink"))
    for c in alice, root:
        c.setattr(link.fh, mode=0o666)
        c.setattr(link.fh, mtime=1)
        c.setattr(link.fh, size=0)
    eq(alice.setattr(link.fh, uid=100).status, "INVAL")
    eq(ok(alice.getattr(link.fh)).attr.mtime, link.attr.mtime)


# Names

@check("first")
def lookup():
    d = fh("/nfs/rw")
    a = ok(alice.getattr(d)).attr
    for name in ".", "..":
        res = ok(alice.lookup(d, name))
        eq((res.fh, res.attr.fileid), (d, a.fileid), name)
    sub = ok(alice.lookup(d, "deep"))
    eq(ok(alice.lookup(sub.fh, "..")).fh, d)
    eq(ok(alice.lookup(sub.fh, ".")).fh, sub.fh)
    for name, want in (
            ("none", "NOENT"), ("", "ACCES"), ("pub/x", "ACCES"),
            ("/", "ACCES"), ("x" * 63, "NOENT"), ("x" * 64, "NAMETOOLONG"),
            ("x" * 255, "NAMETOOLONG"), ("caf\xe9", "NOENT")):
        eq(alice.lookup(d, name).status, want, name[:10])
    f = ok(alice.lookup(d, "groupfile")).fh
    for name in "x", ".", "..":
        eq(alice.lookup(f, name).status, "NOTDIR")
    fails("GARBAGE_ARGS", alice.lookup, d, "a\0b")
    # a directory that the user may not search
    s = ok(alice.mkdir(d, "private", mode=0o700)).fh
    ok(alice.create(s, "x"))
    ok(alice.lookup(s, "x"))
    eq(bob.lookup(s, "x").status, "ACCES")
    ok(alice.remove(s, "x"))
    ok(alice.rmdir(d, "private"))


@check("first")
def access():
    d = fh("/nfs/rw")
    R, L, M, E, D, X = 1, 2, 4, 8, 16, 32
    eq(ok(alice.access(d)).access, R | L | M | E | D)
    eq(ok(bob.access(d)).access, R | L)
    eq(ok(root.access(d)).access, R | L)
    eq(ok(alice.access(d, M)).access, M)
    f = ok(alice.lookup(d, "groupfile")).fh
    eq(ok(alice.access(f)).access, 0)
    eq(ok(bob.access(f)).access, R)
    eq(ok(Client(PORT, 102, 99, (1, 2, 10)).access(f)).access, R)
    eq(ok(Client(PORT, 102, 99, range(20, 36)).access(f)).access, 0)
    eq(ok(Client(PORT, cred=AUTH_NONE).access(f)).access, 0)
    eq(ok(root.access(f)).access, 0)
    f = ok(alice.lookup(d, "execonly")).fh
    eq(ok(alice.access(f)).access, X)
    r = fh("/nfs/ro")
    f = ok(alice.lookup(r, "file")).fh
    eq(ok(alice.access(f)).access, R)
    f = fh("/nfs/root")
    eq(ok(root.access(f)).access, R | L | M | E | D)


# Data

@check("first")
def read_write():
    d = fh("/nfs/rw")
    f = ok(alice.create(d, "data", mode=0o600)).fh
    eq(ok(alice.read(f, 0, 100)).eof, True)
    rnd = random.Random(286)
    want = bytearray()
    verf = None
    for off, n in ((0, 1), (1, 1023), (1024, 1024), (2048, 8192), (100, 4097),
                   (10240, 0), (20000, 8191), (8190, 5)):
        data = rnd.randbytes(n)
        stable = rnd.randrange(3)
        res = ok(alice.write(f, off, data, stable))
        eq(res.count, n)
        eq(res.committed, (0, 2, 2)[stable])
        verf = verf or res.verf
        eq(res.verf, verf)
        if n:
            want[len(want):] = b"\0" * (off + n - len(want))
            want[off:off + n] = data
        eq(res.wcc[1].size, len(want))
    eq(verf != b"\0" * 8, True)
    res = ok(alice.commit(f))
    eq(res.verf, verf)
    eq(alice.readall(f), bytes(want))
    eq(alice.readall(f, 777), bytes(want))
    size = len(want)
    for off, n in ((0, 1), (1023, 2), (size - 1, 1), (size - 1, 2), (size, 1),
                   (size - 10, 5), (size + 5000, 100), (0, 100000), (5, 0)):
        res = ok(alice.read(f, off, n))
        eq(res.data, bytes(want[off:off + min(n, 8192)]), "%d at %d" % (n, off))
        eq(res.eof, off + len(res.data) >= size, "eof, %d at %d" % (n, off))
    res = ok(alice.read(f, 1 << 33, 10))
    eq((res.data, res.eof), (b"", True))
    eq(alice.write(f, 1 << 31, b"x").status, "FBIG")
    eq(alice.write(f, (1 << 31) - 1, b"x").status, "FBIG")
    eq(alice.write(f, 1 << 40, b"x").status, "FBIG")
    eq(alice.write(f, 0, b"abc", count=2).status, "INVAL")
    eq(alice.write(f, 0, b"abc", count=4).status, "INVAL")
    eq(alice.readall(f), bytes(want))
    eq(alice.write(d, 0, b"x").status, "ISDIR")
    eq(alice.read(d, 0, 10).status, "ISDIR")
    eq(alice.commit(d).status, "ISDIR")
    link = ok(alice.lookup(d, "outlink")).fh
    eq(alice.read(link, 0, 10).status, "INVAL")
    eq(alice.write(link, 0, b"x").status, "INVAL")
    ok(alice.remove(d, "data"))


@check("first")
def sparse():
    """A hole in a file is zeros."""
    d = fh("/nfs/rw")
    f = ok(alice.create(d, "sparse")).fh
    off = 20 << 20
    ok(alice.write(f, off, b"end"))
    eq(ok(alice.getattr(f)).attr.size, off + 3)
    eq(ok(alice.read(f, off - 8, 20)).data, b"\0" * 8 + b"end")
    eq(ok(alice.read(f, 1 << 20, 8192)).data, b"\0" * 8192)
    ok(alice.remove(d, "sparse"))


@check("first")
def permission():
    """A file is the owner's and the group's, whoever opened it last."""
    d = fh("/nfs/rw")
    f = ok(alice.create(d, "mine", mode=0o600)).fh
    ok(alice.write(f, 0, b"secret" * 1300, 0))
    eq(len(ok(alice.read(f, 0, 100)).data), 100)
    for c in bob, root, Client(PORT, cred=AUTH_NONE), Client(PORT, 70000, 70000):
        eq(c.read(f, 0, 100).status, "ACCES")
        eq(c.write(f, 0, b"x").status, "ACCES")
        eq(c.write(f, 0, b"x", 0).status, "ACCES")
    ok(alice.setattr(f, mode=0o644))
    ok(bob.read(f, 0, 100))
    eq(bob.write(f, 0, b"x").status, "ACCES")
    # the client checked the mode at open; the owner can go on after chmod
    ok(alice.setattr(f, mode=0))
    ok(alice.read(f, 0, 100))
    ok(alice.write(f, 0, b"x"))
    eq(bob.read(f, 0, 100).status, "ACCES")
    ok(alice.remove(d, "mine"))
    # programs have to be read to be run
    f = ok(alice.lookup(d, "execonly")).fh
    eq(ok(alice.read(f, 0, 100)).data, b"echo ran\n")
    f = ok(alice.lookup(d, "groupfile")).fh
    eq(alice.read(f, 0, 100).status, "ACCES")
    ok(bob.read(f, 0, 100))
    eq(bob.write(f, 0, b"x").status, "ACCES")
    # directories
    eq(bob.create(d, "x").status, "ACCES")
    eq(bob.mkdir(d, "x").status, "ACCES")
    eq(bob.symlink(d, "x", "y").status, "ACCES")
    eq(bob.remove(d, "execonly").status, "ACCES")
    eq(bob.rename(d, "execonly", d, "x").status, "ACCES")
    p = ok(alice.lookup(d, "pub")).fh
    eq(bob.link(f, d, "x").status, "ACCES")
    ok(bob.create(p, "x"))
    eq(ok(bob.lookup(p, "x")).attr.uid, 101)
    ok(alice.remove(p, "x"))


@check("first")
def read_only():
    d = fh("/nfs/ro")
    f = ok(alice.lookup(d, "file")).fh
    eq(ok(alice.read(f, 0, 100)).data, b"a file to read\n")
    for c in alice, root:
        for res in (c.write(f, 0, b"x"), c.setattr(f, mode=0o666), c.commit(f),
                    c.create(d, "x"), c.mkdir(d, "x"), c.symlink(d, "x", "y"),
                    c.mknod(d, "x", SOCK), c.remove(d, "file"),
                    c.rmdir(d, "file"), c.rename(d, "file", d, "x"),
                    c.link(f, d, "x")):
            eq(res.status, "ROFS")


@check("first")
def create():
    d = fh("/nfs/rw")
    res = ok(alice.create(d, "new", mode=0o640))
    a = res.attr
    eq((a.type, mode(a), a.uid, a.gid, a.size), (REG, 0o640, 100, 31, 0))
    eq(res.wcc[0] is not None, True)
    eq(ok(alice.lookup(d, "new")).fh, res.fh)
    ok(alice.write(res.fh, 0, b"contents"))
    # unchecked: the file stays, and only its size is set
    again = ok(alice.create(d, "new", mode=0o777))
    eq((again.fh, mode(again.attr), again.attr.size), (res.fh, 0o640, 8))
    eq(ok(alice.create(d, "new", size=3)).attr.size, 3)
    eq(ok(alice.create(d, "new", size=0)).attr.size, 0)
    eq(alice.create(d, "new", "guarded").status, "EXIST")
    ok(alice.create(d, "new2", "guarded", mode=0o600, size=100, mtime=5))
    a = ok(alice.lookup(d, "new2")).attr
    eq((mode(a), a.size, a.mtime[0]), (0o600, 100, 5))
    eq(mode(ok(alice.create(d, "new3", mode=0o4755)).attr), 0o4755)
    # ids that only root may give are left out, as for open
    eq(ok(alice.create(d, "new4", uid=101, gid=10)).attr.uid, 100)
    # exclusive: the same request again is the same file
    verf = b"\xff\xfe\xfd\xfc12\x8034"[:8]
    x = ok(alice.create(d, "excl", "exclusive", verf))
    eq(ok(alice.create(d, "excl", "exclusive", verf)).fh, x.fh)
    eq(alice.create(d, "excl", "exclusive", b"12345678").status, "EXIST")
    eq(alice.create(d, "new", "exclusive", verf).status, "EXIST")
    ok(alice.setattr(x.fh, mode=0o644, atime="server", mtime="server"))
    for how in "unchecked", "guarded", "exclusive":
        # never through a symbolic link, and never another kind of object
        for name in "outlink", "pub":
            eq(alice.create(d, name, how).status, "EXIST")
        eq(alice.create(d, "", how).status, "ACCES")
        eq(alice.create(d, "a/b", how).status, "ACCES")
        eq(alice.create(d, ".", how).status, "INVAL")
        eq(alice.create(d, "..", how).status, "INVAL")
        eq(alice.create(d, "x" * 64, how).status, "NAMETOOLONG")
        eq(alice.create(d, "caf\xe9", how).status, "INVAL")
        eq(alice.create(x.fh, "a", how).status, "NOTDIR")
    eq(alice.symlink(d, "dangling", "/tmp/made-through-link").status, "OK")
    eq(alice.create(d, "dangling").status, "EXIST")
    for name in "new", "new2", "new3", "new4", "excl", "dangling":
        ok(alice.remove(d, name))


@check("first")
def directories():
    d = fh("/nfs/rw")
    res = ok(alice.mkdir(d, "dir", mode=0o2750))
    a = res.attr
    eq((a.type, mode(a), a.uid, a.nlink), (DIR, 0o2750, 100, 2))
    eq(alice.mkdir(d, "dir").status, "EXIST")
    eq(alice.mkdir(d, "outlink").status, "EXIST")
    eq(alice.mkdir(d, ".").status, "INVAL")
    eq(set(alice.names(res.fh)), {b".", b".."})
    ok(alice.create(res.fh, "x"))
    eq(alice.rmdir(d, "dir").status, "NOTEMPTY")
    eq(alice.remove(d, "dir").status, "ISDIR")
    eq(alice.rmdir(res.fh, "x").status, "NOTDIR")
    eq(alice.rmdir(d, "none").status, "NOENT")
    eq(alice.remove(d, "none").status, "NOENT")
    eq(alice.rmdir(res.fh, ".").status, "INVAL")
    eq(alice.rmdir(res.fh, "..").status, "INVAL")
    ok(alice.remove(res.fh, "x"))
    res = ok(alice.rmdir(d, "dir"))
    eq(res.wcc[1].nlink, res.wcc[1].nlink)
    # root, where the system would really unlink a directory
    r = fh("/nfs/root")
    ok(root.mkdir(r, "dir"))
    eq(root.remove(r, "dir").status, "ISDIR")
    ok(root.rmdir(r, "dir"))


@check("first")
def links():
    d = fh("/nfs/rw")
    res = ok(alice.symlink(d, "link", "../some where"))
    eq(res.attr.type, LNK)
    eq(ok(alice.readlink(res.fh)).path, b"../some where")
    eq(alice.symlink(d, "link", "x").status, "EXIST")
    eq(alice.symlink(d, "long", "x" * 256).status, "NAMETOOLONG")
    eq(alice.symlink(d, "long", "x" * 1000).status, "NAMETOOLONG")
    eq(alice.symlink(d, "empty", "").status, "INVAL")
    long = ok(alice.symlink(d, "long", "y" * 255))
    eq(ok(alice.readlink(long.fh)).path, b"y" * 255)
    eq(alice.readlink(d).status, "INVAL")
    eq(ok(alice.lookup(d, "outlink")).attr.type, LNK)
    f = ok(alice.create(d, "one")).fh
    res = ok(alice.link(f, d, "two"))
    eq(res.attr.nlink, 2)
    eq(ok(alice.lookup(d, "two")).attr.fileid, res.attr.fileid)
    eq(alice.link(f, d, "two").status, "EXIST")
    eq(alice.link(f, f, "x").status, "NOTDIR")
    eq(alice.link(d, d, "x").status, "ISDIR")
    eq(alice.link(long.fh, d, "x").status, "INVAL")
    eq(alice.link(f, fh("/nfs/ro"), "x").status, "ROFS")
    eq(alice.link(f, fh("/nfs/root"), "x").status, "XDEV")
    for name in "link", "long", "one":
        ok(alice.remove(d, name))
    # the other name still works, and its handle
    ok(alice.write(ok(alice.lookup(d, "two")).fh, 0, b"x"))
    ok(alice.remove(d, "two"))


@check("first")
def mknod():
    r = fh("/nfs/root")
    a = ok(root.mknod(r, "chr", CHR, (7, 9), mode=0o620, uid=100, gid=4)).attr
    eq((a.type, a.rdev, mode(a), a.uid, a.gid), (CHR, (7, 9), 0o620, 100, 4))
    eq(ok(root.mknod(r, "blk", BLK, (1, 255))).attr.type, BLK)
    eq(root.mknod(r, "big", CHR, (256, 0)).status, "INVAL")
    eq(root.mknod(r, "big", CHR, (0, 70000)).status, "INVAL")
    eq(alice.mknod(fh("/nfs/rw"), "chr", CHR, (1, 1)).status, "PERM")
    eq(root.mknod(r, "fifo", FIFO).status, "BADTYPE")
    for kind in REG, DIR, LNK:
        eq(root.mknod(r, "x", kind).status, "INVAL")
    f = ok(root.lookup(r, "chr")).fh
    eq(root.read(f, 0, 10).status, "INVAL")
    eq(root.write(f, 0, b"x").status, "INVAL")
    eq(ok(alice.mknod(fh("/nfs/rw"), "sock", SOCK, mode=0o600)).attr.type, SOCK)
    eq(alice.mknod(fh("/nfs/rw"), "sock", SOCK).status, "EXIST")
    for name in "chr", "blk":
        ok(root.remove(r, name))
    ok(alice.remove(fh("/nfs/rw"), "sock"))


@check("first")
def rename():
    d = fh("/nfs/rw")
    a = ok(alice.mkdir(d, "a")).fh
    b = ok(alice.mkdir(d, "b")).fh
    f = ok(alice.create(a, "f", mode=0o600)).fh
    ok(alice.write(f, 0, b"moved", 0))
    ok(alice.rename(a, "f", a, "g"))
    eq(alice.readall(f), b"moved")
    eq(alice.lookup(a, "f").status, "NOENT")
    res = ok(alice.rename(a, "g", b, "h"))
    eq(res.wcc[1].fileid, ok(alice.getattr(a)).attr.fileid)
    eq(res.towcc[1].fileid, ok(alice.getattr(b)).attr.fileid)
    eq(set(alice.names(a)), {b".", b".."})
    eq(alice.readall(ok(alice.lookup(b, "h")).fh), b"moved")
    # over a file that exists
    ok(alice.create(b, "old"))
    ok(alice.rename(b, "h", b, "old"))
    eq(alice.readall(ok(alice.lookup(b, "old")).fh), b"moved")
    # a directory, whose files' handles must go on working
    f = ok(alice.lookup(b, "old")).fh
    ok(alice.rename(d, "b", d, "c"))
    eq(alice.readall(f), b"moved")
    eq(ok(alice.getattr(b)).attr.type, DIR)
    eq(alice.rename(d, "c", b, "inside").status, "INVAL")
    eq(alice.rename(d, "a", d, "c").status, "NOTEMPTY")
    # 4.3BSD's rename has these two the other way round
    eq(alice.rename(b, "old", d, "a").status, "NOTDIR")
    eq(alice.rename(d, "a", b, "old").status, "ISDIR")
    eq(alice.rename(d, "none", d, "x").status, "NOENT")
    for name in "", ".", "..", "x/y":
        want = "ACCES" if name in ("", "x/y") else "INVAL"
        eq(alice.rename(d, name, d, "x").status, want)
        eq(alice.rename(d, "a", d, name).status, want)
    eq(alice.rename(b, "old", fh("/nfs/ro"), "x").status, "XDEV")
    eq(alice.rename(b, "old", fh("/nfs/root"), "x").status, "XDEV")
    eq(alice.rename(b, "old", b"junk", "x").status, "BADHANDLE")
    ok(alice.remove(b, "old"))
    ok(alice.rmdir(d, "a"))
    ok(alice.rmdir(d, "c"))


@check("first")
def readdir():
    d = fh("/nfs/rw")
    big = ok(alice.mkdir(d, "big")).fh
    want = {b".", b".."}
    for i in range(150):
        name = "%d" % i + "n" * (i % 60)
        ok(alice.create(big, name))
        want.add(name.encode())
    for count in 8192, 4096, 512, 200, 100000:
        names = alice.names(big, min(count, 8192) if count > 8192 else count)
        eq(set(names), want, "count %d" % count)
    eq(names[b"."], ok(alice.getattr(big)).attr.fileid)
    eq(names[b"0"], ok(alice.lookup(big, "0")).attr.fileid)
    for count in 0, 100, 104, 131:
        eq(alice.readdir(big, count=count).status, "TOOSMALL", "count %d" % count)
    res = ok(alice.readdir(big, count=132))
    eq(([e[1] for e in res.entries], res.eof), ([b"."], False))
    for cookie in 1 << 20, 1 << 31, 1 << 40:
        res = ok(alice.readdir(big, cookie))
        eq((res.entries, res.eof), ([], True))
    # cookies that are not the start of an entry
    for cookie in range(1, 1100, 37):
        ok(alice.readdir(big, cookie, count=300))
    # rm -r removes what it has just read, and goes on from the cookie
    cookie, left = 0, set(want) - {b".", b".."}
    while True:
        res = ok(alice.readdir(big, cookie, count=400))
        for _, name, cookie in res.entries:
            if name in left:
                ok(alice.remove(big, name.decode()))
                left.remove(name)
        if res.eof:
            break
    eq(left, set())
    ok(alice.rmdir(d, "big"))
    eq(alice.readdir(ok(alice.lookup(d, "groupfile")).fh).status, "NOTDIR")
    eq(alice.readdirplus(d).status, "NOTSUPP")
    p = ok(alice.mkdir(d, "private", mode=0o300)).fh
    eq(alice.readdir(p).status, "ACCES")
    ok(alice.rmdir(d, "private"))


# The file system

@check("first")
def filesystem():
    d = fh("/nfs/rw")
    res = ok(alice.fsstat(d))
    eq(0 < res.abytes <= res.fbytes < res.tbytes < 1 << 30, True, repr(res))
    eq(res.tbytes % 1024, 0)
    eq(0 < res.ffiles < res.tfiles < 65536, True)
    res = ok(alice.fsinfo(d))
    eq((res.rtmax, res.wtmax, res.dtpref, res.maxfilesize, res.properties),
       (8192, 8192, 4096, (1 << 31) - 1, 0x1B))
    res = ok(alice.pathconf(d))
    eq((res.linkmax, res.name_max, res.no_trunc, res.chown_restricted,
        res.case_insensitive, res.case_preserving),
       (32767, 63, True, True, False, True))


@check("first")
def other_filesystem():
    """Another file system is mounted on /nfs/rw/mnt."""
    d = fh("/nfs/rw")
    m = ok(alice.lookup(d, "mnt"))
    eq(m.attr.fsid != ok(alice.getattr(d)).attr.fsid, True)
    eq(ok(alice.getattr(m.fh)).attr.fileid, m.attr.fileid)
    f = ok(alice.lookup(m.fh, "client.txt"))
    eq(alice.readall(f.fh), b"on the other file system\n")
    eq(ok(alice.lookup(m.fh, "..")).fh, d)
    eq(alice.rename(d, "execonly", m.fh, "x").status in ("XDEV", "ACCES"), True)
    eq(alice.rmdir(d, "mnt").status, "ACCES")


# Users

@check("first")
def squash():
    p = ok(alice.lookup(fh("/nfs/rw"), "pub")).fh
    for c, uid, gid in (
            (root, NOBODY, NOGROUP), (Client(PORT, cred=AUTH_NONE), NOBODY, NOGROUP),
            (Client(PORT, 65536, 65536), NOBODY, NOGROUP),
            (Client(PORT, 0xFFFFFFFE, 0xFFFFFFFE), NOBODY, NOGROUP),
            (Client(PORT, 65535, 65535), NOBODY, NOGROUP),
            (Client(PORT, 65536 + 100, 100), NOBODY, None),
            (Client(PORT, 300, 300), 300, None)):
        ok(c.create(p, "who"))
        a = ok(c.lookup(p, "who")).attr
        eq(a.uid, uid)
        ok(c.remove(p, "who"))
    # a directory's group goes to its files, so look at what the group may do
    f = ok(bob.create(p, "g31", mode=0o040)).fh
    ok(bob.setattr(f, gid=12))
    eq(Client(PORT, 200, 5, (6, 7)).read(f, 0, 1).status, "ACCES")
    ok(Client(PORT, 200, 5, (6, 12)).read(f, 0, 1))
    ok(Client(PORT, 200, 12).read(f, 0, 1))
    ok(bob.remove(p, "g31"))
    r = fh("/nfs/root")
    a = ok(root.create(r, "who", uid=100, gid=31, mode=0o600)).attr
    eq((a.uid, a.gid), (100, 31))
    ok(root.write(ok(root.lookup(r, "who")).fh, 0, b"x"))
    ok(root.remove(r, "who"))
    al = fh("/nfs/all")
    for c in root, bob, Client(PORT, cred=AUTH_NONE):
        a = ok(c.create(al, "who")).attr
        eq((a.uid, a.gid), (100, 31))
        ok(c.remove(al, "who"))


# Handles

@check("first")
def handles():
    d = fh("/nfs/rw")
    a = ok(alice.getattr(d)).attr
    f = ok(alice.create(d, "gone")).fh
    for bad in (b"", b"x", b"\0" * 8, b"\0" * 64, b"\xff" * 64, b"\xff" * 9,
                d[:-1], d + b"\0", d[:8]):
        eq(alice.getattr(bad).status in ("BADHANDLE", "STALE"), True, repr(bad))
    fails("GARBAGE_ARGS", alice.getattr, b"x" * 65)
    # the device, the inode, its generation and the length of the rest:
    # with one byte changed, it is not the same object's handle
    for i in range(9):
        bad = bytearray(f)
        bad[i] ^= 0x41
        res = alice.getattr(bytes(bad))
        if res.status == "OK":
            raise AssertionError("byte %d of a handle does not count" % i)
    ok(alice.remove(d, "gone"))
    eq(alice.getattr(f).status, "STALE")
    eq(alice.read(f, 0, 1).status, "STALE")
    # the next file gets the same inode, but is not the same file
    g = ok(alice.create(d, "next"))
    eq(alice.getattr(f).status, "STALE")
    eq(alice.write(f, 0, b"x").status, "STALE")
    ok(alice.remove(d, "next"))
    eq(ok(alice.getattr(d)).attr.fileid, a.fileid)
    FH["reused"] = g.fh[2:4] == f[2:4]
    eq(FH["reused"], True, "the inode was used again")


@check("first")
def handle_outside():
    """A handle that was made up does not reach what is not exported."""
    d = fh("/nfs/rw")
    etc = bytearray(d)
    # the root directory: inode 2, no names, any generation
    for gen in range(4):
        bad = bytes(etc[:2]) + struct.pack("<HLB", 2, gen, 0)
        res = alice.getattr(bad)
        eq(res.status in ("ACCES", "STALE"), True, res.status)


@check("first")
def deep():
    """Directories inside each other, up to the longest path."""
    d = ok(alice.lookup(fh("/nfs/rw"), "deep")).fh
    made, at = [], d
    for i in range(60):
        res = alice.mkdir(at, "d%d" % i)
        if res.status != "OK" or res.fh is None:
            break
        made.append((at, "d%d" % i))
        at = res.fh
        eq(ok(alice.getattr(at)).attr.type, DIR)
    eq(len(made) >= 40, True, "%d deep" % len(made))
    eq(res.status in ("NAMETOOLONG", "OK"), True, res.status)
    alice.rmdir(at, "d%d" % len(made))
    for at, name in reversed(made):
        ok(alice.rmdir(at, name))
    at, made = d, []
    for i in range(5):
        res = alice.mkdir(at, "%d" % i + "x" * 60)
        if res.status != "OK":
            break
        made.append((at, "%d" % i + "x" * 60))
        at = res.fh
    eq(res.status, "NAMETOOLONG")
    eq(len(made), 3)
    for at, name in reversed(made):
        ok(alice.rmdir(at, name))


# The connection

@check("first")
def malformed():
    d = fh("/nfs/rw")
    whole = opaque(d) + opaque("name") + u32(1) + nfs3.sattr(mode=0o600)
    for n in range(0, len(whole), 4):
        fails("GARBAGE_ARGS", alice.call, NFS, 3, 8, whole[:n])
    for args in (u32(0xFFFFFFFF), u32(0x7FFFFFFF) + b"x" * 100, u32(65536),
                 opaque(d) + u32(0xFFFFFFFC), opaque(d) + u32(0x10004) + b"name"):
        fails("GARBAGE_ARGS", alice.call, NFS, 3, 3, args)
    fails("GARBAGE_ARGS", alice.call, NFS, 3, 8, opaque(d) + opaque("x") + u32(3))
    fails("GARBAGE_ARGS", alice.call, NFS, 3, 7,
          opaque(d) + u64(0) + u32(8193, 0) + u32(8193) + b"x" * 1000)
    eq(alice.lookup(d, "x").status, "NOENT")
    alice.null()
    # credentials
    for cred, want in (
            (u32(1) + opaque(b"xx"), "AUTH_ERROR 1"),
            (nfs3.unix_auth(1, 1, range(17)), "AUTH_ERROR 1"),
            (u32(1) + opaque(u32(0) + opaque("x" * 256) + u32(1, 1, 0)),
             "AUTH_ERROR 1"),
            (u32(3) + opaque(b"1234"), "AUTH_ERROR 2")):
        c = Client(PORT, cred=cred)
        try:
            c.getattr(d)
        except RpcError as e:
            eq(str(e).split()[0], want.split()[0])
        else:
            raise AssertionError("credentials %r were taken" % cred)
        c.close()


@check("first")
def records():
    """A request in many pieces, and many requests in one."""
    d = fh("/nfs/rw")
    c = Client(PORT, 100, 31)
    s = c.connect()
    args = opaque(d)
    m = c.header(NFS, 3, 1) + args
    record = u32(0x80000000 | len(m)) + m
    for i in range(0, len(record), 7):
        s.sendall(record[i:i + 7])
        time.sleep(0.002)
    eq(c.result(c.record()).u32(), 0)
    # fragments
    c.header(NFS, 3, 1)
    m = c.header(NFS, 3, 1) + args
    s.sendall(u32(10) + m[:10] + u32(30) + m[10:40]
              + u32(0x80000000 | len(m) - 40) + m[40:])
    eq(c.result(c.record()).u32(), 0)
    # several at once: the replies come in order
    first = Client.xid + 1
    out = b""
    for _ in range(20):
        m = c.header(NFS, 3, 1) + args
        out += u32(0x80000000 | len(m)) + m
    s.sendall(out)
    for i in range(20):
        eq(c.result(c.record(), first + i).u32(), 0)
    c.close()
    # too long, and not a request at all: the server hangs up
    for junk in (u32(0x80010000) + b"x" * 65536, u32(0x8000FFFF) + b"x" * 65535,
                 b"GET / HTTP/1.0\r\n\r\n" + b"x" * 100, u32(0x80000000),
                 u32(0x80000004) + b"junk", u32(0) * 100,
                 u32(0x80000028, 77, 0, 3, NFS, 3, 0, 0, 0, 0, 0)):
        c = Client(PORT)
        try:
            c.connect().sendall(junk)
            c.sock.shutdown(1)
            eq(c.record(), b"")
        except (BrokenPipeError, ConnectionResetError):
            pass
        c.close()
    alice.null()


@check("first")
def connections():
    """More clients than the server keeps, and one that stops halfway."""
    d = fh("/nfs/rw")
    half = Client(PORT)
    half.connect().sendall(u32(0x80000100) + b"x" * 20)
    many = [Client(PORT, 100, 31) for _ in range(14)]
    for c in many:
        ok(c.getattr(d))
    for c in many[-3:]:
        ok(c.getattr(d))
    for c in many:
        c.close()
    half.close()
    for _ in range(30):
        c = Client(PORT, 100, 31)
        c.null()
        c.close()
    ok(alice.getattr(d))


@check("first")
def noise():
    """Requests with bytes changed at random must leave the server up."""
    d = fh("/nfs/rw")
    p = ok(alice.lookup(d, "pub")).fh
    f = ok(alice.create(p, "noise", mode=0o666)).fh
    rnd = random.Random(1813)
    calls = [(1, opaque(f)), (2, opaque(f) + nfs3.sattr(mode=0o666) + u32(0)),
             (3, opaque(p) + opaque("noise")), (4, opaque(f) + u32(63)),
             (5, opaque(f)), (6, opaque(f) + u64(0) + u32(100)),
             (7, opaque(f) + u64(0) + u32(8, 0) + opaque("12345678")),
             (8, opaque(p) + opaque("n2") + u32(0) + nfs3.sattr(mode=0o666)),
             (9, opaque(p) + opaque("n3") + nfs3.sattr()),
             (10, opaque(p) + opaque("n4") + nfs3.sattr() + opaque("target")),
             (11, opaque(p) + opaque("n5") + u32(6) + nfs3.sattr()),
             (12, opaque(p) + opaque("n2")), (13, opaque(p) + opaque("n3")),
             (14, opaque(p) + opaque("n4") + opaque(p) + opaque("n6")),
             (15, opaque(f) + opaque(p) + opaque("n7")),
             (16, opaque(p) + u64(0) + b"\0" * 8 + u32(500)),
             (17, opaque(p) + u64(0) + b"\0" * 8 + u32(500, 500)),
             (18, opaque(p)), (19, opaque(p)), (20, opaque(p)),
             (21, opaque(f) + u64(0) + u32(0))]
    c = Client(PORT, 300, 300)
    for n in range(1200):
        proc, args = rnd.choice(calls)
        args = bytearray(args)
        for _ in range(rnd.randrange(4)):
            args[rnd.randrange(len(args))] = rnd.choice(
                (0, 1, 0x7F, 0x80, 0xFF, rnd.randrange(256)))
        if rnd.random() < 0.05:
            args = args[:rnd.randrange(len(args))]
        try:
            c.call(NFS, 3, proc, bytes(args))
        except RpcError as e:
            if str(e) not in ("GARBAGE_ARGS",):
                raise AssertionError("request %d: %s" % (n, e))
    c.close()
    r = root
    for name in alice.names(p):
        if name not in (b".", b".."):
            name = name.decode()
            if alice.remove(p, name).status == "ISDIR":
                eq(Client(PORT, 300, 300).rmdir(p, name).status, "OK")
    ok(r.getattr(d))


@check("first")
def leave():
    """What the other phases, and the check of the files, look at."""
    d = fh("/nfs/rw")
    k = ok(alice.mkdir(d, "kept", mode=0o755)).fh
    f = ok(alice.create(k, "file", mode=0o644)).fh
    data = random.Random(3).randbytes(50000)
    for at in range(0, len(data), 8192):
        ok(alice.write(f, at, data[at:at + 8192], 0))
    ok(alice.commit(f))
    ok(alice.symlink(k, "link", "file"))
    with open("handles.json", "w") as out:
        json.dump({n: h.hex() for n, h in
                   (("dir", d), ("kept", k), ("file", f))}, out)


@check("restart")
def handles_last():
    with open("handles.json") as f:
        h = {n: bytes.fromhex(v) for n, v in json.load(f).items()}
    eq(ok(alice.getattr(h["file"])).attr.size, 50000)
    eq(alice.readall(h["file"]), random.Random(3).randbytes(50000))
    eq(set(alice.names(h["kept"])), {b".", b"..", b"file", b"link"})
    eq(ok(alice.lookup(h["kept"], "file")).fh, h["file"])
    eq(alice.mounts(), [])


@check("restart")
def speed():
    """Not a check: how fast data goes, in the machine's own time."""
    d = fh("/nfs/rw")
    f = ok(alice.create(d, "speed")).fh
    data = random.Random(5).randbytes(8192)

    def now():
        # the server's clock, from the times it gives a file
        return ok(alice.setattr(d, mtime="server", atime="server")).wcc[1].ctime[0]
    for what, n, go in (
            ("write", 64, lambda i: ok(alice.write(f, i * 8192, data, 0))),
            ("read", 64, lambda i: ok(alice.read(f, i * 8192, 8192))),
            ("getattr", 200, lambda i: ok(alice.getattr(f))),
            ("lookup", 200, lambda i: ok(alice.lookup(d, "speed")))):
        start = now()
        for i in range(n):
            go(i)
        if what == "write":
            ok(alice.commit(f))
        took = max(now() - start, 1)
        if n == 64:
            print("   %s: %d KB/s" % (what, n * 8 / took))
        else:
            print("   %s: %.1f ms" % (what, 1000 * took / n))
    ok(alice.remove(d, "speed"))


@check("exports")
def exports():
    """/nfs/rw is now read-only, /nfs/rw2 is new, /nfs/ro is gone."""
    with open("handles.json") as f:
        d = bytes.fromhex(json.load(f)["dir"])
    ok(alice.getattr(d))
    eq(alice.create(d, "x").status, "ROFS")
    ok(alice.mnt("/nfs/rw2"))
    eq(alice.mnt("/nfs/ro").status, "ACCES")
    eq(alice.exports(), [("/nfs/rw", ["*"]), ("/nfs/rw2", ["*"])])


def main():
    if len(sys.argv) < 2 or sys.argv[1] not in CHECKS:
        sys.exit(__doc__)
    todo = CHECKS[sys.argv[1]]
    if sys.argv[2:]:
        todo = [f for f in todo if f.__name__.strip("_") in sys.argv[2:]]
    bad = 0
    for f in todo:
        start = time.time()
        try:
            f()
        except Exception:
            bad += 1
            print("BAD %s" % f.__name__.strip("_"))
            traceback.print_exc(file=sys.stdout)
        else:
            print("ok %s (%.1f s)" % (f.__name__.strip("_"), time.time() - start))
        sys.stdout.flush()
    print("%s: %d ok, %d bad" % (sys.argv[1], len(todo) - bad, bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
