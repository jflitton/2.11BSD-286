# Run by root for tests/fpu: what the system says of its 287, then
# fpcheck, compiled on the system, then awk, as MAKEDEV uses awk to make
# /dev/fd and the ptys, then fpwait, a program that never leaves the
# 287's instructions (run.sh makes it), then how long fpcheck and a
# loop in awk take.  fpwait is started by a shell of its own and killed
# after three seconds if it still runs, so that this shell says nothing
# of how it ended: a processor that will not take its instruction
# pointer round the end of the segment ends fpwait with a fault.
# Each part begins with a line "== part".  awk reads its input even
# when the awk program is all BEGIN, so awk is given no input.
echo "== fpu"
sysctl hw.floatingpoint
dmesg | grep '^npx0'
cd /tmp
cc -c /root/fpcw.s
cc -O -o fpcheck /root/fpcheck.c fpcw.o -lm
echo "== fpcheck"
./fpcheck
echo "== awk"
awk 'BEGIN { for (i = 1; i <= 4; i++) printf "%d %.6f %g\n", i * 7 / 2, 1 / i, i * 1e6 }' < /dev/null
mkdir dev
cd dev
sh /dev/MAKEDEV fd pty0
ls fd | wc -l
ls | grep -c '^tty'
echo "== wait"
(/root/fpwait > /dev/null 2>&1 & echo $! > /tmp/pid)
sleep 3
kill -9 `cat /tmp/pid` > /dev/null 2>&1
sleep 1
echo "the system ran on while fpwait did"
echo "== count"
vmstat -s | grep 'floating point'
cd /tmp
time ./fpcheck > /dev/null
time awk 'BEGIN { for (i = 0; i < 2000; i++) s += i / 3; print s }' < /dev/null
echo "== end"
