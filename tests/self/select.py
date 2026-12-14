#!/usr/bin/env python3
"""Say which parts of tests/self a change needs on the 286.

usage: select.py < NAMES

NAMES lists the changed files, one per line, as git names them.  The
output is for the shell:

    PARTS="..."     what tests/self/run.sh must build on the system:
                    stand (/boot and the boot blocks), kernel, or both
    DIRS="..."      the directories of usr/src that tests/self/progs.sh
                    must have the system run make in, in the order of
                    usr/src's Makefile
    CCOM=1          the system must also build its compiler (tests/ccom)
    WHY="..."       the reasons for the above

A file that the build tools are made from, or a header every program
includes, calls for the sample: the compiler built by itself, the
directory the file is built in, the kernel, and one program of each
memory model (sed, csh and make).  A change to the host build
(tools/build), or to what writes the system's /usr/src, calls for
programs built with helper programs that their Makefiles build and
run.  The host build runs its own builds of those helpers, and only
the 286 runs the 286's.  Any other file of usr/src calls for what is
built from it: the deepest directory containing the file that make runs
in when usr/src's Makefile runs (tools/srcmk.py), and each directory
that compiles the file, as the host build did (tests/self/built.py).  A file of the kernel's sources or its
configuration (sys/conf, sys/PC) calls for the kernel, and a file of
/boot's sources calls for /boot.  A file that upstream has but does
not build, which the host build builds but does not install (EXTRA in
tools/build/build.sh), calls for nothing here: the test that installs
that program tests it.
"""
import os
import sys

TOP = os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(TOP, "tools"))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import built  # noqa: E402
import srcmk  # noqa: E402

TOOLS = ("usr/src/lib/ccom/", "usr/src/lib/cpp/", "usr/src/lib/c2/",
         "usr/src/bin/as/", "usr/src/bin/ld/", "usr/src/bin/cc.c",
         "usr/src/bin/make/", "usr/src/bin/sh/", "usr/src/bin/ar/",
         "usr/src/usr.bin/yacc/", "usr/src/usr.bin/lex/",
         "usr/src/usr.bin/ranlib/", "usr/include/", "usr/src/sys/h/")
BUILD = ("tools/srcmk.py", "tools/cc", "tools/ncc", "tests/self/",
         "tools/build/")
SAMPLE = ["bin/sed", "bin/csh", "bin/make"]
UNSEEN = ["bin/awk", "bin/tcsh", "ucb/ex", "games/battlestar", "games/hack"]

# The directories make runs in, and their order in usr/src's Makefile:
# the library directories first, then the rest.
entered = []
srcmk.top(entered)
text = open(os.path.join(srcmk.SRC, "Makefile")).read()
order = []
for macro in ("LIBDIR", "SRCDIR"):
    for line in text.splitlines():
        if line.startswith(macro + "="):
            order += line.split("=", 1)[1].split()


# What the host build builds but does not install
# (tools/build/build.sh).
extra = []
for line in open(os.path.join(TOP, "tools", "build", "build.sh")):
    if line.startswith("EXTRA="):
        extra += [d + "/" for d in line.split("=", 1)[1].split()]

# The directories each source is compiled in.
among = built.sources(built.build(TOP))


def directory(name):
    """The deepest directory containing NAME (a path in usr/src) that
    make runs in, or None."""
    d = os.path.dirname(name)
    while d:
        if d in entered:
            return d
        d = os.path.dirname(d)
    return None


parts, dirs, why = set(), set(), []
ccom = False
for name in sys.stdin.read().split("\n"):
    if not name:
        continue
    rel = name[len("usr/src/"):] if name.startswith("usr/src/") else None
    if name.startswith(TOOLS):
        ccom = True
        parts.add("kernel")
        dirs.update(SAMPLE)
        d = rel and directory(rel)
        if d and "/" in d:
            dirs.add(d)
        why.append(name + ": the tools")
    elif name.startswith(BUILD):
        dirs.update(UNSEEN)
        why.append(name + ": how it is made")
    elif rel and rel.startswith(tuple(extra)):
        why.append(name + ": made and not installed")
    elif name.startswith("usr/src/sys/i286stand/"):
        parts.add("stand")
        why.append(name + ": the boot programs")
    elif name.startswith("usr/src/sys/"):
        parts.add("kernel")
        why.append(name + ": the kernel")
    elif rel and (directory(rel) or rel in among):
        made = among.get(rel, set()) | set([directory(rel)]) - set([None])
        dirs.update(made)
        why.append(name + ": " + " ".join(sorted(made)))
# A directory under another directory being built is built with it.
dirs = [d for d in dirs if not any(d.startswith(o + "/") for o in dirs)]


def place(d):
    first = d.split("/")[0]
    return (order.index(first) if first in order else len(order), d)


print('PARTS="%s"' % " ".join(p for p in ["stand", "kernel"] if p in parts))
print('DIRS="%s"' % " ".join(sorted(dirs, key=place)))
print("CCOM=%s" % ("1" if ccom else ""))
print('WHY="%s"' % "; ".join(why[:12]).replace('"', ""))
