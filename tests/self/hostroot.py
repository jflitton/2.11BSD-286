#!/usr/bin/env python3
"""Lay out, on the build host, the tree the system's Makefiles run in,
for tests/self with HOST set (tests/self/host.sh).

usage: hostroot.py TOP SRC ROOT

SRC is what tools/srcmk.py wrote.  ROOT/usr/src gets the tree SRC/proto
describes, each file a link to the file SRC/proto names, except
GNUmakefile, which is for building the system on a host, and which the
host's make would read instead of the system's Makefile beside it.
ROOT/usr/include is the repository's usr/include.  ROOT/lib and
ROOT/usr/lib get the libraries of obj/nlib: the small model's in them,
and the other models' in m and l under them, as the system has them.
"""
import os
import sys

top, src, root = [os.path.abspath(a) for a in sys.argv[1:4]]
usrsrc = os.path.join(root, "usr", "src")
os.makedirs(usrsrc)

for line in open(os.path.join(src, "proto")):
    w = line.split()
    if not w:
        continue
    path = usrsrc + w[1]
    if w[0] == "d":
        os.makedirs(path, exist_ok=True)
    elif w[0] == "l":
        os.symlink(w[2], path)
    elif os.path.basename(path) == "GNUmakefile":
        continue
    else:
        os.symlink(w[3], path)

os.symlink(os.path.join(top, "usr", "include"),
           os.path.join(root, "usr", "include"))
nlib = os.path.join(top, "obj", "nlib")
for d in ("lib", os.path.join("usr", "lib")):
    d = os.path.join(root, d)
    os.makedirs(d)
    for f in os.listdir(os.path.join(nlib, "s")):
        if os.path.isfile(os.path.join(nlib, "s", f)):
            os.symlink(os.path.join(nlib, "s", f), os.path.join(d, f))
    for m in "ml":
        os.symlink(os.path.join(nlib, m), os.path.join(d, m))
