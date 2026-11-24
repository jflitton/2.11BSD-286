#!/usr/bin/env python3
"""The system's ar, for building the system on this machine
(tools/build/build.sh).

usage: ar.py TOP KEY [POSNAME] LIB [FILE ...]

tools/ar.py writes the whole library anew each time, with the symbol
table that ranlib would add.  So ranlib has nothing left to do
(commands.sh).  The keys the Makefiles use:

    r   put each FILE in LIB.  It replaces the member of the same name,
        or goes after the last member.  With c, LIB is created if it
        does not exist; r does that anyway.  With u, only a FILE newer
        than its member should go in; here every FILE goes in.  With v,
        ar should report what it does; here it reports nothing.
    x   copy each member, or each one named, out to a file of the same
        name in the current directory
    ma  move each FILE, a member, to just after POSNAME
    t   list the members' names
"""
import os
import sys

top = sys.argv[1]
sys.path.insert(0, os.path.join(top, "tools"))
import ar  # noqa: E402

a = sys.argv[2:]
if not a:
    sys.exit("usage: ar key [posname] afile [name ...]")
key = a[0].lstrip("-")
if "m" in key:
    if "a" not in key or len(a) < 4:
        sys.exit("ar: only ma here, not %s" % key)
    pos, lib, names = a[1], a[2], a[3:]
else:
    lib, names = a[1], a[2:]
members = ar.read(lib) if os.path.exists(lib) else []
if "r" in key:
    for f in names:
        new = (os.path.basename(f), open(f, "rb").read())
        for i, m in enumerate(members):
            if m[0] == new[0]:
                members[i] = new
                break
        else:
            members.append(new)
    ar.write(lib, members)
elif "x" in key:
    for name, data in members:
        if not names or name in names:
            with open(name, "wb") as f:
                f.write(data)
elif "m" in key:
    moved = [m for m in members if m[0] in names]
    members = [m for m in members if m[0] not in names]
    at = [m[0] for m in members].index(pos) + 1
    ar.write(lib, members[:at] + moved + members[at:])
elif "t" in key:
    for name, _ in members:
        print(name)
else:
    sys.exit("ar: only r, x, ma and t here, not %s" % key)
