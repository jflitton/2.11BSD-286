#!/usr/bin/env python3
"""The system's tar(1), on the build host, for tools/build/build.sh.

usage: tar.py OUT KEY [ARG...]

The host's tar does the work.  Run by root, as make install is on the
system, tar x keeps the owner and group a file had where it was
archived, and what share/learn's Makefile archives is the system's
/usr/src, whose files are root's and wheel's.  So for each file and
directory tar writes in OUT/dest, a line in OUT/meta gives that owner
and group, as chown.py's lines do.  tar.py reads the archive from a
file of its own, to list it.
"""
import os
import shutil
import subprocess
import sys
import tempfile

out = sys.argv[1]
args = sys.argv[2:]
dest = out + "/dest"
tar = shutil.which("tar", path="/usr/bin:/bin")
if not args or "x" not in args[0]:
    os.execv(tar, ["tar"] + args)
key, rest = args[0], args[1:]
if "f" not in key or rest[:1] != ["-"]:
    sys.exit("tar.py: x only from the standard input, xf -")
with tempfile.NamedTemporaryFile(dir=out) as a:
    a.write(sys.stdin.buffer.read())
    a.flush()
    status = subprocess.call([tar, key, a.name] + rest[1:])
    names = subprocess.run([tar, "tf", a.name], check=True,
                           capture_output=True, text=True).stdout.split()
with open(out + "/meta", "a") as m:
    for n in names:
        t = os.path.abspath(n)
        if t.startswith(dest + "/") and os.path.lexists(t):
            m.write("%s = root wheel %d -\n" % (t[len(dest):],
                                                 os.lstat(t).st_ino))
sys.exit(status)
