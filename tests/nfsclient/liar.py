#!/usr/bin/env python3
"""An NFS server that gives answers no good server gives (run.sh).

usage: liar.py PORTFILE LOG

MOUNT and NFS are on one TCP port, which is written to PORTFILE: mount with
-o port=P,mountport=P.  The one directory has these files, and nothing can
be changed.  LOG gets a line for each WRITE, which succeeds.

  f       some text
  minus1  a READ fails with status -1, which is ERESTART in the kernel
  minus2  and with -2, which is EJUSTRETURN
  odd     and with 11, EAGAIN, which NFS does not have
  big     is 3 GB long, all zeros
"""
import os
import socket
import struct
import sys
import threading

DIR = 2
FILES = {b"f": 3, b"minus1": 4, b"minus2": 5, b"odd": 6, b"big": 7}
TEXT = b"some text\n"
SIZES = {DIR: 512, 7: 3 << 30}
LIES = {4: 0xffffffff, 5: 0xfffffffe, 6: 11}


def words(*values):
    return struct.pack(">%dI" % len(values), *values)


def opaque(data):
    return words(len(data)) + data + bytes(-len(data) % 4)


def attributes(ino):
    size = SIZES.get(ino, len(TEXT))
    kind, mode = (2, 0o755) if ino == DIR else (1, 0o644)
    return (words(kind, mode, 1, 0, 0) + struct.pack(">QQ", size, size) +
            words(0, 0, 0, 1, 0, ino) + words(1000000000, 0) * 3)


def post(ino):
    return words(1) + attributes(ino)


class Arguments:
    def __init__(self, data):
        self.data = data

    def take(self, n):
        part, self.data = self.data[:n], self.data[n:]
        return part

    def word(self):
        return struct.unpack(">I", self.take(4))[0]

    def long(self):
        return struct.unpack(">Q", self.take(8))[0]

    def opaque(self):
        n = self.word()
        return self.take(n + -n % 4)[:n]


def nfs(proc, a, log):
    if proc == 0:
        return b""
    ino = struct.unpack(">I", a.opaque())[0]
    if proc == 1:                                   # GETATTR
        return words(0) + attributes(ino)
    if proc == 3:                                   # LOOKUP
        found = FILES.get(a.opaque())
        if found is None:
            return words(2) + post(ino)
        return words(0) + opaque(words(found)) + post(found) + post(ino)
    if proc == 4:                                   # ACCESS
        return words(0) + post(ino) + words(a.word())
    if proc == 6:                                   # READ
        offset, count = a.long(), a.word()
        if ino in LIES:
            return words(LIES[ino]) + post(ino)
        if ino == 7:
            data = bytes(count)
        else:
            data = TEXT[offset:offset + count]
        return words(0) + post(ino) + words(len(data), not data) + opaque(data)
    if proc == 7:                                   # WRITE
        offset, count = a.long(), a.word()
        print("the server was told to write %d at %d" % (count, offset),
              file=log, flush=True)
        return words(0, 0) + post(ino) + words(count, 2) + bytes(8)
    if proc == 16:                                  # READDIR
        names = [(b".", DIR), (b"..", DIR)] + sorted(FILES.items())
        out = b"".join(words(1, 0, i) + opaque(name) + words(0, n + 1)
                       for n, (name, i) in enumerate(names))
        return words(0) + post(ino) + bytes(8) + out + words(0, 1)
    if proc == 19:                                  # FSINFO
        return (words(0) + post(ino) + words(8192, 8192, 512, 8192, 8192, 512,
                                             8192, 255, 0xffffffff, 0, 1, 0x1b))
    if proc == 21:                                  # COMMIT
        return words(0, 0) + post(ino) + bytes(8)
    return words(30, 0, 0, 0, 0)                    # read-only


def reply(record, log):
    a = Arguments(record)
    xid, _, _, program, _, proc = (a.word() for _ in range(6))
    for _ in range(2):                              # credentials, verifier
        a.word()
        a.opaque()
    if program == 100003:
        results = nfs(proc, a, log)
    elif proc == 1:                                 # MNT
        results = words(0) + opaque(words(DIR)) + words(1, 1)
    else:
        results = b""
    return words(xid, 1, 0, 0, 0, 0) + results


def serve(connection, log):
    with connection, connection.makefile("rb") as calls:
        while len(mark := calls.read(4)) == 4:
            record = calls.read(struct.unpack(">I", mark)[0] & 0x7fffffff)
            answer = reply(record, log)
            connection.sendall(words(0x80000000 | len(answer)) + answer)


def main():
    listener = socket.create_server(("127.0.0.1", 0))
    with open(sys.argv[2], "w") as log:
        with open(sys.argv[1] + ".new", "w") as f:
            print("port=%d" % listener.getsockname()[1], file=f)
        os.rename(sys.argv[1] + ".new", sys.argv[1])
        while True:
            connection, _ = listener.accept()
            threading.Thread(target=serve, args=(connection, log),
                             daemon=True).start()


main()
