#!/usr/bin/env python3
"""The system's cc, for building the system on the host
(tools/build/build.sh).

usage: cc.py TOP OUT MODE LIBROOT [cc's arguments]

Without -c, -E or -S, cc.py compiles and links as the system's cc does.
It links with the start-up code and the libraries in the root LIBROOT,
where the system's cc and ld would find them (tools/cc -sysroot).  With
-c, -E or -S it runs only the compiler.  Each file is passed to the
compiler under the name the Makefile uses, as on the system.  -i, -n
and -z are PDP-11 options.  They are ignored here, as the system's ld
ignores them.

MODE says which compiler to use:

    native  the system's own, compiled for the host (tools/cc
            -ccom, and tools/ncc for one file at a time).  It links
            with the libraries of the root being built, OUT/dest, which
            is LIBROOT.
    cross   the cross compiler (tools/cc).  It links with the libraries
            in LIBROOT.  Those are the cross compiler's own, which the
            same Makefiles built with it (MODE xlib).  But in the
            directories native.py lists, whose objects are the system's
            own, it works as for native, with OUT/dest's libraries.
    xlib    the cross compiler, for building those libraries, with
            LIBROOT's libraries

The cross compiler is given the names that the system's preprocessor
predefines: unix, BSD2_11 and __BSD2_11__ (lib/cpp/cpp.c).  Programs
test these to learn which system they are on.  A library that a
Makefile names by its path on the system, which make finds in OUT/dest,
is taken from LIBROOT.  xstr's x.c is a special case.  A Makefile
compiles it once for each of its files and renames the object each
time.  Here x.c is compiled under a unique name instead.  The reason:
the cross compiler names a medium or large model program's code segment
after the source file, and its linker puts everything with the same
name in one segment.

-p compiles a file to count its calls for profiling.  Only the system's
compiler has it.  The cross compiler has no such option, so -p is not
passed to it, and it compiles without profiling.  (In MODE xlib, the C
library's Makefiles build a profiling library that nothing links with.)

Each C file is recorded in OUT/sources, one line per file.  The line
gives the directory of usr/src it is compiled in, the file named from
usr/src (tests/self/parts.py), the model (s, m or l), and the -D, -U
and -I flags it is compiled with.  An -I directory is given by its full
path (tools/layouts.py).  Each word is quoted as the shell would quote
it.

OUT/headers records the files that each C file includes (tools/ncc
-headers), one line per C file, with tabs between the names: the
directory it is compiled in, then the files.  When a header changes,
stage.py finds there what must be compiled again.
"""
import hashlib
import os
import re
import shlex
import shutil
import sys
import tempfile

top, out, mode, libroot = sys.argv[1:5]
args = sys.argv[5:]
root = out + "/root"
dest = out + "/dest"
src = root + "/usr/src"
here = os.path.relpath(os.getcwd(), src)
sys.path.insert(0, os.path.join(top, "tools/build"))
from native import native  # noqa: E402
import script               # noqa: E402
cross = mode == "xlib" or mode == "cross" and not native(here)
if mode == "cross" and not cross:
    libroot = dest
what = None
o = None
files = []
rest = []
i = 0
while i < len(args):
    a = args[i]
    if a in ("-c", "-E", "-S"):
        what = a
    elif a == "-o":
        i += 1
        o = args[i]
    elif a in ("-i", "-n", "-z", "-w", "-g"):
        pass
    elif a.endswith(".c") and not a.startswith("-"):
        files.append(a)
    else:
        rest.append(a)
    i += 1


def lib(a):
    """A library that the Makefile names by its path on the system
    becomes the same library in LIBROOT."""
    for p in ("/usr/lib/", "/lib/"):
        if a.startswith(p):
            return libroot + a
    if cross and a.startswith(dest + "/") and a.endswith(".a"):
        return libroot + a[len(dest):]
    return a


def found(a):
    """An object that is not in the current directory is looked for in
    the directories of the Makefile's VPATH, and named by the path it is
    found at.  The system's make does the same: it gives a command the
    name it found the file by."""
    if not a.endswith(".o") or "/" in a or os.path.exists(a):
        return a
    try:
        text = open("Makefile").read()
    except OSError:
        return a
    m = re.search(r"^VPATH\s*=\s*(\S+)", text, re.M)
    for d in m.group(1).split(":") if m else []:
        d = d.replace("/usr/src", root + "/usr/src", 1) \
            if d.startswith("/usr/src") else d
        if os.path.exists(os.path.join(d, a)):
            return os.path.join(d, a)
    return a


if not here.startswith("..") and files:
    model = "s"
    given = []
    for a in rest:
        if a in ("-ms", "-mm", "-ml"):
            model = a[2]
        elif a[:2] == "-I" and len(a) > 2:
            given.append("-I" + os.path.abspath(a[2:]))
        elif a[:2] in ("-D", "-U"):
            given.append(a)
    with open(out + "/sources", "a") as f:
        for c in files:
            p = os.path.relpath(os.path.abspath(c), src)
            if not p.startswith(".."):
                f.write(" ".join([here, p, model] +
                                 [shlex.quote(a) for a in given]) + "\n")
headers = ["-headers", out + "/headers"]
cc = (["-Dunix=1", "-DBSD2_11=1", "-D__BSD2_11__=1"]
      if cross else ["-ccom"]) + headers
if what is None:
    # Link each object only once, as the system's cc does (nodup).  Skip
    # an object named twice, and an object that a C file on the same
    # command line compiles to: pi's Makefile names both Version.o and
    # Version.c.
    seen = set(os.path.splitext(os.path.basename(f))[0] + ".o" for f in files)
    once = []
    for a in rest:
        if a.endswith(".o") and not a.startswith("-"):
            if a in seen:
                continue
            seen.add(a)
        once.append(a)
    cmd = cc + ["-sysroot", libroot] + [found(lib(a)) for a in once] + files
    if o:
        cmd += ["-o", o]
    sys.exit(script.call(top + "/tools/cc", cmd))
flags = [a for a in rest if a[:2] in ("-D", "-U", "-I", "-O", "-m", "-n")
         or a == "-p" and not cross]
if cross:
    if what == "-S":
        sys.exit("cc: -S is not the cross compiler's")
    for f in files + [a for a in rest if a.endswith(".s")]:
        tmp = None
        if what == "-c" and os.path.basename(f) == "x.c":
            tmp = tempfile.mkdtemp(prefix="cc.")
            data = open(f, "rb").read()
            g = os.path.join(tmp, "x%s.c" % hashlib.sha256(data).hexdigest()[:8])
            shutil.copyfile(f, g)
            o = o or "x.o"
            f = g
        cmd = cc + [what] + flags + [f]
        if what == "-c" and o:
            cmd += ["-o", o]
        if what == "-E" and o:
            with open(o, "wb") as w:
                r = script.call(top + "/tools/cc", cmd, stdout=w)
        else:
            r = script.call(top + "/tools/cc", cmd)
        if tmp:
            shutil.rmtree(tmp)
        if r:
            sys.exit(r)
    sys.exit(0)
for f in files:
    cmd = headers + flags
    if what != "-c":
        cmd.append(what)
    if o:
        cmd += ["-o", o]
    elif what == "-E":
        cmd += ["-o", "/dev/stdout"]
    r = script.call(top + "/tools/ncc", cmd + [f])
    if r:
        sys.exit(r)
for f in [a for a in rest if a.endswith(".s")]:
    r = script.call(top + "/tools/cc", ["-ccom", "-c"] + flags + [f] +
                    (["-o", o] if o else []))
    if r:
        sys.exit(r)
