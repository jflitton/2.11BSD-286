#!/bin/sh
# The editor that tests/quota gives edquota.  edquota runs this script
# on its temporary file, $1.  The script keeps a copy of the file as
# edquota wrote it, then gives quser limits on /home of 20K and 30K,
# and of 5 and 8 files, where there were none.  The script overwrites
# the file instead of creating it again, because edquota reads the file
# back through the descriptor it has open.
cp $1 /tmp/ed.out
sed -e '2s/soft = 0, hard = 0/soft = 20, hard = 30/' \
    -e '3s/soft = 0, hard = 0/soft = 5, hard = 8/' /tmp/ed.out > $1
