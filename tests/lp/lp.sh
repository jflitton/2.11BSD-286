# The script tests/lp has root run (run.sh).  It prints on the parallel
# port's printer, directly to /dev/lp0 and through lpr, and shows what
# the system reports.  The harness keeps what the printer printed
# (printed.txt).
echo "== probe"
dmesg | grep '^lp'
echo "== direct"
# More than a page: the printer starts a new page by itself when the
# first is full.  The driver is given more than it buffers (LPHWAT),
# so the write waits for the printer.
lptest 79 70 > /dev/lp0
# A tab, a carriage return and the line struck over, spaces at the end
# of a line, and a form feed between two pages.
echo 'tab	here' > /tmp/d
echo 'xyz, then a carriage return#abc' | tr '#' '\015' >> /tmp/d
echo 'spaces at the end   ' >> /tmp/d
echo 'page one' >> /tmp/d
echo '#page two' | tr '#' '\014' >> /tmp/d
cat /tmp/d > /dev/lp0
echo "== lpr"
# Through lpd and lpf, as /etc/printcap sets up the printer, with no
# banner.  /etc/rc.conf leaves lpd off.
rm -f /dev/printer
lpd
lptest 40 3 | lpr -h
lpr -h /tmp/d
n=0
while ls /usr/spool/lpd | grep '^cf' > /dev/null && test $n -lt 120
do
	sleep 1; n=`expr $n + 1`
done
sleep 2
lpq
lpc status lp
echo "== end"
