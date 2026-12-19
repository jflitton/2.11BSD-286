#!/usr/bin/env python3
"""A small NTP server on the host for tests/network's ntpset check, which
the system reaches at 10.0.2.2.

usage: ntpd.py

It listens on UDP port 123 on every interface, as nntpd.py listens on
its port, and answers each request as a server of stratum 1.  The time
it gives depends on the clock of the system that asks, which the
request carries:

- to a system whose clock is as it was at its last request, or its
  first, it gives that clock's time and an hour more;
- to a system whose clock is not, it gives the time the clock would
  have had.

So `ntp -sf 10.0.2.2' run once puts the system's clock an hour ahead,
and run again puts it back.  The time is never the host's own: the
emulated machine's seconds are shorter than the host's, and its clock
is minutes ahead of the host's by the time the check runs.  It runs
until killed.
"""
import socket
import struct
import time

EPOCH = 2208988800      # seconds from 1900, where NTP counts from, to 1970
AHEAD = 3600


def stamp(t):
    """Unix time t as an NTP timestamp"""
    return struct.pack("!II", int(t) + EPOCH, int(t % 1 * 2 ** 32))


def main():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("", 123))
    was = None          # the system's clock less the host's, unchanged
    while True:
        data, peer = s.recvfrom(512)
        if len(data) < 48:
            continue
        seconds, fraction = struct.unpack("!II", data[40:48])
        theirs = seconds - EPOCH + fraction / 2 ** 32
        now = time.time()
        if was is None or abs(theirs - now - was) < AHEAD / 2:
            was = theirs - now
            ours = theirs + AHEAD
        else:
            ours = now + was
        # No leap second, version 1, a server; stratum 1; poll 6;
        # precision -6; no distance or dispersion; the clock's name;
        # then when the clock was set, the request's own time, when it
        # came and when this goes.
        s.sendto(struct.pack("!BBbb", 0x0C, 1, 6, -6) + bytes(8) + b"TEST" +
                 stamp(ours) + data[40:48] + stamp(ours) + stamp(ours), peer)


main()
