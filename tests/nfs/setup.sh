# What the server's checks need on the system (run.sh, client.py).
# The users are only numbers: 100 and 101, and 31 and 10 for the groups.
umask 022
mkdir /nfs
cd /nfs
mkdir rw rw2 ro root all sec other "with space" unknown-host linkto rw/pub rw/deep
chown 100 rw rw/deep all
chgrp 31 rw rw/deep all
chmod 777 rw/pub
echo "only root reads this" > rw/rootfile
chmod 600 rw/rootfile
echo "a file to read" > ro/file
echo "the group 10 reads this" > rw/groupfile
chgrp 10 rw/groupfile
chmod 640 rw/groupfile
echo "outside" > /tmp/outside
ln -s /tmp/outside rw/outlink
ln -s rw linktorw
echo 'echo ran' > rw/execonly
chmod 711 rw/execonly
mkdir rw/mnt
cat > /etc/exports <<'END'
# comment
/nfs/rw		(rw,insecure)

/nfs/ro (insecure)	# another
/nfs/root \
	10.0.2.0/24(rw,insecure,no_root_squash)
/nfs/all 10.0.2.2(rw,insecure,all_squash,anonuid=100,anongid=31)
/nfs/sec (rw)
/nfs/other 10.9.9.0/255.255.255.0(rw,insecure) localhost(rw,insecure)
"/nfs/with space" 10.0.2.2(rw,insecure)
/nfs/unknown-host no.such.host(rw,insecure)
/nfs/rw/rootfile (rw,insecure)
nfs/relative (rw,insecure)
/nfs/linkto (rw,insecure
END
