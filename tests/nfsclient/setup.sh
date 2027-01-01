# The server, on this machine, and what it shares.  run.sh has this file
# system mounted on /mnt.
umask 022
cd /
mkdir /nfs /nfs/rw /n /local /local/d /local/n
echo "under the mount" > /n/under
echo "/nfs/rw 127.0.0.1(rw,no_root_squash)" > /etc/exports
echo unfsd=YES >> /etc/rc.conf
unfsd=YES
. /usr/local/etc/rc.d/unfsd.sh
echo
# server: print the server's process
cat > /server <<'X'
ps ax | awk '/usr.loca[l].unfsd/ {print $1}'
X
chmod 755 /server
