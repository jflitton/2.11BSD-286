#!/usr/bin/env python3
"""The other end of the stalled connections in tests/network, which the
system reaches at 10.0.2.2, port 8868.

usage: stalld.py

The first byte the system sends on a connection says what to do with the
connection:

    s   stall: read nothing more until the system asks for a release,
        then read to the end, and answer with how many bytes came.  They
        must be the bytes that stall.c (in tests/network/checks) sends;
        otherwise the answer is "wrong".
    f   flood: send SIZE bytes of the same kind, as fast as the system
        takes them, and close.
    g   go: release the stalled connections, and those that stall later
        until the next "h".
    h   hold: stall again.

It listens on every interface, as nntpd.py does, and runs until killed.
"""
import socket
import threading

PORT = 8868
SIZE = 16384            # four times what a TCP socket of the system holds
CYCLE = bytes(range(251))

go = threading.Event()


def stalled(c):
    go.wait()
    n = 0
    right = True
    while True:
        b = c.recv(65536)
        if not b:
            break
        at = n % 251
        want = (CYCLE * (len(b) // 251 + 2))[at:at + len(b)]
        right = right and b == want
        n += len(b)
    c.sendall(b"%d\n" % n if right else b"wrong\n")


def serve(c):
    try:
        what = c.recv(1)
        if what == b"s":
            stalled(c)
        elif what == b"f":
            c.sendall((CYCLE * (SIZE // 251 + 1))[:SIZE])
        elif what == b"g":
            go.set()
        elif what == b"h":
            go.clear()
    except OSError:
        pass            # the system closed the connection or dropped it
    finally:
        c.close()


def main():
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    # A small buffer, so that a stalled connection fills soon.  The
    # sockets that accept returns have it too.
    s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
    s.bind(("", PORT))
    s.listen(64)
    while True:
        c, _ = s.accept()
        threading.Thread(target=serve, args=(c,), daemon=True).start()


if __name__ == "__main__":
    main()
