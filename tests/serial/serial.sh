# Run by root for tests/serial, on the terminal at COM1.  Each part
# begins with a line "== part".
#
# kmsg has the kernel print on COM1 while kmsg's own lines go out
# there.  syslogd is stopped first: it would copy the kernel's messages
# to this terminal, among kmsg's lines.  Then the second port, COM2, is
# opened, written to and closed.
# While it is closed, the test types at it ("== typed" tells the test
# when).  Then it is opened and written to again.
cd /tmp
cc -O -o kmsg /root/kmsg.c || exit 1
kill `cat /var/run/syslog.pid`
sleep 1
echo "== kmsg"
./kmsg
echo "== closed"
echo opened > /dev/tty01
echo "== typed"
sleep 5
echo again > /dev/tty01
echo "== end"
