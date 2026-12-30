# sh /mnt/soak.sh MINUTES WATCH: load the system for MINUTES, a cycle at
# a time, and print its counters between cycles.  While it runs,
# watch.sh prints every process whenever there are more than WATCH of
# them.  tests/soak/run.sh puts this file and the others in
# tests/soak/guest on the file system it mounts on /mnt, and reads what
# they print (tests/soak/report.py).
#
# The system's sh has no functions, so each part that runs beside the
# others is a file of its own: stream.sh, hogs.sh, sample.sh and
# watch.sh.
#
# Whatever happens, the last line printed begins "soak: ", which is the
# line tests/soak/run.sh waits for.
PATH=/bin:/sbin:/usr/sbin:/usr/ucb:/usr/bin:/usr/local
export PATH
minutes=${1-480}
watch=${2-44}
cd /

# cron does not run its nightly, weekly and monthly jobs (/usr/adm/daily
# and the others) here.  The kernel has room for 96 inodes and 96 open
# files, and the nightly job on top of this load needs more: a soak that
# ran past midnight printed "inode: table full".  Without these jobs the
# load is the same at any time of day, and a full table is a fault.
grep -v '/bin/sh /usr/adm/' /etc/crontab > /tmp/crontab
cp /tmp/crontab /etc/crontab
rm -f /tmp/crontab

# The network, as tests/network's setup check brings it up.  inetd gets
# its echo service, and tcpmux with date, which makes inetd start a
# program for each connection.  ftpd gets a file to serve the
# anonymous user.
hostname pc286
echo "10.0.2.15 pc286" >> /etc/hosts
for i in ep0 ec0 ne0; do ifconfig $i >/dev/null 2>&1 && break; done
ifconfig $i inet 10.0.2.15 netmask 255.255.255.0 up
route add default 10.0.2.2 1 >/dev/null
cat >> /etc/inetd.conf <<END
echo stream tcp nowait root internal
tcpmux stream tcp nowait root internal
tcpmux/+date stream tcp nowait nobody /bin/date date
END
kill -1 `ps ax | grep "[i]netd" | awk '{print $1}'`
mkdir /home/ftp/bin /home/ftp/etc /home/ftp/pub
cp /bin/ls /home/ftp/bin
cp /etc/syserrlst /home/ftp/etc
cp /unix /home/ftp/pub/unix
chmod 644 /home/ftp/pub/unix

# The work file system, where the checks write, and the programs the
# cycles use.
mkdir /work
if mount /dev/wd0e /work
then :
else
	echo "soak: cannot mount the work file system"
	exit 1
fi
mkdir /work/bin
for p in clock hog forks slots args
do
	if cc -O -o /work/bin/$p /mnt/d/$p.c
	then :
	else
		echo "soak: cannot build $p"
		exit 1
	fi
done
if cc -ml -O -o /work/bin/argl /mnt/d/args.c
then :
else
	echo "soak: cannot build argl"
	exit 1
fi

# The hogs together take three quarters of the memory that is free
# now, with only the daemons running.  The checks need more than the
# quarter that is left, so the system swaps, but it does not spend the
# whole cycle swapping, as it does when the hogs take all of the memory.
kb=`pstat -T | awk '/coremap/ { printf "%d", $4 * 3 / 4 / 4 }'`
t0=`/work/bin/clock`
echo "soak start $minutes minutes, $kb K a hog @@"
sh /mnt/watch.sh $watch &
sync
sleep 10
sh /mnt/sample.sh 0 0

# A cycle: two shells run the checks, one in the order of /mnt/names and
# one in the opposite order, while four hogs take and release memory.
# When both shells are done, the hogs finish their round.  Then the work
# file system is unmounted and checked, and the counters are printed
# with nothing running.
#
# All through the cycle, "slots watch" reads the kernel's process table
# twenty times a second.  When the cycle's work is done it is killed,
# and prints the processes of the moment when the fewest slots were
# free (slots.c in tests/soak/checks).
#
# fsck runs with -p, as it does when the system starts, so that it
# never asks a question.  With -p it repairs by itself what the kernel
# is known to leave behind, and says so: two processes that make files
# at once can leave a file's inode in the super block's list of free
# inodes, where the kernel skips it (ialloc).  fsck fails only for a
# fault that it would not repair without asking.
#
# Each of the three makes a file when it is done, and the loop looks for
# the files.  The system's sh cannot wait for them one by one: its
# "wait PID" never returns if that process ended while the shell was
# waiting for another, as long as any other child still runs, and the
# watcher always does.
n=0 ok=0 bad=0
while /work/bin/clock $t0 $minutes
do
	n=`expr $n + 1`
	echo "cycle $n start `/work/bin/clock $t0` @@"
	rm -f /work/a.done /work/b.done /work/hogs.done
	touch /work/run
	/work/bin/slots watch > /work/peak.log 2>&1 &
	peak=$!
	sh /mnt/hogs.sh $kb > /work/hogs.log 2>&1 &
	sh /mnt/stream.sh a /mnt/names $t0 > /work/a.log 2>&1 &
	sh /mnt/stream.sh b /mnt/names.b $t0 > /work/b.log 2>&1 &
	while test ! -f /work/a.done -o ! -f /work/b.done
	do
		sleep 5
	done
	rm -f /work/run
	while test ! -f /work/hogs.done
	do
		sleep 5
	done
	kill $peak
	sleep 3
	cat /work/a.log /work/b.log /work/peak.log
	grep -v ' ok ' /work/hogs.log
	cok=`cat /work/a.log /work/b.log | grep -c '^ok '`
	cbad=`cat /work/a.log /work/b.log | grep -c '^BAD '`
	hok=`grep -c ' ok ' /work/hogs.log`
	hbad=`grep -c ' BAD ' /work/hogs.log`
	rm -f /work/a.log /work/b.log /work/hogs.log /work/peak.log /work/*.done
	if umount /dev/wd0e
	then
		if fsck -f -p /dev/rwd0e > /tmp/soak.fsck 2>&1 < /dev/null
		then
			fs=ok
		else
			fs=BAD
		fi
		cat /tmp/soak.fsck
		rm -f /tmp/soak.fsck
		mount /dev/wd0e /work
	else
		fs=BAD
	fi
	if test $hbad != 0 -o $fs != ok
	then
		cbad=`expr $cbad + 1`
	fi
	ok=`expr $ok + $cok`
	bad=`expr $bad + $cbad`
	echo "cycle $n: $cok ok, $cbad bad, hogs $hok ok $hbad bad, fsck $fs"
	sync
	sleep 10
	sh /mnt/sample.sh $n `/work/bin/clock $t0`
done
echo "soak end `/work/bin/clock $t0` @@"
netstat -i
umount /dev/wd0e
echo "soak: $n cycles, $ok ok, $bad bad"
