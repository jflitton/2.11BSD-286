#!/usr/bin/env python3
"""The system's nroff, on the build host, for tools/build/build.sh.

usage: nroff.py TOP [FLAG...] [FILE...]

The tree's nroff as it is compiled for the host, TOP/obj/host/nroff,
which looks for its macros and tables in tmac/ and term/ beside the
nroff program, and so is run in that directory.  What nroff reads, the
FILEs or, with none, the standard input, has each `.so NAME` put in its
place first, as the system's nroff reads NAME: from the directory
nroff.py is run in, and
/usr/include from the tree's, which is the system's.

A page's footer says Printed and the date.  nroff is linked with
when.c, and here SOURCE_DATE_EPOCH is when the FILEs last changed in
git, or with none, the directory nroff.py is run in, and TZ is UTC.
A file in the build's copy of usr/src is dated by the tree's.
So a page is the same file until its source changes, and the system's
packages do not change when nothing in them has.  Outside git the date
is today's.
"""
import os
import re
import subprocess
import sys

SO = re.compile(rb"\.so[ \t]+(\S+)")
top = sys.argv[1]
flags = [a for a in sys.argv[2:] if a.startswith("-")]
files = [a for a in sys.argv[2:] if not a.startswith("-")]


def source(data):
    """DATA with each `.so NAME` replaced by NAME."""
    out = []
    for line in data.splitlines(True):
        m = SO.match(line)
        if not m:
            out.append(line)
            continue
        name = m.group(1).decode()
        if name.startswith("/usr/include/"):
            name = os.path.join(top, "usr", "include",
                                name[len("/usr/include/"):])
        with open(name, "rb") as f:
            out.append(source(f.read()))
    return b"".join(out)


STAGED = re.compile(re.escape(os.path.join(os.path.abspath(top), "obj")) +
                    r"/[^/]+/root/(usr/src(/.*)?)$")


def tree(path):
    """PATH in the tree: the Makefiles run in a copy of usr/src
    (stage.py), which git does not know"""
    path = os.path.abspath(path)
    m = STAGED.match(path)
    return os.path.join(top, m.group(1)) if m else path


def when(paths):
    """When PATHS last changed in git, as SOURCE_DATE_EPOCH, or None"""
    git = subprocess.run(["git", "-C", top, "log", "-1", "--format=%ct", "--"]
                         + [tree(p) for p in paths],
                         capture_output=True, text=True)
    t = git.stdout.strip()
    return t if git.returncode == 0 and t else None


if files:
    data = b""
    for name in files:
        with open(name, "rb") as f:
            data += f.read()
else:
    data = sys.stdin.buffer.read()
env = dict(os.environ)
t = (files and when(files)) or when(["."])
if t:
    env["SOURCE_DATE_EPOCH"] = t
    env["TZ"] = "UTC"
sys.stdout.flush()
sys.exit(subprocess.run(["./nroff"] + flags, input=source(data), env=env,
                        cwd=os.path.join(top, "obj", "host")).returncode)
