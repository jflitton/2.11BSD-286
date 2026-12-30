#!/bin/sh
# Test how tools/card.py writes a new image to a card: over the old one,
# in the same place, leaving no other files behind (tests/card/card.py).
# Run from the top of the repository.
top=$(cd "$(dirname "$0")/../.." && pwd)
exec python3 -I "$top/tests/card/card.py"
