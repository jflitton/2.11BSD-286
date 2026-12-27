# Say what tests/console wants to know about single-user mode.
PATH=/bin:/usr/bin:/usr/ucb:/sbin:/usr/sbin
echo "== console_device `sysctl -n machdep.console_device`"
ps -ax | awk '/getty|update|cron|inetd/ { n++ } END { print "== started by rc:", n + 0 }'
echo "== written to tty00" > /dev/tty00
