"""NFS version 3, the mount protocol and portmap from a client's side.

Just enough of RFC 1813, RFC 1831 and RFC 1833 to send any request to
unfsd and read its reply, over TCP, and over UDP for portmap.  The checks
in client.py use it.  It keeps no state and caches nothing, so that each
call is one request.
"""
import socket
import struct

PMAP, NFS, MOUNT = 100000, 100003, 100005

# The type of an object
REG, DIR, BLK, CHR, LNK, SOCK, FIFO = range(1, 8)

STATUS = {
    0: "OK", 1: "PERM", 2: "NOENT", 5: "IO", 6: "NXIO", 13: "ACCES",
    17: "EXIST", 18: "XDEV", 19: "NODEV", 20: "NOTDIR", 21: "ISDIR",
    22: "INVAL", 27: "FBIG", 28: "NOSPC", 30: "ROFS", 31: "MLINK",
    63: "NAMETOOLONG", 66: "NOTEMPTY", 69: "DQUOT", 70: "STALE",
    71: "REMOTE", 10001: "BADHANDLE", 10002: "NOT_SYNC",
    10003: "BAD_COOKIE", 10004: "NOTSUPP", 10005: "TOOSMALL",
    10006: "SERVERFAULT", 10007: "BADTYPE", 10008: "JUKEBOX"}


class RpcError(Exception):
    """The server answered, but not with the result of the procedure.
    The argument says what: "PROG_UNAVAIL", "GARBAGE_ARGS" and so on."""


def u32(*n):
    return b"".join(struct.pack(">L", i & 0xFFFFFFFF) for i in n)


def u64(n):
    return struct.pack(">Q", n)


def opaque(b):
    if isinstance(b, str):
        b = b.encode("latin-1")
    return u32(len(b)) + b + b"\0" * (-len(b) % 4)


class Reply:
    """Reads the fields of a reply in turn."""

    def __init__(self, data):
        self.data, self.at = data, 0

    def raw(self, n):
        if self.at + n > len(self.data):
            raise ValueError("the reply ends too early")
        b = self.data[self.at:self.at + n]
        self.at += n
        return b

    def u32(self):
        return struct.unpack(">L", self.raw(4))[0]

    def u64(self):
        return struct.unpack(">Q", self.raw(8))[0]

    def bool(self):
        n = self.u32()
        if n > 1:
            raise ValueError("a boolean of %d" % n)
        return n == 1

    def opaque(self):
        n = self.u32()
        b = self.raw(n)
        if self.raw(-n % 4).strip(b"\0"):
            raise ValueError("padding that is not zero")
        return b

    def end(self):
        if self.at != len(self.data):
            raise ValueError("%d bytes after the reply" % (len(self.data) - self.at))


class Attr:
    """An object's attributes, fattr3."""

    def __init__(self, r):
        self.type, self.mode, self.nlink, self.uid, self.gid = (
            r.u32() for _ in range(5))
        self.size, self.used = r.u64(), r.u64()
        self.rdev = (r.u32(), r.u32())
        self.fsid, self.fileid = r.u64(), r.u64()
        self.atime, self.mtime, self.ctime = (
            (r.u32(), r.u32()) for _ in range(3))

    def __eq__(self, other):
        return self.__dict__ == other.__dict__

    def __repr__(self):
        return repr(self.__dict__)


def post_attr(r):
    return Attr(r) if r.bool() else None


def wcc(r):
    """What a reply says of an object before and after the request:
    ((size, mtime, ctime) or None, Attr or None)."""
    before = None
    if r.bool():
        before = (r.u64(), (r.u32(), r.u32()), (r.u32(), r.u32()))
    return before, post_attr(r)


def sattr(mode=None, uid=None, gid=None, size=None, atime=None, mtime=None):
    """The attributes to set, sattr3.  A time is "server" or seconds."""
    out = b""
    for v in (mode, uid, gid):
        out += u32(0) if v is None else u32(1, v)
    out += u32(0) if size is None else u32(1) + u64(size)
    for v in (atime, mtime):
        out += u32(0) if v is None else u32(1) if v == "server" else u32(2, v, 0)
    return out


