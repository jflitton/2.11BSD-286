#!/usr/bin/env python3
"""For tests/self: what the Makefiles of usr/src made and installed in
the system build (tools/build/build.sh).  This finds which directory's
Makefile installed each file of the root, and which directories each
source file is compiled in.

OUT is the build directory, obj/nbuild or obj/build.  OUT/meta has a
line for each file installed.  The last word of the line is the
directory of usr/src whose Makefile installed the file, or - for files
that etc's distribution target or the build itself put there
(install.py).  OUT/sources has a line for each C file compiled: the
directory it was compiled in, the file (named from usr/src), and how
it was compiled (cc.py).
"""
import os
import stat


def build(top):
    """The build directory of the root that is booted
    (tests/harness/system.sh).  It is the build made by the system's
    own tools, unless TOOLS_PROGRAMS or TOOLS chooses the cross
    compiler."""
    tools = os.environ.get("TOOLS_PROGRAMS") or \
        os.environ.get("TOOLS") or "native"
    return os.path.join(top, "obj", "nbuild" if tools == "native" else
                        "build")


def installed(out):
    """Map each file in the root, OUT/dest, that a Makefile installed to
    the usr/src directory of that Makefile.  The name is the file's name
    when the build is done, which may differ from the name it was
    installed under: a Makefile may move it (bin's strip, me's tmac.e)
    or link it.  Either way the file keeps its inode, and OUT/meta
    records the inode."""
    whose = {}
    for line in open(os.path.join(out, "meta")):
        w = line.split()
        if len(w) == 6 and w[5] != "-":
            whose[int(w[4])] = w[5]
    made = {}
    dest = os.path.join(out, "dest")
    for d, _, files in os.walk(dest):
        for f in files:
            p = os.path.join(d, f)
            st = os.lstat(p)
            if stat.S_ISREG(st.st_mode) and st.st_ino in whose:
                made["/" + os.path.relpath(p, dest)] = whose[st.st_ino]
    return made


def sources(out):
    """Map each C file compiled, named from usr/src, to the directories
    it was compiled in."""
    among = {}
    for line in open(os.path.join(out, "sources")):
        d, f = line.split()[:2]
        among.setdefault(os.path.normpath(f), set()).add(d)
    return among


def kept(p, names):
    """Whether P is the old copy a Makefile keeps of one of NAMES when
    it installs a new one over it: NAME.old, as tcsh's and init's
    Makefiles do, or oNAME, as the compiler's do (lib/ccom, lib/c2)."""
    d, b = os.path.split(p)
    return p.endswith(".old") and p[:-4] in names or \
        b.startswith("o") and os.path.join(d, b[1:]) in names


def within(directory, dirs):
    """Whether DIRECTORY is one of DIRS or under one."""
    return any(directory == d or directory.startswith(d + "/") for d in dirs)


class Names(set):
    """The names a file lists: the first word of each line, with #
    starting a comment.  A name that ends with * stands for every name
    that begins with the rest of it."""
    def __init__(self, path):
        set.__init__(self)
        for line in open(path):
            line = line.split("#")[0].split()
            if line:
                self.add(line[0])

    def __contains__(self, p):
        return set.__contains__(self, p) or any(
            n.endswith("*") and p.startswith(n[:-1]) for n in self)
