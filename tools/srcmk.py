#!/usr/bin/env python3
"""Write what the system needs to build itself: its /usr/src.

usage: srcmk.py OUT

OUT/proto, for mkfs.py, describes the file system that becomes /usr/src on
the system: the sources, in the same directories as in this repository.
The system builds the sources in /usr/src with the Makefiles of their own
directories, as given.  The libraries, the programs, the data files and
the manual come from upstream's Makefiles: those of the directories
usr/src's own Makefile names (LIBDIR and SRCDIR), which `make build`
builds, and of the directories those Makefiles name in turn.  The kernel
comes from the Makefile config writes in sys/PC (sys/conf/config), and
/boot and the boot blocks from sys/i286stand's Makefile.  The directories
a Makefile puts each model's objects in, m and l, and the profiled ones
in, profiled, as upstream's did, are there and empty.

What make builds in /usr/src is left where make runs, as upstream's
Makefiles leave it.  Each file must match, to the byte, what is built
from the same sources on the host (tests/self).
"""
import os
import re
import subprocess
import sys

TOP = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(TOP, "usr", "src")

# What the system gets of usr/src besides what usr/src's Makefile
# builds: each directory with the files in it, but not its
# subdirectories.
DIRS = ["sys/h", "sys/i286", "sys/i286at", "sys/sys", "sys/net",
        "sys/netinet", "sys/i286if", "sys/conf", "sys/PC", "sys/i286stand"]
# Directories of which the system gets only the headers: the kernel's
# sources name some of the PDP-11's headers.
HEADERS = ["sys/pdp", "sys/pdpif", "sys/pdpuba"]
# Symbolic links among them that name other directories.
LINKS = ["sys/machine"]


# The directories usr/src's Makefile builds are found by walking from
# those it names, except for the C library's, which is given whole.  The
# C library's Makefiles name their directories by macros, and the 286's
# Makefiles name the PDP-11's C sources (lib/libc/i286/gen).
WHOLE = ["lib/libc"]
# Patterns for a Makefile that puts the medium model's objects in m
# and the large's in l (as upstream's put the profiled ones in
# profiled, which its directory has), and for one that puts the
# profiled ones in profiled, as the C library's Makefiles do.
MODELS = re.compile(r"^\t.*(?:\bcd [ml];|[\s(][ml]/)", re.M)
PROFILED = re.compile(r"^\t.*(?:\bcd profiled;|[\s(]profiled/)", re.M)


def models(d):
    """The directories D's Makefile puts each model's objects in, and
    the profiled ones."""
    p = makefile(d)
    if not p:
        return []
    t = open(p, encoding="latin-1").read()
    return ([d + "/profiled"] if PROFILED.search(t) else []) + \
        ([d + "/m", d + "/l"] if MODELS.search(t) else [])


def makefile(d):
    """D's Makefile (or makefile, which make reads first), or None."""
    for m in ("makefile", "Makefile"):
        p = os.path.join(SRC, d, m)
        if os.path.isfile(p):
            return p
    return None


def text(d):
    """D's Makefile, with continued lines joined."""
    return open(makefile(d), encoding="latin-1").read().replace("\\\n", " ")


def entered(t):
    """The names of the directories that the Makefile T (from text())
    enters in a rule of its own to run make there, as identd's does in
    @(cd src ; make ...)."""
    return set(re.findall(r"^\t@?\(?\s*cd ([\w.+-]+)\s*[;&].*\bmake\b",
                          t, re.M))


def expand(t, words, depth=0):
    """WORDS with each word that is a macro of the Makefile T (from
    text()), such as ${PORT} in local's SUBDIR, replaced by the words of
    its value, in turn expanded."""
    macros = {m.group(1): m.group(2).split()
              for m in re.finditer(r"^(\w+)\s*=(.*)$", t, re.M)}
    out = []
    for w in words:
        m = re.fullmatch(r"\$[({](\w+)[)}]", w)
        if m and depth < 8:
            out += expand(t, macros.get(m.group(1), []), depth + 1)
        else:
            out.append(w)
    return out


def named(t):
    """The names of the directories that the Makefile T (from text())
    enters by a rule's target, cd $@, where the targets come from a
    macro of their own instead of SUBDIR, as ucb/pascal's ${ALL} does."""
    names = set()
    for m in re.finditer(r"^([^\t#:=\n]+):[^\n]*\n\t@?\(?\s*cd \$@\s*[;&]",
                         t, re.M):
        names.update(expand(t, m.group(1).split()))
    return names


def subdirs(d):
    """The names of the directories D's Makefile runs make in, and the
    text of the Makefile.  The directories are those it names in SUBDIR,
    or in DIRS as man's does, or in LIBDIR and SRCDIR as usr/src's does,
    and those it enters by name or by a rule's target.  Rule targets do
    not count for a directory given whole, whose own Makefile builds
    what is below it."""
    t = text(d)
    names = set()
    for m in re.finditer(r"^(?:SUBDIRS?|DIRS|LIBDIR|SRCDIR)\s*=(.*)$", t,
                         re.M):
        names.update(expand(t, m.group(1).split()))
    if d not in WHOLE:
        names |= named(t)
    return names | entered(t), t


