# The checks of the first start (run.sh).  The server's directory is
# /nfs/rw on this machine, so the checks can see both sides.
sh /mnt/setup.sh
m=127.0.0.1:/nfs/rw
echo "== the same on the local disk and on the server"
mount $m /n
mount | grep nfs
mkdir /n/d
for t in basics names dirs data removed many other misc
do
	/mnt/files /local/d /local/shadow $t > /tmp/local 2>&1
	/mnt/files /n/d /local/shadow $t > /tmp/nfs 2>&1
	if cmp -s /tmp/local /tmp/nfs
	then
		echo "$t: the same `wc -l < /tmp/nfs` lines"
	else
		echo "$t differs:"
		diff /tmp/local /tmp/nfs
	fi
	# the disk itself must refuse what no offset can say
	test $t = data && egrep 'after that|append' /tmp/local
done
echo "== programs"
cp /bin/echo /n/echo
/n/echo run from the server
(cd /usr/include; tar cf - sys) | (cd /n; tar xf -)
diff -r /usr/include/sys/ /n/sys > /tmp/diff 2>&1
test -s /tmp/diff || echo "tar: the same files"
cd /n
echo 'main() { write(1, "compiled there\n", 15); return (0); }' > c.c
cc -o c c.c && ./c
cd /
df /n | awk '{print $1, $NF}'
df -n | grep nfs | awk '{print $1, $NF}'
rm -rf /n/sys
echo "== another machine's changes"
echo first > /nfs/rw/f
cat /n/f
echo second, longer > /nfs/rw/f
cat /n/f
echo another file > /nfs/rw/f.new
mv /nfs/rw/f.new /nfs/rw/f
cat /n/f
rm /nfs/rw/f
cat /n/f
echo second, longer > /nfs/rw/f
(echo written; sleep 45; echo later) > /n/log &
sleep 38
cat /nfs/rw/log
wait
cat /nfs/rw/log
echo "== unmount, and mount again"
cd /n
umount /n
cd /
umount /n
cat /n/under
mount $m /n
cat /n/f
umount $m
cat /n/under
mount | grep nfs
sleep 2
ps ax | grep '[m]ount_nfs'
i=0
while [ $i -lt 12 ]
do
	i=`expr $i + 1`
	mount $m /n && umount /n || echo "failed at $i"
done
echo "== read-only"
mount -r $m /n
mount | grep nfs
cat /n/f
sh -c 'echo x > /n/f'
sh -c 'echo x > /n/new'
rm -f /n/f
mv /n/f /n/g
ln /n/f /n/g
ln -s f /n/g
mkdir /n/g
chmod 600 /n/f
ls /nfs/rw
mount $m /n
umount /n
echo "== four at a time"
for i in 1 2 3 4 5
do
	mkdir /n$i
	mount $m /n$i
done
mount | grep -c nfs
umount /n1 /n2 /n3 /n4
mount | grep -c nfs
echo "== two programs wait for the same directory"
# The first time that mount_nfs has something to say, and while a program
# has the directory locked.  Everything else must go on.
cp /dev/null /usr/adm/daemonlog
mount -o timeo=50 $m /n
s=`/server`
kill -STOP $s
ls /n/none > /tmp/one 2>&1 &
sleep 3
ls -ld /n > /tmp/two 2>&1 &
sleep 3
ls -d /etc
rmdir /n
sleep 20
echo "mount_nfs says:" `sed -n 's/^.*mount_nfs\[[0-9]*\]: //p' /usr/adm/daemonlog`
kill -CONT $s
wait
cat /tmp/one
awk '{print $1, $NF}' /tmp/two
umount /n
echo "== a server that lies"
# It runs on the host (liar.py).
. /mnt/port
ifconfig ne0 inet 10.0.2.15 netmask 255.255.255.0 up
mount -o port=$port,mountport=$port 10.0.2.2:/ /n
cat /n/f
cat /n/minus1
cat /n/minus2
cat /n/odd
/mnt/files /n /local/shadow big
umount /n
echo "== what cannot be mounted"
mknod /dev/nfs99 c 15 99
mount /dev/nfs99 /n
rm /dev/nfs99
mount 127.0.0.1:/nowhere /n
mount 127.0.0.1:nowhere /n
mount no.such.host:/nfs/rw /n
mount -o port=1,mountport=1 $m /n
mount -o wrong $m /n
# as if the package nfs were not installed
mv /sbin/mount_nfs /sbin/mount_nfs-
mount $m /n
mv /sbin/mount_nfs- /sbin/mount_nfs
echo "== an open file becomes a device"
# The same inode is a file on one disk and a device on the other, so the
# server, started again with the other disk, gives both the same handle.
mkdir /nfs/disk
mount /dev/wd0e /nfs/disk
echo "/nfs/disk 127.0.0.1(rw,no_root_squash)" >> /etc/exports
kill -HUP `/server`
mount 127.0.0.1:/nfs/disk /n
(read a; echo $a; sleep 12; read a; echo "then: $a") < /n/x &
sleep 2
kill -9 `/server`
sleep 1
umount /nfs/disk
dd if=/mnt/device.fs of=/dev/wd0e bs=20b > /dev/null 2>&1
mount /dev/wd0e /nfs/disk
/usr/local/unfsd
sleep 6
cat /n/x
wait
ls -l /n/x | awk '{print $1, $3, $4, $5}'
umount /n
echo "== a symbolic link that says it is 2 GB long"
echo "/mnt 127.0.0.1(ro)" >> /etc/exports
kill -HUP `/server`
cat /mnt/huge
mount 127.0.0.1:/mnt /n
cat /n/huge
umount /n
echo "== an upgraded system, without the device files"
sleep 2
rm /dev/nfs?
mount $m /n
ls -l /dev/nfs? | awk '{print $1, $3, $4, $5, $NF}'
umount /n
echo "== the server stops for a while"
mount $m /n
s=`/server`
kill -STOP $s
cp /unix /n/u &
p=$!
sleep 5
kill -0 $p && echo "cp waits"
kill -CONT $s
wait
cmp /unix /nfs/rw/u && echo "all of it arrived"
kill -STOP $s
cat /n/u > /tmp/u &
sleep 5
kill $!
wait
kill -CONT $s
echo "== the server is killed and started again"
cp /unix /n/u2 &
sleep 1
kill -9 $s
sleep 3
/usr/local/unfsd
wait
cmp /unix /nfs/rw/u2 && echo "all of it arrived"
umount /n
echo "== soft"
cp /dev/null /usr/adm/daemonlog
mount -o soft,timeo=10,retrans=1 $m /n
s=`/server`
kill -STOP $s
cat /n/f
kill -CONT $s
sleep 10
cat /n/f
umount /n
sed -n 's/^.*mount_nfs\[[0-9]*\]: //p' /usr/adm/daemonlog
echo "== mount_nfs is killed"
mount $m /n
kill `ps ax | awk '/[m]ount_nfs/ {print $1}'`
sleep 1
cat /n/f
kill -9 `ps ax | awk '/[m]ount_nfs/ {print $1}'`
sleep 1
cat /n/f
umount /n
cat /n/under
echo "== left for the next start: the server dead, and a line in fstab"
echo "$m	/n	nfs	rw,bg	0	0" >> /etc/fstab
mount /n
cat /n/f
kill -9 `/server`
echo "nfs""-done"
