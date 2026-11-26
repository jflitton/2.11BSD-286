# What tests/crash has the system do first: have savecore keep crash
# dumps (/etc/rc runs it when /etc/crash exists), then make the kernel
# panic.
mkdir /usr/crash
ln -s /usr/crash /etc/crash
cc -o /tmp/crash /root/crash.s
sync
/tmp/crash
