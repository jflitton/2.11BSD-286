#!/usr/bin/env python3
"""The system's install(1), on the build host, for
tools/build/build.sh.

usage: install.py OUT [-c] [-s] [-m mode] [-o owner] [-g group] file... to

The root is OUT/dest.  The target, to, is a name in the system's
root, or that name under OUT/dest (sh.py), and install.py installs to
the file or directory of that name under OUT/dest.  The target is a
directory if the root has a directory of that name (OUT/dirs) or
OUT/dest has one.  The mode, owner and group that install would have
given the file go in a line of OUT/meta, since only the system can
give a file to another user.  The line holds: the target, its mode,
owner and group, with - for an owner or group install was not told,
which leaves the file owned by whoever runs install and in its
directory's group; the number of its inode, as in chown.py's lines;
and the directory of usr/src whose Makefile installed the file, or -
for what etc's distribution installs (DISTRIBUTION in the
environment), which no directory's make install does
(tests/self/built.py).  The file installed in OUT/dest has the mode
except for setuid, setgid and sticky, which the host may not give it,
and its owner may read and write it.

-s strips the program with the system's strip (tools/strip.py), except
with STRIP=no in the environment, when the root's programs keep their
symbols.  A program
is kept with its symbols as well, in OUT/syms under the name it is
installed by, for what reads them (tools/kprof.py).
"""
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import script           # noqa: E402

out = sys.argv[1]
a = sys.argv[2:]
mode, owner, group, strip = "755", "-", "-", False
files = []
i = 0
while i < len(a):
    x = a[i]
    if x == "-c":
        pass
    elif x == "-s":
        strip = True
    elif x in ("-m", "-o", "-g", "-f"):
        i += 1
        if x == "-m":
            mode = a[i]
        elif x == "-o":
            owner = a[i]
        elif x == "-g":
            group = a[i]
    else:
        files.append(x)
    i += 1
if len(files) < 2:
    sys.exit("install: usage: install [-cs] [-m mode] [-o owner] "
             "[-g group] file ... to")
to = files.pop()
if to.startswith(out + "/dest/"):
    to = to[len(out + "/dest"):]
to = "/" + to.strip("/")
dirs = open(out + "/dirs").read().split()
isdir = to in dirs or os.path.isdir(out + "/dest" + to)
if len(files) > 1 and not isdir:
    sys.exit("install: %s: not a directory" % to)
src = os.path.join(out, "root", "usr", "src")
here = os.path.relpath(os.getcwd(), src)
if here.startswith("..") or os.environ.get("DISTRIBUTION"):
    here = "-"
for f in files:
    name = to + "/" + os.path.basename(f) if isdir else to
    t = out + "/dest" + name
    os.makedirs(os.path.dirname(t), exist_ok=True)
    if os.path.lexists(t):
        os.unlink(t)
    shutil.copyfile(f, t)
    if strip:
        os.makedirs(out + "/syms", exist_ok=True)
        shutil.copyfile(f, out + "/syms/" + os.path.basename(name))
        if os.environ.get("STRIP") != "no" and script.call(
                os.path.join(os.path.dirname(os.path.abspath(__file__)),
                             "strip.py"), [t]):
            sys.exit(1)
    os.chmod(t, int(mode, 8) & 0o777 | 0o600)
    with open(out + "/meta", "a") as m:
        m.write("%s %s %s %s %d %s\n" % (name, mode, owner, group,
                                          os.stat(t).st_ino, here))
