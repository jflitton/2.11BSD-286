#!/usr/bin/env python3
"""The system's nroff, on the build host, for tools/build/build.sh.

usage: nroff.py TOP OUT [FLAG...] [FILE...]

The tree's nroff as it is compiled for the host, TOP/obj/host/nroff,
which looks for its macros and tables in tmac/ and term/ beside the
nroff program, and so is run in that directory.  What nroff reads, the
FILEs or, with none, the standard input, has each `.so NAME` put in its
place first, as the system's nroff reads NAME: from the directory
nroff.py is run in, and
/usr/include from the tree's, which is the system's.  A line in
OUT/headers says which files those were (headers.py), so that the page is
formatted again when a header that it shows changes.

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
top, out = sys.argv[1:3]
flags = [a for a in sys.argv[3:] if a.startswith("-")]
files = [a for a in sys.argv[3:] if not a.startswith("-")]
read = []


def source(data):
    """DATA with each `.so NAME` replaced by NAME."""
    lines = []
    for line in data.splitlines(True):
        m = SO.match(line)
        if not m:
            lines.append(line)
            continue
        name = m.group(1).decode()
        if name.startswith("/usr/include/"):
            name = os.path.join(top, "usr", "include",
                                name[len("/usr/include/"):])
        read.append(os.path.abspath(name))
        with open(name, "rb") as f:
            lines.append(source(f.read()))
    return b"".join(lines)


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
data = source(data)
if read:
    with open(os.path.join(out, "headers"), "ab", 0) as f:
        f.write(os.fsencode("\t".join([os.getcwd()] + read) + "\n"))
env = dict(os.environ)
t = (files and when(files)) or when(["."])
if t:
    env["SOURCE_DATE_EPOCH"] = t
    env["TZ"] = "UTC"
sys.stdout.flush()
sys.exit(subprocess.run(["./nroff"] + flags, input=data, env=env,
                        cwd=os.path.join(top, "obj", "host")).returncode)
