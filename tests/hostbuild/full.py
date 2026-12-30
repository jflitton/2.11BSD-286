#!/usr/bin/env python3
"""Check that building again after a header has changed makes the same
system as building everything, for tests/hostbuild/run.sh.

usage: full.py DIR

DIR gets a copy of the tree, without obj.  The copy is built three times:
  1. from scratch, with SERVER=no
  2. after a change to a few headers, on top of the first build
  3. from scratch again, with the headers as changed
The second and third must have the same files in the root, with the same
modes and owners.  Only the files of what includes the headers were built
in the second.  Everything else in it is from the first, so this also
checks that a build makes the same files with the server and without it.

The change to each header is a variable, so everything that includes the
header differs.  The kernel and the boot programs are built once, before
all three, because usr/src's build only installs them.  TOOLS and JOBS are
passed on to the build.
"""
import filecmp
import os
import re
import shutil
import subprocess
import sys
import time

TOP = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
work = os.path.abspath(sys.argv[1])
tree = work + "/tree"
cross = os.environ.get("TOOLS") == "cross"
OUT = "obj/build" if cross else "obj/nbuild"

# A few programs have the time of their last commit in them.  The copy has
# no commits, so all three builds are given this one.
NOW = str(int(time.time()))

# Two of the system's headers, and two of a program's that other programs
# include as well: getty's, which login and telnetd use, and ar's, which
# make, nm and ranlib use.  And a program that is changed by each.
HEADERS = {"usr/include/utmp.h": "bin/who",
           "usr/src/sys/h/reboot.h": "sbin/reboot",
           "usr/src/libexec/getty/gettytab.h": "bin/login",
           "usr/src/bin/ar/archive.h": "bin/nm"}


def build(n, what, how="exec make -C usr/src root", **env):
    start = time.time()
    log = "%s/build%d.log" % (work, n)
    env = dict(os.environ, TOOLS="cross" if cross else "native",
               SOURCE_DATE_EPOCH=NOW, **env)
    with open(log, "w") as f:
        r = subprocess.call(["sh", "-c", ". tools/env.sh && " + how],
                            cwd=tree, env=env, stdout=f, stderr=f)
    print("%s build %d, %s: %d seconds" % (
        "BAD" if r else "ok ", n, what, time.time() - start), flush=True)
    if r:
        sys.exit("full.py: see %s" % log)


def files(root):
    """{name: path} of what is in the root"""
    found = {}
    for dp, dn, fn in os.walk(root):
        for n in dn + fn:
            p = os.path.join(dp, n)
            found[os.path.relpath(p, root)] = p
    return found


def same(name, a, b):
    """Whether the files A and B, called NAME in the root, are the same.
    pkg's record of itself says when it was installed."""
    if name != "var/db/pkg/installed/pkg":
        return filecmp.cmp(a, b, False)
    with open(a) as f, open(b) as g:
        return [x for x in f if not x.startswith("installed ")] == \
            [x for x in g if not x.startswith("installed ")]


def differ(a, b):
    """The names of the files that differ between the builds A and B"""
    p, q = files(a + "/dest"), files(b + "/dest")
    out = sorted(set(p) ^ set(q))
    for n in sorted(set(p) & set(q)):
        s, t = os.lstat(p[n]), os.lstat(q[n])
        if s.st_mode != t.st_mode or (
                os.readlink(p[n]) != os.readlink(q[n])
                if os.path.islink(p[n]) else
                os.path.isfile(p[n]) and not same(n, p[n], q[n])):
            out.append(n)
    return out


def proto(out):
    """root.proto, which has each file's owner and mode"""
    with open(out + "/root.proto") as f:
        return sorted(f)


shutil.rmtree(work, ignore_errors=True)
os.makedirs(tree)
names = subprocess.check_output(
    ["git", "-C", TOP, "ls-files", "-z", "--cached", "--others",
     "--exclude-standard"]).split(b"\0")
for n in filter(None, map(os.fsdecode, names)):
    if os.path.lexists(os.path.join(TOP, n)) and n != "toolchain":
        os.makedirs(os.path.dirname(os.path.join(tree, n)), exist_ok=True)
        shutil.copy2(os.path.join(TOP, n), os.path.join(tree, n),
                     follow_symlinks=False)
if os.path.isdir(TOP + "/toolchain"):
    os.symlink(os.path.realpath(TOP + "/toolchain"), tree + "/toolchain")

build(0, "the kernel and the boot programs",
      "make -C usr/src/sys/PC && make -C usr/src/sys/i286stand")
build(1, "from scratch without the server", SERVER="no")
first = work + "/first"
shutil.copytree(os.path.join(tree, OUT, "dest"), first + "/dest",
                symlinks=True)
for i, h in enumerate(HEADERS):
    p = os.path.realpath(os.path.join(tree, h))
    with open(p, "a") as f:
        f.write("#ifndef FULL%d\n#define FULL%d\n"
                "static int full%d = 12345;\n#endif\n" % (i, i, i))
build(2, "after a change to %d headers" % len(HEADERS))
with open(os.path.join(tree, OUT, "partial")) as f:
    print("ok  the system's headers that changed: " + f.read().strip()
          .replace("\n", ", "))
second = work + "/second"
os.rename(os.path.join(tree, OUT), second)
os.rename(tree + "/obj", work + "/obj")
os.mkdir(tree + "/obj")
for n in ("PC", "stand") if cross else ("nPC", "nstand"):
    os.rename(work + "/obj/" + n, tree + "/obj/" + n)
build(3, "from scratch with the server")

bad = 0
changed = differ(first, second)
for h, program in HEADERS.items():
    ok = program in changed
    bad += not ok
    print("%s %s was built again after %s changed" % (
        "ok " if ok else "BAD", program, h))
wrong = differ(second, os.path.join(tree, OUT))
if proto(second) != proto(os.path.join(tree, OUT)):
    wrong.append("root.proto")
print("%s builds 2 and 3 have the same %d files%s" % (
    "BAD" if wrong else "ok ", len(files(second + "/dest")),
    ", but for: " + " ".join(wrong) if wrong else ""))
print("    the change to the headers changed %d files" % len(changed))
sys.exit(1 if bad or wrong else 0)
