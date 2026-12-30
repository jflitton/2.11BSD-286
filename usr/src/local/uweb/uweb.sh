# Start uweb with the system, if /etc/rc.conf has the line uweb=YES.
# A line uwebflags= there gives its options and its directory, as in
# uwebflags=-X (man uweb).  /etc/rc runs this file from
# /usr/local/etc/rc.d.  An upgrade replaces it, so change rc.conf
# instead.

if [ "${uweb-NO}" = YES ]
then
	/usr/local/uweb $uwebflags && echo -n ' uweb'
fi
