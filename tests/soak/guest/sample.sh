# sh /mnt/sample.sh CYCLE SECONDS: print the system's counters, between
# a line "@sample CYCLE SECONDS" and a line "@end".  SECONDS is how long
# the soak has run.  tests/soak/report.py reads these: the kernel's
# tables, the swap area and free memory (pstat -T), the process slots
# by the list each is on (slots.c in tests/soak/checks), the network's
# buffers, the file systems, and the size of every process.
echo "@sample $1 $2"
date
uptime
pstat -T
/work/bin/slots
netstat -m
df
ps alx
echo "@end"
