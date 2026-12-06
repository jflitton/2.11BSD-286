# Configuring the system

For setting up an installed system beyond its name and address, which
[installing](install.md#after-installing) covers. Each step is done as
root.

## Time zone

```sh
ls /usr/share/zoneinfo      # the zones, such as US/Pacific
zic -l US/Pacific           # make it the system's zone
date                        # check
```

The system takes the PC's clock to be in universal time (UTC). If the
clock keeps local time, as DOS sets it, set it to UTC in the BIOS
setup. `date` sets the time only until the next boot.

A user can choose another zone: `setenv TZ US/Eastern` in `.cshrc`.

## Mail

Mail between users on this machine works as installed.

- To send mail to other machines, change `RELAY.EXAMPLE.COM`, in the
  line `DARELAY.EXAMPLE.COM` of `/etc/sendmail.cf`, to your mail
  relay's name.
- To receive mail from other machines by SMTP, set `sendmail=YES` in
  `/etc/rc.conf` and reboot. The daemon holds over 100K of memory while
  it waits.
- To change the aliases, edit `/etc/aliases`, then run `newaliases`.
- A user forwards their mail by putting the address in `~/.forward`.
- To serve mail by POP3, remove the `#` before the `pop3` line in
  `/etc/inetd.conf`, add the line `pop3 110/tcp` to `/etc/services`,
  and restart `inetd` ([network services](#network-services)).

## Printers

The `lp` entry in `/etc/printcap` prints to the first parallel port
(LPT1, `/dev/lp0`):

```sh
lpr file        # print a file
lpq             # list the queue
lprm 12         # remove job 12
```

- A printer on a serial port: copy the commented-out second entry, and
  set `lp` to the port, such as `/dev/tty01` for COM2, and `br` to its
  speed. The port must be `off` in `/etc/ttys`, as COM2 is shipped.
- A printer on another machine: an entry with `rm=` that machine's
  name and `rp=` its printer's name, as in the file's last examples.

`lpd`, which prints the jobs, starts at boot. Its errors go to
`/usr/adm/lpd-errs`.

## Network services

`inetd` starts a server when a client connects, for each line in
`/etc/inetd.conf`. As shipped it serves `ftp`, `telnet`, `rsh`,
`rlogin` and `finger`. To turn a service on or off, remove or add the
`#` before its line, then have `inetd` read the file again:

```sh
ps ax | grep inetd      # its process number, such as 52
kill -HUP 52
```

`/etc/hosts.allow` says which clients may use the servers that `inetd`
starts through `tcpd`. As shipped, everyone may. To accept one network
only, change its last line to, for example, `ALL: LOCAL 192.168.0.`

These start at boot when `/etc/rc.conf` sets them to `YES`:

| Variable | Server |
|---|---|
| `named` | the name server; it needs `/etc/named.boot`, and there are examples in `/usr/src/usr.sbin/named/master` |
| `rwhod` | who is logged in, for `rwho` and `ruptime` |
| `routed` | routes, from the network's other routers |
| `timed`, `ntpd` | the clock, from other machines |
| `sendmail` | mail from other machines ([mail](#mail)) |

## UUCP

Which systems UUCP calls, and how, is set in `/etc/uucp`. The files
there are upstream's, and their examples are meant to be replaced:

```
L.sys		each system: its name, when to call, and how: TCP, a
		direct line (DIR) or a modem (ACU), and what to say to log in
L-devices	the lines and modems: a Hayes modem on tty01, COM2, which
		tip and cu use too, is ACU tty01 unused 2400 hayestone
USERFILE	which files each login and system may read and write; as
		shipped, everyone /usr/spool/uucppublic alone
L.cmds		what another system may run here: rmail, who, uucp, uucico
```

A system that calls this one logs in as a user of its own, whose shell
is `/usr/sbin/uucico`:
`Uname:...:/usr/spool/uucppublic:/usr/sbin/uucico` in `master.passwd`.
It logs in on a serial line through `getty` and `login`, or by TCP
through `uucpd`. `inetd` starts `uucpd` when the `uucpd` line of
`/etc/inetd.conf` is not commented out. As in upstream's file, the line
is commented out.

```
uucp -r file 'sys!~/file'	queue a file for sys's uucppublic
echo hi | uux - 'sys!rmail' user	a letter, by sys's rmail
/usr/sbin/uucico -r1 -ssys	call sys now and do what is queued
uusnap; uuq -l; uulog -ssys	what is queued, and what was done
```

## Disk quotas

The kernel has upstream's quotas, which come from Melbourne. For each
user on each file system that has a quota file, there is a soft and a
hard limit on the kilobytes the user's files may hold, and on how many
files the user may have. A file system has quotas when `/etc/fstab` says
`rq` for it where it would otherwise say `rw`:

```
/dev/wd0d	/home	ufs	rq		1	2
```

At each start, `/etc/rc` has `quotacheck -a` count what each user has on
those file systems, creating the quota file, `quotas` at the top of the
file system, where there is none. Then `quotaon -a` turns their quotas
on, as upstream's `rc` does. After that:

```
edquota quser		quser's limits, in an editor ($EDITOR, or vi)
edquota -p quser a b	a's and b's the same as quser's
quota -v quser		what quser has and may have (anyone, of themselves)
repquota /home		what everyone has there
quotaoff /home		the kernel stops counting there, until quotacheck and quotaon
```

When a process goes past a soft limit, the kernel says so on the
process's terminal and lets it go on up to the hard limit. There a write
or a new file fails with EDQUOT, "Disc quota exceeded". A user over a
soft limit has three warnings. Each login uses one, and `login` has the
kernel print it. With none left, the soft limit acts as a hard
limit until the user is under it again. Root is never stopped. What is
counted is a file's size, as 2.11BSD's kernel counts it, not the blocks
it holds. `quota` and `repquota` show it in kilobytes.

## Crash dumps

To keep the memory dump that a panic leaves:

```sh
mkdir /usr/crash
ln -s /usr/crash /etc/crash
```

At the next boot `savecore` saves the dump and the kernel there
([debugging](debugging.md#crash-dumps)). A dump is as large as memory
plus 384K. To keep space free, put a number of kilobytes in
`/usr/crash/minfree`; `savecore` then saves nothing when less is free.

## What runs by itself

`cron` runs these from `/etc/crontab`, and mails root what each prints:

| When | What |
|---|---|
| every 15 minutes | `atrun`, for jobs queued with `at` |
| hourly | `sendmail -q`, to send mail still queued |
| 00:05 daily | `/usr/adm/daily`: totals the accounting, keeps eight days of the mail and daemon logs, removes old `msgs`, runs each user's `calendar`, lists the mail queue, and cleans UUCP's spool |
| 00:15 Sunday | `/usr/adm/weekly`: keeps four weeks of `messages` and `cron`'s log, and rebuilds `whatis` for `man -k` and the list that `find` searches by name |
| 00:35 on the 1st | `/usr/adm/monthly`: totals each user's login time with `ac -p` and keeps six months of `wtmp` |

Each user can add their own with `crontab -e`.

## Games

`adventure` is set up once:

```sh
cd /usr/games/lib/adventure; make install
```
