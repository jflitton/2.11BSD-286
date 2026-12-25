# What tests/crash has the system do first: have savecore keep crash
# dumps (/etc/rc runs it when /etc/crash exists), then make the kernel
# panic.
mkdir /usr/crash
ln -s /usr/crash /etc/crash
cc -o /tmp/crash /root/crash.s
# A lock such as pkg holds while it runs, naming a process that will be
# there after the restart too, and a file beside it.  /etc/rc removes
# the lock when the system starts, and leaves the other file.
mkdir /var/db /var/db/pkg 2>/dev/null
echo 1 > /var/db/pkg/lock
echo 1 > /var/db/pkg/beside
sync
/tmp/crash
