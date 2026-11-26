# What tests/quota has root run.  fstab gives /home the rq option, so
# /etc/rc has already made /home's quota file with quotacheck and
# turned its quotas on with quotaon.  With no argument: give quser
# limits on /home, give root the same limits with edquota -p (which
# keeps root's own usage counts), and run user.sh as quser to fill
# quser's limits.  With "check": turn the quotas off, give quser a file
# the kernel does not count, have quotacheck count it, and turn the
# quotas on again.  With "after", once the system has restarted: show
# what is left.
case "$1" in
"")
	echo "== quota"
	mount | grep /home
	ls /home
	repquota /home
	echo "== edquota"
	EDITOR=/root/ed.sh edquota quser
	cat /tmp/ed.out
	quota -v quser
	edquota -p quser root
	repquota /home
	su quser /root/user.sh fill
	;;
check)
	echo "== check"
	quotaoff -v /home
	cp /etc/motd /home/quser/m
	chown quser /home/quser/m
	quotacheck -v /home
	quotaon -v /home
	repquota /home
	echo "== rebooting"
	;;
after)
	echo "== after"
	mount | grep /home
	repquota /home
	quota -v quser
	echo "== end"
	;;
esac
