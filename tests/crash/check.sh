# Show what savecore saved of dump $1, and what adb finds in it.  From
# each line, the script drops what changes from one run to the next:
# the time, each stack frame's offset in its function, the frame's
# arguments, and the spacing after the arguments, because adb pads with
# spaces to the next tab stop.  With "panic" as $2, also show the
# panic's message, and whether the lock that panic.sh made for pkg is
# gone while the file it made beside the lock is still there.
cd /usr/crash
echo "== dump $1"
if [ "$2" = panic ]; then
	if [ -f /var/db/pkg/beside -a ! -f /var/db/pkg/lock ]; then
		echo "pkg's lock is removed"
	else
		echo "pkg's lock: `echo /var/db/pkg/*`"
	fi
fi
echo *
cat bounds
cmp /unix unix.$1 && echo "unix.$1 is /unix"
wc -c < core.$1 | sed 's/ //g'
sed 's/.*\.  Reboot/Reboot/' /usr/adm/shutdownlog
adb -k unix.$1 core.$1 <<'E' |
$c
E
sed -e 's/^adb> //' -e 's/^[0-9a-f]*: //' -e 's/([^)]*)/()/' \
    -e 's/)[ 	]*from[ 	]*/) from /' -e 's/+[0-9a-f]*$//' -e '/^$/d'
if [ "$2" = panic ]; then
	echo '*_panicstr/s' | adb -k unix.$1 core.$1 |
	    sed -e 's/^adb> //' -e 's/.*:[ 	]*//' -e '/^$/d'
fi
# The commands ps finds, without their process numbers, terminals and
# times.  Only the system's first processes and the ones the test
# started are kept, sorted.  Then pstat's totals, with the size of each
# table but not how much of it was in use.
ps -ax -k core.$1:unix.$1 |
    sed -e 1d -e 's/^ *[0-9]* .. *[0-9]*:[0-9][0-9]  *//' -e 's/ *$//' |
    egrep '^(\[swapper\]|\(init\)|-sh|sh |/tmp/crash|reboot)' | sort
pstat -T -k unix.$1:core.$1 | sed -e 's/^ *[0-9]*\//n\//' -e 's/,.*//'
echo "== end"
