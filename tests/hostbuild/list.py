#!/usr/bin/env python3
"""List what the host build made, so that two builds can be compared.

usage: list.py [TREE] > LIST

TREE is a checkout whose kernel, boot programs and root have been built
with the system's own compiler.  There is a line for each file, with its
mode, its owner and a sum of what it holds.  Builds of the same commit
have the same list, on any host.
"""
import hashlib
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(os.path.dirname(HERE))
obj = os.path.join(sys.argv[1] if len(sys.argv) > 1 else TOP, "obj")


def total(path):
    with open(path, "rb") as f:
        data = f.read()
    if path.endswith("/var/db/pkg/installed/pkg"):
        # pkg's record of itself says when it was installed.
        data = b"".join(line for line in data.splitlines(True)
                        if not line.startswith(b"installed "))
    return hashlib.sha256(data).hexdigest()


# root.proto has a line for each file of the root: what kind it is, its
# name, its mode and owner, and for a file, where the host has it.
lines = []
with open(os.path.join(obj, "nbuild", "root.proto")) as f:
    for line in f:
        words = line.split()
        if words[0] == "f":
            words[3] = total(words[3])
        lines.append(" ".join(words))
for name in ("nPC/unix", "nstand/boot", "nstand/memtest", "nstand/mbr.bin",
             "nstand/hdboot.bin", "nstand/fdboot.bin", "nstand/flboot.bin"):
    lines.append("%s %s" % (name, total(os.path.join(obj, name))))
print("\n".join(sorted(lines)))
