"""Which directories of usr/src must be built again when a header changes,
for tools/build/stage.py.

OUT/headers is what the compilers read (tools/ncc -headers), one line for
each file compiled, with tabs between the names: the directory it was
compiled in, then each file it included.  A line whose second name is *
is for a command that does not say what it read.  Its directory depends on
every header of the system's.

OUT/header-sums has a checksum for each of the system's headers, as they
were when stage.py last ran.
"""
import hashlib
import os


def system(top):
    """The system's headers, as programs find them in usr/include: each
    one's name, and the file in the tree that the name leads to, both from
    TOP.  Only the .h files.  usr/include's links into the kernel's
    directories (i286, i286at, net, ...) also reach the kernel's sources
    there, and no program includes those."""
    found = {}
    for dp, dn, fn in os.walk(os.path.join(top, "usr", "include"),
                              followlinks=True):
        dn.sort()
        for n in sorted(fn):
            p = os.path.join(dp, n)
            if n.endswith(".h") and os.path.isfile(p):
                found[os.path.relpath(p, top)] = os.path.relpath(
                    os.path.realpath(p), os.path.realpath(top))
    return found


def sums(top):
    """{header: checksum}, by the file in the tree"""
    out = {}
    for name in sorted(set(system(top).values())):
        with open(os.path.join(top, name), "rb") as f:
            out[name] = hashlib.sha256(f.read()).hexdigest()
    return out


def read_sums(out):
    """The checksums in OUT/header-sums"""
    try:
        with open(os.path.join(out, "header-sums")) as f:
            return dict(reversed(line.rstrip("\n").split(" ", 1)) for line in f)
    except FileNotFoundError:
        return {}


def write_sums(out, new):
    with open(os.path.join(out, "header-sums.new"), "w") as f:
        f.write("".join("%s %s\n" % (s, n) for n, s in new.items()))
    os.rename(os.path.join(out, "header-sums.new"),
              os.path.join(out, "header-sums"))


def users(top, out):
    """{file: the directories where something that includes it was
    compiled}.  A file is named from TOP, and one of the build's copy of
    usr/src by its name in the tree.  A directory is named from usr/src."""
    top = os.path.realpath(top) + os.sep
    src = os.path.realpath(os.path.join(out, "root", "usr", "src")) + os.sep
    names = {"*": "*"}

    def tree(name):
        if name not in names:
            p = os.path.realpath(name)
            names[name] = "usr/src/" + p[len(src):] if p.startswith(src) else \
                p[len(top):] if p.startswith(top) else None
        return names[name]

    found = {}
    try:
        f = open(os.path.join(out, "headers"), errors="surrogateescape")
    except FileNotFoundError:
        return found
    with f:
        for line in set(f):
            where, *read = line.rstrip("\n").split("\t")
            where = tree(where)
            if where is None or not where.startswith("usr/src/"):
                continue        # built in OUT/dest, which is always new
            for name in read:
                name = tree(name)
                if name:
                    found.setdefault(name, set()).add(where[len("usr/src/"):])
    return found
