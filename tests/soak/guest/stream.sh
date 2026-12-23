# sh /mnt/stream.sh ID NAMES T0: run each check that the file NAMES lists,
# in the empty directory /work/ID, and compare what the check wrote
# with /mnt/x/NAME, as tests/harness/checks.py's check.sh does.  For
# each check print "ok ID NAME", or "BAD ID NAME", what the check did
# write, and "END ID NAME".  At the end make the file /work/ID.done.
#
# After each check a line "@ ID NAME ok" or "@ ID NAME BAD" also goes to
# the terminal, with the seconds the soak has run (T0 is when it
# started), so that a cycle can be followed while it runs.  The done
# file is made with touch: this sh opens no file for ": > FILE".
id=$1
t0=$3
for n in `cat $2`
do
	rm -rf /work/$id
	mkdir /work/$id
	(cd /work/$id; sh /mnt/t/$n) >/work/$id.out 2>&1 </dev/null
	if cmp -s /work/$id.out /mnt/x/$n
	then
		echo "ok $id $n"
		echo "@ $id $n ok `/work/bin/clock $t0`" > /dev/tty
	else
		echo "BAD $id $n"
		cat /work/$id.out
		echo "END $id $n"
		echo "@ $id $n BAD `/work/bin/clock $t0`" > /dev/tty
	fi
done
rm -rf /work/$id /work/$id.out
touch /work/$id.done
