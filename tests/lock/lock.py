#!/usr/bin/env python3
"""Test take_lock of tools/card.py, which tools/release.py uses too.

take_lock must refuse to go on while this checkout is being built or
tested, because a build writes obj/root/root.fs.  A build in another
checkout has its own obj, so take_lock must take no notice of it.  Nor may
a file that a killed build left behind stop it.  The lock and the build's
file are in a directory of the test's own, so the test can run while
tests/run.sh holds the real lock.
"""
import contextlib
import importlib.util
import io
import os
import signal
import subprocess
import sys
import tempfile

TOP = os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))))
spec = importlib.util.spec_from_file_location(
    "card", os.path.join(TOP, "tools", "card.py"))
card = importlib.util.module_from_spec(spec)
spec.loader.exec_module(card)

failed = 0


def check(what, want, build=None, run=None):
    """Try take_lock with the process number BUILD in the build's file and
    RUN in the lock.  It must say WANT and stop, or take the lock if WANT
    is None."""
    global failed
    with tempfile.TemporaryDirectory() as d:
        card.LOCK = os.path.join(d, "tests", "run.lock")
        card.BUILD = os.path.join(d, "build.pid")
        if build:
            with open(card.BUILD, "w") as f:
                f.write("%d\n" % build)
        if run:
            os.makedirs(card.LOCK)
            with open(os.path.join(card.LOCK, "pid"), "w") as f:
                f.write("%d\n" % run)
        out, got = io.StringIO(), None
        with contextlib.redirect_stdout(out):
            try:
                card.take_lock()
            except SystemExit:
                got = out.getvalue().strip()
        held = os.path.exists(os.path.join(card.LOCK, "pid"))
        ok = got is None and held if want is None else \
            got is not None and want in got and held == bool(run)
    if not ok:
        failed = 1
        print("tests/lock: %s: %s" % (what, got or "it went on"))


# A process whose command line is that of a build in another checkout.
other = subprocess.Popen(["sh", "-c", "sleep 60; :", "../../tools/build/build.sh"],
                         start_new_session=True)
# The number of a process that has ended.
gone = subprocess.Popen(["true"])
gone.wait()
try:
    check("a build in another checkout", None)
    check("a build in this checkout", "a build is running", build=os.getpid())
    check("a build that was killed", None, build=gone.pid)
    check("a test run in this checkout", "tests/run.sh is running", run=os.getpid())
    check("a test run that was killed", None, run=gone.pid)
finally:
    os.killpg(other.pid, signal.SIGKILL)
if not failed:
    print("lock: card.py and release.py wait for this checkout's builds and "
          "runs, and for no other's")
sys.exit(failed)