def above(d, text):
    """Return the directories outside D that D's Makefile, TEXT, reaches
    through ../ paths, after expanding its macros.  For example rn's
    $(NNTPSRC)/common/clientlib.c, where NNTPSRC is ../nntp, and
    inews's ../common/clientlib.c."""
    text = re.sub(r"#.*", "", text)
    macros = {m.group(1): m.group(2).strip()
              for m in re.finditer(r"^(\w+)\s*=(.*)$", text, re.M)}
    for _ in range(4):
        text = re.sub(r"\$[({](\w+)[)}]",
                      lambda m: macros.get(m.group(1), m.group(0)), text)
    out = set()
    for m in re.finditer(r"(?<![\w.+/-])((?:\.\./)+[\w.+-]+(?:/[\w.+-]+)*)",
                         text):
        p = os.path.normpath(os.path.join(d, m.group(1)))
        if not os.path.isdir(os.path.join(SRC, p)):
            p = os.path.dirname(p)
        if p and not p.startswith("..") and \
                os.path.isdir(os.path.join(SRC, p)):
            out.add(p)
    return sorted(out)


def walked(d, entered=None):
    """Return the directories make runs in when run in D: D itself,
    then, recursively, each directory its Makefile runs make in, each
    added to ENTERED.  Also return the directories the build reads
    without running make in them: subdirectories with no Makefile of
    their own; a directory whose files the Makefile names, even if it
    has its own Makefile for the build host (bin/as/i286); and
    directories outside D reached through ../ (above).  A directory
    make runs in may be more than one level down, as new's nntp/inews
    is."""
    out = [d]
    if entered is not None:
        entered.append(d)
    names, text = subdirs(d)
    for name in sorted(os.listdir(os.path.join(SRC, d))):
        sub = d + "/" + name
        if not os.path.isdir(os.path.join(SRC, sub)):
            continue
        if makefile(sub):
            if name in names:
                out += walked(sub, entered)
            elif re.search(r"(?<![\w.+/-])%s/" % re.escape(name), text):
                out.append(sub)
        else:
            out += [os.path.relpath(dp, SRC)
                    for dp, _, _ in os.walk(os.path.join(SRC, sub))]
    for name in sorted(names):
        if "/" in name and makefile(d + "/" + name):
            out += walked(d + "/" + name, entered)
    out += above(d, text)
    return out


def top(entered=None):
    """The directories make runs in when usr/src's Makefile runs it in
    each directory it names, the directories given whole, and the
    directories whose files those Makefiles name (walked)."""
    out = []
    names, text = subdirs(".")
    for d in sorted(names):
        out += walked(d, entered)
    for d in WHOLE:
        out += [os.path.relpath(dp, SRC)
                for dp, _, _ in os.walk(os.path.join(SRC, d))]
    return out


def ignored():
    """The set of files in usr/src that git ignores (.gitignore), which
    are not sources: config, for one, leaves the last Makefile in sys/PC
    as Makefile.old.  The set is empty if the sources are not a git
    checkout."""
    r = subprocess.run(["git", "-C", SRC, "ls-files", "-z", "--others",
                        "--ignored", "--exclude-standard"],
                       capture_output=True)
    return set(os.fsdecode(r.stdout).split("\0")) if r.returncode == 0 \
        else set()


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    out = sys.argv[1]
    skip = ignored()
    dirs = set(DIRS) | set(top())
    empty = []
    for d in sorted(dirs):
        empty += models(d)
    proto = []
    seen = set()

    def directory(d):
        if d and d not in seen:
            directory(os.path.dirname(d))
            seen.add(d)
            proto.append("d /%s 755" % d)

    for d in sorted(dirs):
        directory(d)
        for name in sorted(os.listdir(os.path.join(SRC, d))):
            rel = d + "/" + name
            p = os.path.join(SRC, rel)
            # A symbolic link is given the contents of the file it
            # names, which may be somewhere the system has nothing.  The
            # files git ignores are not copied, nor are the cross
            # compiler's messages about a file (.err), left next to it,
            # even if this is not a git checkout.  A file that is run,
            # such as a script a Makefile uses, must be executable on
            # the system too.
            if os.path.isfile(p) and rel not in skip and \
                    not name.endswith(".err"):
                proto.append("f /%s %s %s" % (
                    rel, "755" if os.access(p, os.X_OK) else "644", p))
    for d in HEADERS:
        directory(d)
        for name in sorted(os.listdir(os.path.join(SRC, d))):
            if name.endswith(".h") and d + "/" + name not in skip:
                proto.append("f /%s/%s 644 %s" % (
                    d, name, os.path.join(SRC, d, name)))
    for d in empty:
        directory(d)
    for l in LINKS:
        directory(os.path.dirname(l))
        proto.append("l /%s %s" % (l, os.readlink(os.path.join(SRC, l))))
    # usr/src's own Makefile, which `make build` uses.
    proto.append("f /Makefile 644 %s" % os.path.join(SRC, "Makefile"))
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "proto"), "w") as f:
        f.write("\n".join(proto) + "\n")


if __name__ == "__main__":
    main()
