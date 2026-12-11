# Run by root for tests/fpu: what the system says of its 287, then
# fpcheck, compiled here, then awk, as MAKEDEV uses it to make /dev/fd
# and the ptys, then how long fpcheck and a loop in awk take.  Each
# part begins with a line "== part".  awk reads its input even when
# the program is all BEGIN, so it is given none.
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
echo "== count"
vmstat -s | grep 'floating point'
cd /tmp
time ./fpcheck > /dev/null
time awk 'BEGIN { for (i = 0; i < 2000; i++) s += i / 3; print s }' < /dev/null
echo "== end"