def unix_auth(uid, gid, groups=(), name=b"client"):
    body = u32(0) + opaque(name) + u32(uid, gid, len(groups), *groups)
    return u32(1) + opaque(body)


AUTH_NONE = u32(0, 0)


class Result:
    """A procedure's status by name, and the fields of its result."""

    def __init__(self, status, **fields):
        self.status = status
        self.__dict__.update(fields)

    def __repr__(self):
        return repr(self.__dict__)


class Client:
    """One connection to the server, used by one user."""
    xid = 0x286

    def __init__(self, port, uid=0, gid=0, groups=(), cred=None, timeout=60):
        self.port, self.timeout = port, timeout
        self.cred = unix_auth(uid, gid, groups) if cred is None else cred
        self.sock = None

    def connect(self):
        if self.sock is None:
            self.sock = socket.create_connection(("127.0.0.1", self.port),
                                                 self.timeout)
            self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        return self.sock

    def close(self):
        if self.sock:
            self.sock.close()
            self.sock = None

    def header(self, prog, vers, proc):
        Client.xid += 1
        return u32(Client.xid, 0, 2, prog, vers, proc) + self.cred + AUTH_NONE

    def send(self, message):
        """Send MESSAGE as a record of one fragment."""
        self.connect().sendall(u32(0x80000000 | len(message)) + message)

    def record(self):
        """The next record from the server.  b"" if it closed."""
        data, last = b"", False
        while not last:
            head = self.bytes(4)
            if not head:
                return b""
            n = struct.unpack(">L", head)[0]
            last = bool(n & 0x80000000)
            data += self.bytes(n & 0x7FFFFFFF)
        return data

    def bytes(self, n):
        data = b""
        while len(data) < n:
            try:
                more = self.sock.recv(n - len(data))
            except ConnectionResetError:
                more = b""
            if not more:
                if data:
                    raise ValueError("the connection closed inside a record")
                return b""
            data += more
        return data

    def result(self, data, xid=None):
        """A Reply at the result of a call, or RpcError."""
        if not data:
            self.close()
            raise RpcError("CLOSED")
        r = Reply(data)
        got = r.u32()
        if got != (Client.xid if xid is None else xid):
            raise ValueError("the reply is to call %x, not %x" % (got, Client.xid))
        if r.u32() != 1:
            raise ValueError("not a reply")
        if r.u32() != 0:        # denied
            if r.u32() == 0:
                raise RpcError("RPC_MISMATCH %d %d" % (r.u32(), r.u32()))
            raise RpcError("AUTH_ERROR %d" % r.u32())
        r.u32()
        r.opaque()
        stat = r.u32()
        if stat == 2:
            raise RpcError("PROG_MISMATCH %d %d" % (r.u32(), r.u32()))
        if stat:
            raise RpcError({1: "PROG_UNAVAIL", 3: "PROC_UNAVAIL",
                            4: "GARBAGE_ARGS", 5: "SYSTEM_ERR"}[stat])
        return r

    def call(self, prog, vers, proc, args=b""):
        """Call a procedure.  The server closes the connection that it has
        not heard from for the longest when it has too many, so a
        connection that was used before may be gone.  Then the call is
        made again on a new one, as every NFS client does."""
        again = self.sock is not None
        while True:
            try:
                self.send(self.header(prog, vers, proc) + args)
                data = self.record()
            except (BrokenPipeError, ConnectionResetError):
                data = b""
            if data or not again:
                return self.result(data)
            self.close()
            again = False

    def nfs(self, proc, args=b""):
        """Call an NFS procedure.  Returns its status and the rest."""
        r = self.call(NFS, 3, proc, args)
        return STATUS[r.u32()], r

    # The mount protocol

    def mnt(self, path, vers=3):
        r = self.call(MOUNT, vers, 1, opaque(path))
        status = STATUS[r.u32()]
        if status != "OK":
            r.end()
            return Result(status, fh=None)
        fh = r.opaque()
        flavors = [r.u32() for _ in range(r.u32())]
        r.end()
        return Result(status, fh=fh, flavors=flavors)

    def mounts(self):
        r, out = self.call(MOUNT, 3, 2), []
        while r.bool():
            out.append((r.opaque().decode(), r.opaque().decode()))
        r.end()
        return out

    def umnt(self, path):
        self.call(MOUNT, 3, 3, opaque(path)).end()

    def umntall(self):
        self.call(MOUNT, 3, 4).end()

    def exports(self, vers=3):
        r, out = self.call(MOUNT, vers, 5), []
        while r.bool():
            path, hosts = r.opaque().decode(), []
            while r.bool():
                hosts.append(r.opaque().decode())
            out.append((path, hosts))
        r.end()
        return out

    # NFS

    def null(self):
        self.call(NFS, 3, 0).end()

    def getattr(self, fh):
        s, r = self.nfs(1, opaque(fh))
        a = Attr(r) if s == "OK" else None
        r.end()
        return Result(s, attr=a)

    def setattr(self, fh, guard=None, **new):
        s, r = self.nfs(2, opaque(fh) + sattr(**new)
                        + (u32(0) if guard is None else u32(1, *guard)))
        res = Result(s, wcc=wcc(r))
        r.end()
        return res

    def lookup(self, fh, name):
        s, r = self.nfs(3, opaque(fh) + opaque(name))
        res = Result(s, fh=None, attr=None)
        if s == "OK":
            res.fh, res.attr = r.opaque(), post_attr(r)
        res.dir = post_attr(r)
        r.end()
        return res

    def access(self, fh, want=0x3F):
        s, r = self.nfs(4, opaque(fh) + u32(want))
        res = Result(s, attr=post_attr(r), access=r.u32() if s == "OK" else None)
        r.end()
        return res

    def readlink(self, fh):
        s, r = self.nfs(5, opaque(fh))
        res = Result(s, attr=post_attr(r), path=r.opaque() if s == "OK" else None)
        r.end()
        return res

    def read(self, fh, offset, count):
        s, r = self.nfs(6, opaque(fh) + u64(offset) + u32(count))
        res = Result(s, attr=post_attr(r), data=None, eof=None)
        if s == "OK":
            n, res.eof, res.data = r.u32(), r.bool(), r.opaque()
            if n != len(res.data):
                raise ValueError("a count of %d for %d bytes" % (n, len(res.data)))
        r.end()
        return res

    def write(self, fh, offset, data, stable=2, count=None):
        s, r = self.nfs(7, opaque(fh) + u64(offset)
                        + u32(len(data) if count is None else count, stable)
                        + opaque(data))
        res = Result(s, wcc=wcc(r), count=None)
        if s == "OK":
            res.count, res.committed, res.verf = r.u32(), r.u32(), r.raw(8)
        r.end()
        return res

    def made(self, proc, args):
        """The reply of CREATE, MKDIR, SYMLINK and MKNOD."""
        s, r = self.nfs(proc, args)
        res = Result(s, fh=None, attr=None)
        if s == "OK":
            res.fh = r.opaque() if r.bool() else None
            res.attr = post_attr(r)
        res.wcc = wcc(r)
        r.end()
        return res

    def create(self, fh, name, how="unchecked", verf=b"\0" * 8, **attr):
        args = opaque(fh) + opaque(name)
        if how == "exclusive":
            args += u32(2) + verf
        else:
            args += u32({"unchecked": 0, "guarded": 1}[how]) + sattr(**attr)
        return self.made(8, args)

    def mkdir(self, fh, name, **attr):
        return self.made(9, opaque(fh) + opaque(name) + sattr(**attr))

    def symlink(self, fh, name, path, **attr):
        return self.made(10, opaque(fh) + opaque(name) + sattr(**attr) + opaque(path))

    def mknod(self, fh, name, kind, dev=(0, 0), **attr):
        args = opaque(fh) + opaque(name) + u32(kind)
        if kind in (CHR, BLK, SOCK, FIFO):
            args += sattr(**attr)
        if kind in (CHR, BLK):
            args += u32(*dev)
        return self.made(11, args)

    def remove(self, fh, name, proc=12):
        s, r = self.nfs(proc, opaque(fh) + opaque(name))
        res = Result(s, wcc=wcc(r))
        r.end()
        return res

    def rmdir(self, fh, name):
        return self.remove(fh, name, 13)

    def rename(self, fh, name, tofh, toname):
        s, r = self.nfs(14, opaque(fh) + opaque(name) + opaque(tofh) + opaque(toname))
        res = Result(s, wcc=wcc(r), towcc=wcc(r))
        r.end()
        return res

    def link(self, fh, dirfh, name):
        s, r = self.nfs(15, opaque(fh) + opaque(dirfh) + opaque(name))
        res = Result(s, attr=post_attr(r), wcc=wcc(r))
        r.end()
        return res

    def readdir(self, fh, cookie=0, verf=b"\0" * 8, count=4096):
        """One READDIR.  entries are (fileid, name, cookie)."""
        s, r = self.nfs(16, opaque(fh) + u64(cookie) + verf + u32(count))
        res = Result(s, attr=post_attr(r), entries=None, eof=None)
        if s == "OK":
            res.verf, res.entries = r.raw(8), []
            while r.bool():
                res.entries.append((r.u64(), r.opaque(), r.u64()))
            res.eof = r.bool()
            # what count limits: all after the RPC header and the status
            res.size = len(r.data) - 24 - 4
        r.end()
        return res

    def readdirplus(self, fh):
        s, r = self.nfs(17, opaque(fh) + u64(0) + b"\0" * 8 + u32(4096, 8192))
        res = Result(s, attr=post_attr(r))
        r.end()
        return res

    def fsstat(self, fh):
        s, r = self.nfs(18, opaque(fh))
        res = Result(s, attr=post_attr(r))
        if s == "OK":
            (res.tbytes, res.fbytes, res.abytes, res.tfiles, res.ffiles,
             res.afiles, res.invarsec) = [r.u64() for _ in range(6)] + [r.u32()]
        r.end()
        return res

    def fsinfo(self, fh):
        s, r = self.nfs(19, opaque(fh))
        res = Result(s, attr=post_attr(r))
        if s == "OK":
            (res.rtmax, res.rtpref, res.rtmult, res.wtmax, res.wtpref,
             res.wtmult, res.dtpref) = [r.u32() for _ in range(7)]
            res.maxfilesize = r.u64()
            res.delta = (r.u32(), r.u32())
            res.properties = r.u32()
        r.end()
        return res

    def pathconf(self, fh):
        s, r = self.nfs(20, opaque(fh))
        res = Result(s, attr=post_attr(r))
        if s == "OK":
            res.linkmax, res.name_max = r.u32(), r.u32()
            (res.no_trunc, res.chown_restricted, res.case_insensitive,
             res.case_preserving) = [r.bool() for _ in range(4)]
        r.end()
        return res

    def commit(self, fh, offset=0, count=0):
        s, r = self.nfs(21, opaque(fh) + u64(offset) + u32(count))
        res = Result(s, wcc=wcc(r), verf=r.raw(8) if s == "OK" else None)
        r.end()
        return res

    # What programs do with several requests

    def names(self, fh, count=4096):
        """Every entry of a directory: {name: fileid}."""
        out, cookie, verf = {}, 0, b"\0" * 8
        while True:
            res = self.readdir(fh, cookie, verf, count)
            if res.status != "OK":
                raise ValueError("READDIR: " + res.status)
            if res.size > count:
                raise ValueError("READDIR: %d bytes for a count of %d"
                                 % (res.size, count))
            for fileid, name, cookie in res.entries:
                if name in out:
                    raise ValueError("READDIR: %r twice" % name)
                out[name] = fileid
            if res.eof:
                return out
            verf = res.verf

    def readall(self, fh, count=8192):
        data = b""
        while True:
            res = self.read(fh, len(data), count)
            if res.status != "OK":
                raise ValueError("READ: " + res.status)
            data += res.data
            if res.eof:
                return data


def pmap_udp(port, proc, args=b"", timeout=20):
    """A call to portmap over UDP, whose reply is a Reply."""
    c = Client(0, cred=AUTH_NONE)
    message = c.header(PMAP, 2, proc) + args
    xid = Client.xid
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.settimeout(timeout)
    try:
        s.sendto(message, ("127.0.0.1", port))
        return c.result(s.recv(4096), xid)
    finally:
        s.close()
