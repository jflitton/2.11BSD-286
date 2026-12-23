# sh /mnt/watch.sh COUNT: every 20 seconds, if the system has more than
# COUNT processes, print the kernel's tables and every process, between
# a line "@watch" and a line "@endwatch", and then wait two minutes.  A
# cycle's own output comes only when the cycle ends, so this is what
# shows where a cycle that never ends got stuck, and what filled the
# process table.  It looks often because it must look before the table
# is full: after that, the shell cannot start ps.
while :
do
	sleep 20
	if test `ps ax | wc -l` -gt $1
	then
		echo "@watch"
		date
		pstat -T
		/work/bin/slots
		ps alx
		echo "@endwatch"
		sleep 120
	fi
done
