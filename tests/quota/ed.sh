#!/bin/sh
# The editor tests/quota gives edquota, which runs it on its file, $1.
# It keeps a copy of what it was given, then gives quser limits on
# /home of 20K and 30K, and of 5 and 8 files, where there were none.
# The file is overwritten, not created again, because edquota reads it
# back through the descriptor it has open.
cp $1 /tmp/ed.out
sed -e '2s/soft = 0, hard = 0/soft = 20, hard = 30/' \
    -e '3s/soft = 0, hard = 0/soft = 5, hard = 8/' /tmp/ed.out > $1
