#!/usr/bin/env python3
"""The system's as, for building the system on this machine with the
cross compiler (tools/build/build.sh, TOOLS=cross).

usage: as.py TOP OUT MODE [-o object] [-Dname[=text]] [-Idir] [-ms|-mm|-ml]
             file.s

NASM assembles each file, as the system's assembler would, into the
cross compiler's object format (OMF), which its linker reads.  This
works because the system's as takes NASM's syntax (docs/toolchain.md).
-D and -I mean the same to NASM, except that NASM wants a directory
given with -I to end with a slash.  The memory model means nothing to
NASM: a file selects it with FAR and FARDATA, which the libraries'
Makefiles define.  The C library's assembler definitions,
lib/libc/i286/crt/DEFS.inc, are taken from that directory of the tree.
On the system, cc has the assembler find them in /usr/include.  MODE is
cross or xlib, as for cc.py.  With cross, in the directories native.py
lists, whose objects are in the system's own format, this runs the
system's as, compiled for this machine, instead.
"""
import os
import sys

top, out, mode = sys.argv[1:4]
args = sys.argv[4:]
src = os.path.join(out, "root", "usr", "src")
here = os.path.relpath(os.getcwd(), src)
sys.path.insert(0, os.path.join(top, "tools/build"))
from native import native  # noqa: E402
if mode == "cross" and native(here):
    os.execv(top + "/obj/host/ccom/as", ["as"] + args)
cmd = ["nasm", "-f", "obj",
       "-I" + top + "/usr/src/lib/libc/i286/crt/"]
o = None
files = []
i = 0
while i < len(args):
    a = args[i]
    if a == "-o":
        i += 1
        o = args[i]
    elif a in ("-ms", "-mm", "-ml"):
        pass
    elif a == "-b":
        sys.exit("as: -b is for the boot blocks, which NASM makes "
                 "(-f bin) where they are made")
    elif a[:2] == "-D":
        cmd.append(a if len(a) > 2 else "-D" + args[i + 1])
        i += 0 if len(a) > 2 else 1
    elif a[:2] == "-I":
        d = a[2:] if len(a) > 2 else args[i + 1]
        i += 0 if len(a) > 2 else 1
        cmd.append("-I" + d.rstrip("/") + "/")
    elif a.startswith("-"):
        sys.exit("as: unknown flag %s" % a)
    else:
        files.append(a)
    i += 1
if len(files) != 1:
    sys.exit("usage: as [-o object] [-Dname] [-Idir] [-ms|-mm|-ml] file.s")
f = files[0]
o = o or os.path.splitext(os.path.basename(f))[0] + ".o"
os.execvp("nasm", cmd + ["-o", o, f])
