# Say what tests/console wants to know about the console, from a login.
echo "== login on `tty`, a $TERM"
echo "== console_device `sysctl -n machdep.console_device`"
ps -ax | awk '/\(getty\)/ { on = on " " $(NF - 1) } END { print "== waiting:" on }'
echo "== written to the console" > /dev/console
echo "== written to tty00" > /dev/tty00
