# What the clients left, and what the server logged.
ls -l /nfs/rw/kept | awk 'NF > 2 {print $1, $3, $4, $NF}'
ls /nfs/rw /nfs/rw/pub
kill `cat /var/run/unfsd.pid`
sleep 2
ps ax | grep '[u]nfsd'
echo "log:"
egrep 'unfsd|portmap' /usr/adm/daemonlog | sed 's/^.*[0-9]  //; s/\[[0-9]*\]//; /fh entries/s/[0-9][0-9]*/N/g' | sort | uniq -c
echo "log-end"
umount /nfs/rw/mnt
echo "nfs""-done"
