# Stop the server, which must clear up after itself, and start it again.
umount /nfs/rw/mnt && echo "nothing open there"
mount /dev/wd0e /nfs/rw/mnt
ls /tmp/made-through-link 2>/dev/null
cat /tmp/outside
ls -l /tmp/outside | awk '{print $1, $3}'
kill -USR1 `cat /var/run/unfsd.pid`
kill `cat /var/run/unfsd.pid`
while ps ax | grep '[u]nfsd' >/dev/null; do sleep 1; done
ls /var/run/unfsd.pid 2>/dev/null
unfsd=YES
/usr/local/unfsd
echo "status $?"
/usr/local/unfsd
echo "status $?"
echo "nfs""-again"
