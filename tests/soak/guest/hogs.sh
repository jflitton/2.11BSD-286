# sh /mnt/hogs.sh KBYTES: run four hogs at once, each taking KBYTES of
# memory for three rounds (hog.c in tests/soak/checks), and start four
# more when they end, for as long as /work/run exists.  At the end make
# the file /work/hogs.done.  In each round a hog sleeps 8, 10 or 12
# seconds, so the hogs leave most of the processor to the checks.
# After a sleep of four seconds or more, a process the kernel's setrun
# made runnable once kept the worst priority
# (usr/src/sys/sys/kern_synch.c), and a hog took half an hour over what
# should take a minute.
kb=$1
while test -f /work/run
do
	for i in 1 2 3 4
	do
		/work/bin/hog $kb $i 3 &
	done
	wait
done
touch /work/hogs.done
