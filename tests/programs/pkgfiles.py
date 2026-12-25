#!/usr/bin/env python3
"""Make the packages the pkg check installs, with tools/pkg-build.py.

usage: pkgfiles.py DIR

DIR gets hello-1.0.pkg and hello-1.1.pkg, a script and its files, and
pdp11.pkg, a package for another system.  hello-1.1 has a file of more
than 64K, which pkg 0.7 could not install.  slow-1.pkg has 300 small
files, so that it takes the 286 long enough to install that the check can
stop pkg part of the way.  needy-1.pkg needs the package hello.
"""
import os
import subprocess
import sys
import tempfile

TOOLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools")


def build(work, out, name, version, files, abi=None, needs=None):
    top = os.path.join(work, "%s-%s" % (name, version))
    os.makedirs(top)
    with open(os.path.join(top, "+PKG"), "w") as f:
        f.write("name %s\nversion %s\ncomment Prints a greeting\n" % (name, version))
        if abi:
            f.write("abi %s\n" % abi)
        if needs:
            f.write("needs %s\n" % needs)
    for path, (data, mode) in files.items():
        full = os.path.join(top, path)
        os.makedirs(os.path.dirname(full), exist_ok=True)
        with open(full, "wb") as f:
            f.write(data)
        os.chmod(full, mode)
    subprocess.run([sys.executable, "-I", os.path.join(TOOLS, "pkg-build.py"), top, out],
                   check=True, stdout=subprocess.DEVNULL)


def main():
    out = sys.argv[1]
    with tempfile.TemporaryDirectory() as work:
        build(work, out, "hello", "1.0", {
            "usr/local/bin/hello": (b"#!/bin/sh\necho hello\n", 0o755),
            "usr/local/share/hello/README": (b"Says hello.\n", 0o644)})
        build(work, out, "hello", "1.1", {
            "usr/local/bin/hello": (b"#!/bin/sh\necho hello again\n", 0o755),
            "usr/local/share/hello/NEWS": (b"Says it again.\n", 0o644),
            "usr/local/share/hello/big": (b"x" * 69999 + b"\n", 0o644)})
        build(work, out, "pdp11", "1", {"usr/x": (b"x\n", 0o644)},
              abi="2.11BSD:1:pdp11")
        build(work, out, "slow", "1", {
            "usr/local/slow/f%03d" % i: (b"file %d\n" % i, 0o644) for i in range(300)})
        build(work, out, "needy", "1", {"usr/local/needy": (b"needy\n", 0o644)},
              needs="hello")


if __name__ == "__main__":
    main()
