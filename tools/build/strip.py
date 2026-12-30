#!/usr/bin/env python3
"""The system's strip(1), on the build host, for
tools/build/build.sh.

usage: strip.py FILE...

Each FILE is written over in place, as the system's strip does.  So the
file keeps its inode and its mode.  tools/strip.py does the work.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import strip            # noqa: E402

for name in sys.argv[1:]:
    with open(name, "rb") as f:
        data = strip.strip(f.read(), name)
    with open(name, "wb") as f:
        f.write(data)
