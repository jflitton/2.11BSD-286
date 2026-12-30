#!/bin/sh
# Test the check that tools/card.py and tools/release.py make before they
# build: they must wait for a build or a test run in the same checkout,
# and for nothing else (tests/lock/lock.py).
# Run from the top of the repository.
top=$(cd "$(dirname "$0")/../.." && pwd)
exec python3 -I "$top/tests/lock/lock.py"
