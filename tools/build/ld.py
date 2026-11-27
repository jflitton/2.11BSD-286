#!/usr/bin/env python3
"""The system's ld, for building the system on this machine
(tools/build/build.sh).

usage: ld.py TOP OUT MODE LIBROOT [ld's arguments]

Some Makefiles link a program themselves, as qterm's does with ld,
/lib/crt0.o and -lc.  For them, ld.py runs the system's ld, compiled
for this machine (obj/host/ccom/ld).  ld finds each -l library where
the system's ld would, in /lib, /usr/lib and /usr/local/lib, but under
the root LIBROOT.  sh.py has already changed the start-up code's path
to the one in OUT/dest.  MODE and LIBROOT are as for cc.py.  ld cannot
read the cross compiler's objects.  A program made of those is linked
the way cc.py links one: cc.py adds its own start-up code and C
library, and drops the ones the Makefile names.
"""
import os
import sys

top, out, mode, libroot = sys.argv[1:5]
args = sys.argv[5:]
here = os.path.relpath(os.getcwd(), out + "/root/usr/src")
sys.path.insert(0, os.path.join(top, "tools/build"))
from native import native  # noqa: E402
cross = mode == "xlib" or mode == "cross" and not native(here)
if not cross:
    if mode == "cross":
        libroot = out + "/dest"
    dirs = []
    for d in ("lib", "usr/lib", "usr/local/lib"):
        dirs += ["-L", os.path.join(libroot, d)]
    ld = os.path.join(top, "obj/host/ccom/ld")
    os.execv(ld, [ld] + dirs + args)
keep = [a for a in args if not a.endswith("/crt0.o") and a != "-lc"]
os.execv(sys.executable, [sys.executable, "-I",
         os.path.join(top, "tools/build/cc.py"), top, out, mode, libroot]
         + keep)
