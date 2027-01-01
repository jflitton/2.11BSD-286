# Change the exports under the running server.
cat > /etc/exports <<'END'
/nfs/rw (ro,insecure)
/nfs/rw2 (ro,insecure)
END
kill -1 `cat /var/run/unfsd.pid`
sleep 1
echo "nfs""-changed"
