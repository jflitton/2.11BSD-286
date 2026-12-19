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

A user can choose another zone: `setenv TZ US/Eastern` in `.cshrc`.

## Date and time

```sh
date 2612181530             # 18 December 2026, 15:30: year, month, day, hour, minute
```

`date` sets the PC's own clock too, so the machine keeps the time while
it is off. The system keeps the PC's clock in universal time (UTC), so
DOS on the same machine shows UTC.

To have the clock set from the Internet each time the system starts, run
`netsetup` and answer `y` to its last question. The time comes from
`pool.ntp.org`; `ntpdatehosts` in `/etc/rc.conf` names other servers.

When the PC's clock battery is flat, the system says `clock: N days
behind root, using root's time` as it starts, and carries on from the
time it last ran. Set the date, or let the Internet set it.

## Terminals

The display and keyboard are four terminals: Alt-F1 to Alt-F4 choose
one. `/etc/ttys` runs a login on each, and on COM1 (`/dev/tty00`).
`man 4 cons` says what each key sends.

- **A terminal on COM2.** COM2 (`/dev/tty01`) is off as shipped, for
  `tip` to call out on. To log in on COM2, change `off` to `on` in
  COM2's line in `/etc/ttys`, then run `kill -HUP 1`.
- **A machine with no display.** Make COM1 the console, so the kernel's
  messages and the single-user shell go there, and turn `tty00` off in
  `/etc/ttys` so two logins do not share the port:

  ```sh
  rm /dev/console; mknod /dev/console c 10 0
  ```

- **The display going off.** The display goes off after `screen_off`
  seconds with no key pressed, 600 as shipped, set in `/etc/rc.conf`; 0
  keeps the display on. Shift turns the display on without typing
  anything.
- **The mouse.** A PS/2 mouse works by itself: `/etc/rc` starts `moused`
  when the kernel finds a PS/2 mouse. For a serial mouse, set `mouse` in
  `/etc/rc.conf` to the mouse's port, `tty00` or `tty01` for COM1 or
  COM2, and turn that port's line in `/etc/ttys` off. `mouse=NO` turns
  the mouse off. `mouseflags="-a 2"` makes the pointer move twice as
  fast. `moused` shows a pointer on the screens once the mouse moves.
  Drag with the left button, or click the left button twice for a word
  or three times for a line, to copy; the right button pastes
  (moused(8)).
- **Backspace.** Backspace erases only if the user's `.login` or
  `.profile` says so, as root's and those made by `adduser` do:
  `stty dec` and, on the screens, `stty erase ^H`. A terminal emulator
  over `telnet` sends DEL, which erases already.

## Mail

Mail between users of the same machine works as installed.

- To send mail to other machines, change `RELAY.EXAMPLE.COM`, in the
  line `DARELAY.EXAMPLE.COM` of `/etc/sendmail.cf`, to your mail
  relay's name.
- To receive mail from other machines by SMTP, set `sendmail=YES` in
  `/etc/rc.conf` and reboot. The `sendmail` daemon holds over 100K of
  memory while it waits.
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
  set `lp` to the port, such as `/dev/tty01` for COM2, and `br` to the
  port's speed. The port must be `off` in `/etc/ttys`, as COM2 is
  shipped.
- A printer on another machine: an entry with `rm=` that machine's name
  and `rp=` the printer's name on that machine, as in `/etc/printcap`'s
  last examples.

`lpd`, which prints the jobs, starts at boot when `/etc/rc.conf` sets
`lpd=YES`; `lpd` is off as shipped. `lpd`'s errors go to
`/usr/adm/lpd-errs`.

## Network services

`inetd` starts a server when a client connects, for each line in
`/etc/inetd.conf`. As shipped it serves only `ftp` and `telnet`; `rsh`,
`rlogin`, `finger` and the rest have lines ready to turn on. To turn a
service on or off, remove or add the `#` before its line, then have
`inetd` read the file again:

```sh
ps ax | grep inetd      # its process number, such as 52
kill -HUP 52
```

`/etc/hosts.allow` says which clients may use the servers that `inetd`
starts through `tcpd`. As shipped, everyone may. To accept one network
only, change `/etc/hosts.allow`'s last line to, for example,
`ALL: LOCAL 192.168.0.`

These start at boot when `/etc/rc.conf` sets them to `YES`:

