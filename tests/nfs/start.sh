# Bring up the network, make what the checks need, and start the server as
# /etc/rc does.  run.sh has this file system mounted on /mnt.
hostname pc286
echo "10.0.2.15 pc286" >> /etc/hosts
for i in ep0 ec0 ne0; do ifconfig $i >/dev/null 2>&1 && break; done
ifconfig $i inet 10.0.2.15 netmask 255.255.255.0 up
route add default 10.0.2.2 1 >/dev/null
sh /mnt/setup.sh
mount /dev/wd0e /nfs/rw/mnt
echo "exports:"
/usr/local/unfsd -T
echo "status $?"
unfsd=YES
. /usr/local/etc/rc.d/unfsd.sh
echo
ps ax | egrep '[u]nfsd|[p]ortmap' | awk '{print $4}'
echo "nfs""-ready"
