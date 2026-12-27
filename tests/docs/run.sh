#!/bin/sh
# Check that the commands in the documentation can be started
# (tests/docs/check.py).  Needs no build and no emulator.
cd "$(dirname "$0")/../.." || exit 2
exec python3 -I tests/docs/check.py
