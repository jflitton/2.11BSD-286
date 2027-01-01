# Start the NFS server with the system, if /etc/rc.conf has the line
# unfsd=YES.  A line unfsdflags= there gives its options (man unfsd).
# What it serves is in /etc/exports (man exports).  portmap, which tells
# the clients where the server is, is started first.  /etc/rc runs this
# file from /usr/local/etc/rc.d.  An upgrade replaces it, so change
# rc.conf instead.

if [ "${unfsd-NO}" = YES ]
then
	/usr/local/portmap && echo -n ' portmap'
	/usr/local/unfsd $unfsdflags && echo -n ' unfsd'
fi
