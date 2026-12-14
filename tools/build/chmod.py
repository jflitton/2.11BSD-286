#!/usr/bin/env python3
"""The system's chmod(1), on the build host, for
tools/build/build.sh.

usage: chmod.py OUT [-R] [-f] MODE file...

A path in the system's root means the same path in OUT/dest, as for
commands.sh's other commands.  The host's chmod changes the mode.  For
each file or directory of OUT/dest, and with -R each under a directory
there, chmod.py also writes a line in OUT/meta, as chown.py does,
saying what MODE, a number or u+s and the like, was to be: the host may
not give a file the bits of setuid, setgid and sticky, as the system
does.
"""
import os
import re
import subprocess
import sys

ROOT = re.compile(r"/(bin|sbin|etc|lib|usr|var)(/|$)")

out = sys.argv[1]
dest = out + "/dest"
a = []
for x in sys.argv[2:]:
    if x.startswith("//"):
        x = x[1:]
    if ROOT.match(x):
        x = dest + x
    a.append(x)
flags = [x for x in a if x in ("-R", "-f")]
rest = [x for x in a if x not in ("-R", "-f")]
status = subprocess.call(["/bin/chmod"] + flags + rest)
if len(rest) >= 2:
    mode = rest[0]
    with open(out + "/meta", "a") as m:
        for f in rest[1:]:
            t = os.path.abspath(f)
            if not t.startswith(dest + "/") or not os.path.lexists(t):
                continue
            found = [t]
            if "-R" in flags and os.path.isdir(t):
                found += [os.path.join(dp, n) for dp, dn, fn in os.walk(t)
                          for n in dn + fn]
            for t in found:
                m.write("%s %s = = %d -\n" % (t[len(dest):], mode,
                                               os.lstat(t).st_ino))
sys.exit(status)
