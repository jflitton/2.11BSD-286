#!/usr/bin/env python3
"""Make the base diskettes, which install the system on a machine with no
network card.

usage: pkg-diskettes.py VERSION BOOTBLOCK KEYFILE OUTDIR PACKAGE...

The install diskette starts the machine, and its install asks for the base
diskettes one at a time (usr/src/sys/i286stand/install.sh).  They hold the
system's packages, every base- one among the PACKAGEs.  They also hold pkg,
which the system needs to install anything later; mtools, which reads the
MS-DOS diskettes that a machine without a network gets more software on; and
text, which has nroff.  The last diskette holds the C compiler: cc, and the
include and clibs that it needs.  It holds nothing else, so install does not
ask for it when the compiler is not wanted.  Each of those packages must be
among the PACKAGEs once.  Others are left out.

OUTDIR gets each diskette twice, as baseN-1.44.img and as baseN-1.2.img.
The packages are divided so that they fit on 1.2 MB diskettes, and diskette N
holds the same ones in both sizes.

A diskette is a 2.11BSD file system, as tools/mkfs.py makes them:

    /All/NAME-VERSION.pkg       its packages
    /index, /index.sig          the list of all the diskettes' packages,
                                signed with KEYFILE (tools/pkg-repo.py)

The files of all the diskettes, copied to one directory, are therefore a
repository that pkg can install from.

A file system's first 1K belongs to no file.  Its first sector gets
BOOTBLOCK, flboot.bin, so that a machine started from the diskette by mistake
says that it can't be started from.  Its second sector is one line of text,
which install reads before it mounts the diskette, as the kernel would mount
any diskette, whatever is on it.  SYSTEM is how many of the diskettes there
are without the compiler's:

    2.11BSD-286 VERSION base diskette N of COUNT, SYSTEM without the compiler
"""
import contextlib
import importlib.util
import io
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

TOOLS = os.path.dirname(os.path.abspath(__file__))
SIZES = (("1.2", 1228800), ("1.44", 1474560))
WITH = ("pkg", "mtools", "text")         # beside the base- packages
COMPILER = ("cc", "include", "clibs")   # on a diskette of their own, the last
BSIZE = 1024
INODES = 32                     # on each diskette: 16 to a block
LABEL = "2.11BSD-286 %s base diskette %d of %d, %d without the compiler\n"


def die(msg):
    sys.exit("pkg-diskettes: " + msg)


def load(name, file):
    spec = importlib.util.spec_from_file_location(name, os.path.join(TOOLS, file))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


pkg_repo = load("pkg_repo", "pkg-repo.py")


def blocks(size):
    """The most blocks a file of SIZE bytes takes: its own, and those that
    hold their addresses, 256 to a block."""
    n = (size + BSIZE - 1) // BSIZE
    return n + n // 256 + 2


def choose(paths):
    """The packages that go on the diskettes: {name: path}."""
    chosen = {}
    for path in paths:
        name = pkg_repo.package_meta(path)["name"]
        if not name.startswith("base-") and name not in WITH + COMPILER:
            continue
        if name in chosen:
            die("two packages of %s: %s and %s" % (name, chosen[name], path))
        chosen[name] = path
    missing = [n for n in WITH + COMPILER if n not in chosen]
    if missing or len(chosen) == len(WITH + COMPILER):
        die("no package of " + " or ".join(missing or ["the system's"]))
    return chosen


def divide(chosen, names, room):
    """The packages NAMES of CHOSEN in groups that each fit in ROOM blocks:
    each package, the largest first, goes in the first group that it fits
    in."""
    groups = []
    need = {n: blocks(os.path.getsize(chosen[n])) for n in names}
    for name in sorted(names, key=lambda n: (-need[n], n)):
        if need[name] > room:
            die("%s does not fit on a 1.2 MB diskette" % name)
        for g in groups:
            if sum(need[n] for n in g) + need[name] <= room:
                g.append(name)
                break
        else:
            groups.append([name])
    return [sorted(g) for g in groups]


def tool(*args):
    r = subprocess.run([sys.executable, "-I", os.path.join(TOOLS, args[0])]
                       + list(args[1:]), capture_output=True, text=True)
    if r.returncode:
        die("%s failed: %s%s" % (args[0], r.stdout, r.stderr))


def make(version, boot, keyfile, outdir, paths):
    """Make the diskettes.  Returns their names in OUTDIR, the 1.2 MB ones
    first."""
    if not re.match(r"[A-Za-z0-9][A-Za-z0-9._+~-]*$", version):
        die("%s: not a version" % version)
    boot = open(boot, "rb").read()
    if len(boot) != 512 or boot[510:] != b"\x55\xaa":
        die("BOOTBLOCK is not a boot block")
    chosen = choose(paths)
    os.makedirs(outdir, exist_ok=True)
    for f in os.listdir(outdir):        # there may have been more last time
        if re.match(r"base\d+-1\.(2|44)\.img$", f):
            os.remove(os.path.join(outdir, f))
    work = tempfile.mkdtemp(prefix="pkg-diskettes.")
    try:
        lines = [pkg_repo.entry(p, "All/" + os.path.basename(p))
                 for n, p in sorted(chosen.items())]
        with contextlib.redirect_stdout(io.StringIO()):     # it names WORK
            pkg_repo.write(work, lines, keyfile, int(time.time()))
        lists = [os.path.join(work, f) for f in ("index", "index.sig")]
        # What every diskette has: the first 1K, the super block, the
        # inodes, the two directories and the list.
        room = (min(size for name, size in SIZES) // BSIZE - 2 - INODES // 16 - 2
                - sum(blocks(os.path.getsize(f)) for f in lists))
        system = divide(chosen, [n for n in chosen if n not in COMPILER], room)
        groups = system + divide(chosen, COMPILER, room)
        if len(groups) != len(system) + 1:
            die("%s do not fit on one 1.2 MB diskette" % ", ".join(COMPILER))
        made = []
        for name, size in SIZES:
            for i, group in enumerate(groups):
                proto = os.path.join(work, "proto")
                with open(proto, "w") as f:
                    for path in lists:
                        f.write("f /%s 644 %s\n" % (os.path.basename(path), path))
                    f.write("d /All 755\n")
                    for path in (os.path.abspath(chosen[n]) for n in group):
                        f.write("f /All/%s 644 %s\n" % (os.path.basename(path), path))
                image = os.path.join(outdir, "base%d-%s.img" % (i + 1, name))
                tool("mkfs.py", "-s", str(size // BSIZE), "-i", str(INODES),
                     proto, image)
                label = LABEL % (version, i + 1, len(groups), len(system))
                with open(image, "r+b") as f:
                    f.write(boot + label.encode("ascii"))
                tool("fsck.py", image)
                made.append(os.path.basename(image))
        for i, group in enumerate(groups):
            print("base diskette %d of %d: %s" % (i + 1, len(groups), " ".join(group)))
        return made
    finally:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    if len(sys.argv) < 6:
        sys.exit("usage: " + __doc__.split("usage: ", 1)[1].split("\n", 1)[0])
    make(sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5:])