| Variable | Server |
|---|---|
| `named` | the name server; it needs `/etc/named.boot`, and there are examples in `/usr/src/usr.sbin/named/master` |
| `rwhod` | who is logged in, for `rwho` and `ruptime` |
| `routed` | routes, from the network's other routers |
| `timed`, `ntpd` | the clock, from other machines |
| `sendmail` | mail from other machines ([mail](#mail)) |
| `lpd` | the printer spooler ([printers](#printers)) |
| `accounting` | a record of each command as it ends, for `lastcomm` and `sa` |

## Running commands as root

`sudo` runs a command as root. It asks for your own password, not
root's. Members of group `wheel` may use it, as they may use `su`.

To let a user use `sudo`:

- A new user: answer `wheel` when `adduser` asks for other groups.
- A user who already exists: in `/etc/group`, add the user's name to
  the end of the `wheel` line, after a comma, as in
  `wheel:*:0:root,jim`.

Then type `sudo` before a command, as in `sudo halt`. After you give
your password, `sudo` does not ask again on that terminal for 5
minutes. `sudo -k` makes it ask the next time.

`/etc/sudoers` says who may run what, and as whom (`man sudoers`).
Change it only with `visudo`, which edits a copy and checks it before
putting it in place. `sudo` logs each command it runs, and each it
refuses, in `/usr/adm/authlog`, which only root can read.

## Fetching from the web

`wget` fetches files over HTTP and FTP. Install it with
`pkg install wget`. `wget` has no HTTPS. To reach HTTPS sites, run a
proxy made for old computers, such as WebOne, on another machine. Then
in `/etc/wgetrc`, remove the `#` before this line and change the address
to the proxy's:

```sh
http_proxy = http://192.168.0.10:8080/
```

`wget https://...` then fetches through the proxy ([wget's
notes](../usr/src/local/wget/README.286)).

## The Ethernet card

The system works with an NE1000, NE2000 or clone (`ne0`), a 3Com 3C503
(`ec0`) or a 3Com 3C509 (`ep0`). `netsetup` finds the card the machine
has and names the card's driver in `/etc/rc.conf`. A 3C503 needs its
shared memory turned on with its jumpers.

`netsetup` also asks whether the machine gets its address by DHCP, from
the network's router. If so, `/etc/rc.conf` has `address=dhcp`, and
`dhclient` asks the router for the address, the default route and the
name servers each time the system starts. `ifconfig ne0` shows the
address the machine got. To give the machine a fixed address instead,
run `netsetup` again and answer `n`
([dhclient(8)](../usr/src/sbin/dhclient/dhclient.8)).

A kernel can leave out the drivers for cards the machine does not
have, which saves 1K to 3K of memory each: set their counts, `NEP`,
`NEC` and `NNE`, to 0 in `/usr/src/sys/conf/PC`, and build the kernel
([building on the 286](building-on-the-286.md#the-kernel)).

## SLIP

To carry IP over a serial line to one other machine, set these in
`/etc/rc.conf`, set the port `off` in `/etc/ttys`, and reboot:

```sh
slline=tty01            # the port: COM2
slspeed=9600
sladdress=192.168.1.1   # this end
sldest=192.168.1.2      # the other end
```

The other end can be any SLIP of the period, without header
compression. Above 9600, a port without a FIFO loses characters
([the network](network.md#slip)).

## UUCP

UUCP is the `uucp` package: `pkg install uucp` adds it. Which systems
UUCP calls, and how, is set in `/etc/uucp`. The files in `/etc/uucp` are
upstream's, and their examples are meant to be replaced:

```
L.sys		each system: its name, when to call, and how: TCP, a
		direct line (DIR) or a modem (ACU), and what to say to log in
L-devices	the lines and modems: a Hayes modem on tty01, COM2, which
		tip and cu use too, is ACU tty01 unused 2400 hayestone
USERFILE	which files each login and system may read and write; as
		shipped, everyone /usr/spool/uucppublic alone
L.cmds		what another system may run here: rmail, who, uucp, uucico
```

A system that calls this system logs in with a login of its own, whose
shell is `/usr/sbin/uucico`:
`Uname:...:/usr/spool/uucppublic:/usr/sbin/uucico` in `master.passwd`.
The calling system logs in on a serial line through `getty` and `login`,
or by TCP through `uucpd`. `inetd` starts `uucpd` when the `uucpd` line
of `/etc/inetd.conf` is not commented out. As in upstream's file, the
line is commented out.

```
uucp -r file 'sys!~/file'	queue a file for sys's uucppublic
echo hi | uux - 'sys!rmail' user	a letter, by sys's rmail
/usr/sbin/uucico -r1 -ssys	call sys now and do what is queued
uusnap; uuq -l; uulog -ssys	what is queued, and what was done
```

## Disk quotas

The system has upstream's quotas, which come from Melbourne. The kernel
as shipped leaves quotas out: quotas take 9.5K of the kernel's code, 9K
of memory, and room in the kernel's data segment, and a machine with one
user has no use for them. To have quotas, change `QUOTA` to `YES` in
`/usr/src/sys/conf/PC` and build the kernel ([the
kernel](building-on-the-286.md#the-kernel)). For each user on each file
system that has a quota file, there is a soft and a hard limit on the
kilobytes the user's files may hold, and on how many files the user may
have. A file system has quotas when `/etc/fstab` says `rq` for it where
it would otherwise say `rw`:

```
/dev/wd0d	/home	ufs	rq		1	2
```

At each start, if `/etc/fstab` marks any file system `rq`, `/etc/rc` has
`quotacheck -a` count what each user has on those file systems, creating
the quota file, `quotas` at the top of the file system, where there is
none. Then `quotaon -a` turns their quotas on, as upstream's `rc` does.
After that:

```
edquota quser		quser's limits, in an editor ($EDITOR, or vi)
edquota -p quser a b	a's and b's the same as quser's
quota -v quser		what quser has and may have (anyone, of themselves)
repquota /home		what everyone has there
quotaoff /home		the kernel stops counting there, until quotacheck and quotaon
```

When a process goes past a soft limit, the kernel says so on the
process's terminal and lets the process go on up to the hard limit.
There a write or a new file fails with EDQUOT, "Disc quota exceeded". A
user over a soft limit has three warnings. Each login uses one, and
`login` has the kernel print the warning. With none left, the soft limit
acts as a hard limit until the user is under the soft limit again. Root
is never stopped. What is counted is a file's size, as 2.11BSD's kernel
counts it, not the blocks the file holds. `quota` and `repquota` show
the counted size in kilobytes.

## The 287

The kernel as shipped uses the machine's 287 if there is one, and
emulates the 287 if not ([processes](processes.md#the-287)). Two lines
in `/usr/src/sys/conf/PC` change that:

- `FPSIM NO` leaves the emulator out, which saves 16K of the kernel's
  code. On a machine without a 287, a program that uses floating point
  then gets `SIGFPE`. `awk` is such a program, and `MAKEDEV` uses `awk`.
- `NNPX 0` leaves the 287's driver out, so the kernel emulates the 287
  on a machine that has one: to see what a program does without a 287.

Then build the kernel
([the kernel](building-on-the-286.md#the-kernel)).

## Crash dumps

To keep the memory dump that a panic leaves:

```sh
mkdir /usr/crash
ln -s /usr/crash /etc/crash
```

At the next boot `savecore` saves the dump and the kernel in
`/usr/crash` ([debugging](debugging.md#crash-dumps)). A dump is as large
as memory plus 384K. To keep space free, put a number of kilobytes in
`/usr/crash/minfree`; `savecore` then saves nothing when less is free.

## A boot diskette

A diskette that starts the system on the hard disk, when the hard disk
will not start the system itself. On a 1.44 MB or 1.2 MB diskette:

```sh
flformat /dev/rfl0
newfs /dev/rfl0
mount /dev/fl0 /mnt
cp /boot /unix /mnt
umount /mnt
dd if=/mdec/fluboot of=/dev/rfl0 count=1
```

At the boot diskette's `:` prompt, Enter starts the diskette's kernel
with its root on the first IDE, MFM or RLL disk, `wd(0,0)`. For a SCSI
disk, type `sd(0,0)unix`. The two numbers are the drive and the
partition, counted from 0: `sd(0,3)unix` puts the root on the first SCSI
disk's partition `d`. The boot diskette does not remember what was
typed, so type the device at every boot
([booting](boot.md#from-a-diskette-with-a-file-system)).

## What runs by itself

`cron` runs these from `/etc/crontab`, and mails root what each prints:

| When | What |
|---|---|
| every 15 minutes | `atrun`, for jobs queued with `at` |
| hourly | `sendmail -q`, to send mail still queued |
| 00:05 daily | `/usr/adm/daily`: totals the accounting if it is on, keeps eight days of the mail and daemon logs, removes old `msgs`, runs each user's `calendar`, lists the mail queue, and cleans UUCP's spool if `uucp` is installed |
| 00:15 Sunday | `/usr/adm/weekly`: keeps four weeks of `messages` and `cron`'s log, and rebuilds `whatis` for `man -k` and the list that `find` searches by name |
| 00:35 on the 1st | `/usr/adm/monthly`: totals each user's login time with `ac -p` and keeps six months of `wtmp` |

Each user can add their own jobs with `crontab -e`.

## Games

`adventure` is set up once:

```sh
cd /usr/games/lib/adventure; make install
```
