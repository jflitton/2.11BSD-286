# The second start (run.sh): /etc/rc has started mount_nfs, for the line in
# /etc/fstab, before the server, which is on this same machine.  So
# mount_nfs waits in the background, and tries again after a minute.
echo "== mounted by /etc/rc"
mount | grep nfs
sleep 65
mount | grep nfs
cat /n/f
umount -a -t nfs
mount | grep nfs
mount -a -t nonfs
mount | grep nfs
mount -a -t nfs
mount | grep nfs
umount /n
echo "nfs""-done"
