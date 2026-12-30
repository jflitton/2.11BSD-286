#!/usr/bin/env python3
"""Test write of tools/card.py, which puts a new image on a card.

A disk emulator reads an image faster, and more safely, if the image is in
one piece on the card.  So write must put the new image over the old one,
where the old one is, and must neither make nor delete another file: each
one deleted leaves a hole, and the next image is written in pieces to fill
the holes.  On macOS the card here is a small FAT disk image, because on
FAT macOS makes a hidden file, ._NAME, beside each file that a program
writes, and because a file's inode number there is the first cluster it
has.  Elsewhere it is a directory.
"""
import contextlib
import importlib.util
import io
import os
import subprocess
import sys
import tempfile
import types

TOP = os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))))
spec = importlib.util.spec_from_file_location(
    "card", os.path.join(TOP, "tools", "card.py"))
card = importlib.util.module_from_spec(spec)
spec.loader.exec_module(card)

MB = 1 << 20
failed = 0


def check(what, right):
    global failed
    if not right:
        failed += 1
        print("card: FAILED: " + what)


def data(path):
    with open(path, "rb") as f:
        return f.read()


def write(vol, work, old, new):
    """Put an image with the contents OLD on the card, and have card.py
    write one with the contents NEW.  Returns the card's image, whether it
    is still in the same place, and whether card.py refused."""
    path = os.path.join(vol, "HD0.hda")
    card.NEW = os.path.join(work, "new.hda")
    card.WORK = work
    card.BASE = os.path.join(work, "base.fs")
    for p, contents in ((path, old), (card.NEW, new),
                        (os.path.join(work, "plain.fs"), b"root")):
        with open(p, "wb") as f:
            f.write(contents)
    if os.path.exists(os.path.join(vol, "._HD0.hda")):
        os.remove(os.path.join(vol, "._HD0.hda"))
    place = os.stat(path).st_ino
    # The test ejects its own card.
    card.subprocess = types.SimpleNamespace(
        DEVNULL=subprocess.DEVNULL,
        run=lambda *a, **kw: types.SimpleNamespace(returncode=0))
    try:
        with contextlib.redirect_stdout(io.StringIO()), \
                contextlib.redirect_stderr(io.StringIO()):
            card.write(path)
        refused = False
    except SystemExit:
        refused = True
    return path, os.stat(path).st_ino == place, refused


def tests(vol, work):
    old, new = os.urandom(3 * MB), os.urandom(2 * MB)
    before = sorted(os.listdir(vol) + ["HD0.hda"])
    path, same, refused = write(vol, work, old, new)
    check("a new image that fits was refused", not refused)
    check("the new image is not in the old one's place", same)
    check("the card's image does not start with the new image",
          data(path)[:len(new)] == new)
    check("the card's image changed its size, or its end",
          data(path)[len(new):] == old[len(new):])
    check("other files were left on the card: %s" % " ".join(
        sorted(set(os.listdir(vol)) - set(before))),
          sorted(os.listdir(vol)) == before)
    path, same, refused = write(vol, work, old[:MB], new)
    check("a new image longer than the card's was not refused", refused)
    check("a refused write changed the card's image", data(path) == old[:MB])


def main():
    with tempfile.TemporaryDirectory() as work:
        if sys.platform != "darwin":
            vol = os.path.join(work, "card")
            os.mkdir(vol)
            tests(vol, work)
        else:
            vol = os.path.join(work, "volume")
            os.mkdir(vol)
            image = os.path.join(work, "card.dmg")
            subprocess.run(["hdiutil", "create", "-quiet", "-size", "40m",
                            "-fs", "MS-DOS", "-volname", "CARDTEST", image],
                           check=True)
            subprocess.run(["hdiutil", "attach", "-quiet", "-nobrowse",
                            "-mountpoint", vol, image], check=True)
            try:
                tests(vol, work)
            finally:
                subprocess.run(["hdiutil", "detach", "-quiet", "-force", vol])
    if failed:
        sys.exit(1)
    print("card: a new image goes in the old one's place on the card, with "
          "no other files left there, and one that does not fit is refused")


main()
