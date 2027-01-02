# Configuring the system

This page explains how to set up an installed system: its time zone,
terminals, mail, printers, network services and more. The system's name
and network address are covered in
[installing](install.md#after-installing). Do each step here as root.

## Time zone

Choose a zone from the list, and make it the system's:

```sh
ls /usr/share/zoneinfo      # the zones, such as US/Pacific
zic -l US/Pacific           # make it the system's zone
date                        # check
```

A user who wants a different zone can put `setenv TZ US/Eastern`, for
example, in their `.cshrc`.

## Date and time

Set the date and time with `date`:

```sh
date 2612181530             # 18 December 2026, 15:30: year, month, day, hour, minute
```

`date` sets the PC's own clock too, so the machine keeps the time while
it is off. The system keeps the PC's clock in universal time (UTC), so
DOS on the same machine shows UTC.

To have the clock set from the Internet each time the system starts, run
`netsetup` and answer `y` to its last question. The time comes from
`pool.ntp.org`. To use other servers, name them in `ntpdatehosts` in
`/etc/rc.conf`.

If the PC's clock battery is flat, the system says `clock N days behind
root` as it starts, and carries on from the time its disk was last
written. Set the date with `date`, or let the Internet set it.

## Terminals

The display and keyboard act as four terminals, and Alt-F1 to Alt-F4
switch between them. `/etc/ttys` lists the terminals that people can log
in on. As shipped, these are the four screens and COM1 (`/dev/tty00`).
`man 4 cons` says what each key sends.

### A terminal on COM2

As shipped, logins on COM2 (`/dev/tty01`) are off, so that `tip` can use
the port to call out. To log in on COM2, change `off` to `on` in COM2's
line in `/etc/ttys`, then run `kill -HUP 1`.

### A machine with no display

Connect a terminal to COM1, the first serial port, or another computer
that runs a terminal program, at 9600 bits a second with 8 data bits, no
parity and 1 stop bit.

If the machine has no display adapter, COM1 is its console and there is
nothing to set. The system can't tell whether a monitor is connected. So
if the machine has an adapter, which may be part of the machine itself,
the console is on the screen until you move it. For one start, type
`unix -h` at the `:` prompt that `/boot` shows. To keep the console on
COM1, make `/dev/console` that port's device:

```sh
rm /dev/console; mknod /dev/console c 10 0
```

The screens on Alt-F2 to Alt-F4 still have a login.

### Turning the display off when idle

The display goes off when no key has been pressed for 600 seconds. To
change the time, set `screen_off` in `/etc/rc.conf` to another number of
seconds, or to 0 to keep the display on. Press Shift to turn the display
back on without typing anything.

### The mouse

A PS/2 mouse works by itself, because `/etc/rc` starts `moused` when the
kernel finds one. For a serial mouse, set `mouse` in `/etc/rc.conf` to
the port the mouse is on, `tty00` for COM1 or `tty01` for COM2, and turn
that port's line in `/etc/ttys` off.

The pointer appears on the screens once you move the mouse. To copy text,
drag with the left button, or click it twice for a word or three times
for a line. The right button pastes.

To make the pointer move twice as fast, set `mouseflags="-a 2"` in
`/etc/rc.conf`. To turn the mouse off, set `mouse=NO`. `man 8 moused`
has the details.

### Backspace

The Backspace key erases only if the user's `.login` or `.profile` sets
it up, with `stty dec` and, on the screens, `stty erase ^H`. Root's files
and the ones `adduser` makes already do this. A terminal emulator over
`telnet` sends DEL, which erases already.

## Mail

Mail between users of the same machine works as installed.

- To send mail to other machines, edit `/etc/sendmail.cf`. In the line
  `DARELAY.EXAMPLE.COM`, change `RELAY.EXAMPLE.COM` to your mail relay's
  name.
- To receive mail from other machines by SMTP, set `sendmail=YES` in
  `/etc/rc.conf` and reboot. The `sendmail` daemon holds over 100K of
  memory while it waits.
- To change the aliases, edit `/etc/aliases`, then run `newaliases`.
- To forward your own mail, put the address to send it to in
  `~/.forward`.
- To let other machines read their mail here by POP3, remove the `#`
  before the `pop3` line in `/etc/inetd.conf`, add the line
  `pop3 110/tcp` to `/etc/services`, and restart `inetd`
  ([network services](#network-services)).

## Printers

The printer commands are in the package `lp`. If the system has no `lpr`,
add them with `pkg install lp`.

`lpd` is the program that prints the jobs people queue. It is off as
shipped. To start it each time the system starts, set `lpd=YES` in
`/etc/rc.conf` and reboot. If a job doesn't print, look for `lpd`'s
errors in `/usr/adm/lpd-errs`.

The system is set up for a printer on the first parallel port (LPT1,
`/dev/lp0`), which is the `lp` entry in `/etc/printcap`:

```sh
lpr file        # print a file
lpq             # list the queue
lprm 12         # remove job 12
```

For a printer on a serial port, copy the second entry in `/etc/printcap`,
which is commented out. Set its `lp` to the port, such as `/dev/tty01`
for COM2, and its `br` to the port's speed. Logins on the port must be
`off` in `/etc/ttys`, as they are for COM2 as shipped.

For a printer on another machine, add an entry with `rm=` and that
machine's name, and `rp=` and the printer's name on that machine. The
last examples in `/etc/printcap` show how.

## Network services

`inetd` waits for clients, and starts the right server when one connects.
Each line in `/etc/inetd.conf` is one service. As shipped, only `ftp` and
`telnet` are on, and `rsh`, `rlogin`, `finger` and the others have lines
that you can turn on. Remove the `#` before a line to turn the service
on, or add one to turn it off. The servers for `rsh` and `rlogin` are in
the package `rcmds`, so install that first with `pkg install rcmds`. Then
have `inetd` read the file again:

```sh
ps ax | grep inetd      # its process number, such as 52
kill -HUP 52
```

`/etc/hosts.allow` says which clients may use the servers that `inetd`
starts through `tcpd`. As shipped, everyone may. To accept only one
network, change the last line to, for example, `ALL: LOCAL 192.168.0.`

Some servers run all the time instead. Each one starts at boot if its
variable in `/etc/rc.conf` is set to `YES`. Where the table names a
package, install it with `pkg install` first. If you forget, the system
tells you which package to install as it starts. Installing the package
doesn't start the server by itself:

| Variable | Server | Package |
|---|---|---|
| `named` | the name server, which needs `/etc/named.boot` (there are examples in `/usr/src/usr.sbin/named/master`) | `named` |
| `rwhod` | who is logged in, for `rwho` and `ruptime` | `rcmds` |
| `routed` | routes, from the network's other routers | |
| `timed` | the clock, from other machines that run `timed` | |
| `ntpd` | the clock, from the machines in `/etc/ntp.conf` | `ntp` |
| `sendmail` | mail from other machines ([mail](#mail)) | |
| `uweb` | the web server, whose line you add yourself ([serving web pages](#serving-web-pages)) | `uweb` |
| `unfsd` | the NFS server, whose line you add yourself ([sharing directories](#sharing-directories-with-other-machines)) | `unfsd` |
| `lpd` | the printer spooler ([printers](#printers)) | `lp` |
| `accounting` | a record of each command as it ends, for `lastcomm` and `sa` | `acct` |

### Starting your own programs

To run something else each time the system starts, put the commands in
`/etc/rc.local`. The system doesn't have that file until you make it.
`/etc/rc` runs it last, just before the login prompts appear. For
example, this one starts a program of your own and says so on the screen:

```sh
/usr/local/mydaemon
echo started mydaemon > /dev/console
```

If the program doesn't go into the background by itself, put `&` after
its command. Otherwise, the system waits for it to end before anyone can
log in.

Use `/etc/rc.local` rather than editing `/etc/rc`. If you change
`/etc/rc`, `pkg` keeps your version when a new one comes with an upgrade,
so your system doesn't get what is new in it. No package has an
`/etc/rc.local`, so an upgrade leaves yours alone.

A package that isn't part of 2.11BSD can bring a start-up script of its
own, in `/usr/local/etc/rc.d`. Before `/etc/rc.local`, `/etc/rc` runs
each file there whose name ends in `.sh`, in alphabetical order. Leave
those scripts as they are, because an upgrade replaces them. The settings
are in `/etc/rc.conf`, as they are for the system's own servers.

## Running commands as root

`sudo` runs one command as root. It asks for your own password, not
root's. Members of the group `wheel` may use `sudo`, and also `su`.

To add someone to `wheel`:

- If you are making a new account, answer `wheel` when `adduser` asks for
  other groups.
- If the account already exists, edit `/etc/group` and add the user's
  name to the end of the `wheel` line, after a comma, as in
  `wheel:*:0:root,jim`.

That user can then type `sudo` before a command, as in `sudo halt`. After
you give your password, `sudo` does not ask again on that terminal for 5
minutes. `sudo -k` makes it ask the next time.

`/etc/sudoers` says who may run what, and as whom (`man sudoers`).
Change it only with `visudo`, which edits a copy and checks it before
putting it in place. `sudo` logs every command that it runs or refuses in
`/usr/adm/authlog`, which only root can read.

## Fetching from the web

`wget` downloads files over HTTP and FTP. Install it with
`pkg install wget`.

`wget` can't fetch from HTTPS sites by itself. To reach them, run a proxy
made for old computers, such as WebOne, on another machine. Then in
`/etc/wgetrc`, remove the `#` before this line and change the address to
the proxy's:

```sh
http_proxy = http://192.168.0.10:8080/
```

After that, `wget https://...` fetches through the proxy. [wget's
notes](../usr/src/local/wget/README.286) say more.

## Serving web pages

`uweb` is a small web server. Alan Cox wrote it for 2.11BSD on the PDP-11.
Install it with `pkg install uweb`. Then open `/etc/rc.conf` in an editor
and add the line `uweb=YES` at the end, so that it starts each time the
system starts. To start it now, without waiting for that, type this as
root:

```sh
/usr/local/uweb
```

In a browser on another computer, open `http://` and the 286's address,
such as `http://192.168.0.40/`. The page that you see is
`/var/www/docs/index.html`. Replace it with your own, and put your other
pages and pictures beside it or in directories there. Everyone has to be
able to read each file, so if the browser says 403 Forbidden, use `chmod`:

```sh
chmod 644 /var/www/docs/index.html
```

You can also share a directory without writing a page for it. Add the line
`uwebflags=-X` to `/etc/rc.conf` too, and a browser that opens a
directory with no `index.html` gets a list of the files there. Without `-X`
it is told that the page was not found. To keep one directory's list
private, use `chmod o-r` on the directory. Its files can still be fetched
by anyone who knows their names.

`uweb` only sends files. It has no TLS, so an address that begins with
`https://` doesn't work, and it doesn't run programs or take forms. It
records each request in `/usr/adm/daemonlog`. `man uweb` says how to use
another directory or port, and how to stop it.

## Sharing directories with other machines

`unfsd` is an NFS server. With it, a Linux machine, a Mac or another Unix
system can mount a directory of the 286 and use the files there as if they
were its own. The other way round is [below](#using-directories-of-other-machines).

1. Install it with `pkg install unfsd`.
2. In `/etc/exports`, which you make, give each directory a line that says
   who may mount it. This one lets every machine whose address begins with
   `192.168.0.` read and change what is in `/home`:

   ```
   /home 192.168.0.0/24(rw)
   ```

   Without `(rw)`, they can only read.
3. Add the line `unfsd=YES` at the end of `/etc/rc.conf`, so that the
   server starts each time the system starts. To start it now, type these
   as root:

   ```sh
   /usr/local/portmap
   /usr/local/unfsd
   ```

4. Mount the directory on the other machine, with the 286's address in
   place of `192.168.0.40`. On Linux, with the package for NFS clients
   (`nfs-common` on Debian) installed:

   ```sh
   sudo mount -t nfs -o vers=3,nolock 192.168.0.40:/home /mnt
   ```

   On a Mac:

   ```sh
   mkdir /tmp/home
   sudo mount_nfs -o vers=3,tcp,resvport,nolocks 192.168.0.40:/home /tmp/home
   ```

   Beside some files the Mac makes another, such as `._notes` for `notes`.
   It keeps attributes there that 2.11BSD has no place for.

Both systems go by the number of a user, not by the name. `id` shows
yours. If you are user 501 on the Mac and 100 on the 286, the Mac can't
change your files in `/home`. This line in `/etc/exports` has everything
that the Mac does done as user 100 and group 31:

```
/home 192.168.0.12(rw,all_squash,anonuid=100,anongid=31)
```

After you change `/etc/exports`, have `unfsd` read it again:

```sh
kill -HUP `cat /var/run/unfsd.pid`
```

If a mount is refused, `/usr/adm/daemonlog` on the 286 says which machine
asked for which directory. `/usr/local/unfsd -T` checks `/etc/exports` for
mistakes. NFS trusts what the other machine says about its users, so share
directories only on your own network. `man exports` has the rest of the
options, and `man unfsd` says what the server can't do.

## Using directories of other machines

The 286 can mount a directory that another machine shares with NFS, and
use the files there as if they were on its own disk. The other machine can
be running Linux, one of the BSDs, macOS, or 2.11BSD with `unfsd`.

1. Install the NFS client with `pkg install nfs`.
2. Have the other machine share the directory. On Linux, with the package
   for NFS servers (`nfs-kernel-server` on Debian) installed, give it a
   line in `/etc/exports`, with the 286's address in place of
   `192.168.0.40`, and then run `exportfs -ra`:

   ```
   /home/me 192.168.0.40(rw,no_subtree_check)
   ```

3. Mount it on the 286, with the other machine's address in place of
   `192.168.0.12`:

   ```sh
   mkdir -p /net/linux
   mount 192.168.0.12:/home/me /net/linux
   ```

   `umount /net/linux` unmounts it. Use a directory in `/net`, or in
   another directory made for this, rather than one directly in `/`.
   Otherwise, commands such as `pwd` and `ls -l /` can wait for the other
   machine when it is off.

To have the directory mounted each time the system starts, add a line to
`/etc/fstab`:

```
192.168.0.12:/home/me	/net/linux	nfs	rw,bg	0	0
```

With `bg` the system starts without waiting if the other machine is off,
and mounts the directory once that machine is there.

The server goes by the number of a user, not by the name. `id` shows
yours. As root you may have fewer rights there than as yourself, because a
server takes root for a user with no rights unless its line in
`/etc/exports` has `no_root_squash`.

Set-uid programs and device files in the directory work on the 286 too, so
whoever is root on the other machine can become root on yours. If you don't
trust that machine, turn them off with `mount -o nosuid,nodev`, or with
`rw,bg,nosuid,nodev` in `/etc/fstab`.

If the other machine stops answering, programs that use its files wait
until it is back. You can stop such a program with Control-C. `man
mount_nfs` has the options, such as the one that gives up instead, and
says what the client can't do.

## Chatting on IRC

`tinyirc` is a client for IRC, a network of chat channels. Install it with
`pkg install tinyirc`. The machine needs a network connection and a name
server, both of which DHCP sets up.

To connect to Libera.Chat, where most of the BSD channels are, give the
name you want to be known by:

```sh
tinyirc jan
```

Then type `/join ##bsd` to join a channel, and type a line to say it
there. The Up arrow brings back a line you typed before. `/quit` leaves.
`man tinyirc` lists the other commands and the keys.

`tinyirc` has no TLS, so everything it sends can be read on the way,
including a password. Other people on the network can see your login name,
your full name and your machine's address. To show another name instead of
your full name, set `IRCNAME` in the environment first.

A network that accepts only TLS needs a program such as `stunnel` on
another machine, which takes a plain connection and passes it on over TLS.

## The Ethernet card

The system works with an NE1000, NE2000 or clone (`ne0`), a 3Com 3C503
(`ec0`), or a 3Com 3C509 or 3C529 (`ep0`). `netsetup` finds the card the
machine has and names the card's driver in `/etc/rc.conf`. On a 3C503,
turn on the shared memory with the card's jumpers. If `netsetup` finds
no card, `man ne`, `man ec` and `man ep` list the ports and interrupts
each card can be set to.

`netsetup` also asks whether the machine gets its address by DHCP, from
the network's router. If you answer `y`, `netsetup` puts `address=dhcp`
in `/etc/rc.conf`. `dhclient` then asks the router for the address, the
default route and the name servers each time the system starts, and
`ifconfig ne0` shows the address the machine got. To give the machine a
fixed address instead, run `netsetup` again and answer `n`
([dhclient(8)](../usr/src/sbin/dhclient/dhclient.8)).

You can save 1K to 3K of memory for each driver by leaving out the
drivers for cards the machine doesn't have. Set their counts, `NEP` (the
3C509 and 3C529), `NEC` (the 3C503) and `NNE` (the NE1000 and NE2000),
to 0 in `/usr/src/sys/conf/PC`, and build the kernel ([building on the
286](building-on-the-286.md#the-kernel)).

## SLIP

SLIP connects this machine to one other machine over a serial line, and
carries network traffic between them. Set these in `/etc/rc.conf`, set
the port `off` in `/etc/ttys`, and reboot:

```sh
slline=tty01            # the port: COM2
slspeed=9600
sladdress=192.168.1.1   # this end
sldest=192.168.1.2      # the other end
```

The other end can be any SLIP of the period, with header compression
turned off. Keep the speed at 9600, because the serial port loses
characters above that ([the network](network.md#slip)).

## UUCP

UUCP copies files and mail between systems that call each other, over
modems, serial lines or TCP. Add it with `pkg install uucp`. The files in
`/etc/uucp` set which systems UUCP calls, and how. They came with
2.11BSD, and you should replace their examples with your own settings:

| File | What it sets |
|---|---|
| `L.sys` | the systems to call. Each line has a system's name, when to call it, how (by TCP, a direct line (`DIR`) or a modem (`ACU`)), and what to say to log in |
| `L-devices` | the serial lines and modems, which `tip` and `cu` use too. The line for a Hayes modem on COM2 is `ACU tty01 unused 2400 hayestone` |
| `USERFILE` | which files each login and system may read and write. As shipped, everyone may use only `/usr/spool/uucppublic` |
| `L.cmds` | the commands another system may run here. As shipped, these are `rmail`, `who`, `uucp` and `uucico` |

Another system that calls this one needs an account of its own to log in
with. Its shell is `/usr/sbin/uucico`, as in this line of `master.passwd`:
`Uname:...:/usr/spool/uucppublic:/usr/sbin/uucico`.

The calling system logs in on a serial line through `getty` and `login`,
or by TCP through `uucpd`. To accept calls by TCP, remove the `#` before
the `uucpd` line of `/etc/inetd.conf`
([network services](#network-services)).

These commands queue work for another system, here called `sys`, then
call it and show what happened:

```sh
uucp -r file 'sys!~/file'         # queue a file for sys's uucppublic
echo hi | uux - 'sys!rmail' user  # queue a letter to user on sys
/usr/sbin/uucico -r1 -ssys        # call sys now and do what is queued
uusnap; uuq -l                    # show what is queued
uulog -ssys                       # show what was done
```

## Disk quotas

Quotas limit how much disk space each user may take. For each user on a
file system, you can set a soft and a hard limit on the kilobytes their
files may hold, and on how many files they may have.

The kernel as shipped leaves quotas out, because a machine with one user
has no use for them. They take 9.5K of the kernel's code, 9K of memory,
and room in the kernel's data segment. To have quotas, change `QUOTA` to
`YES` in `/usr/src/sys/conf/PC` and build the kernel ([the
kernel](building-on-the-286.md#the-kernel)).

Then choose the file systems that have quotas. In `/etc/fstab`, change
`rw` to `rq` in the line of each one:

```
/dev/wd0d	/home	ufs	rq		1	2
```

Reboot. Each time the system starts, `/etc/rc` runs `quotacheck -a`,
which counts what each user has on those file systems. It keeps the
counts in a file called `quotas` at the top of each file system, and
makes the file if there is none. Then `quotaon -a` turns the quotas on.
After that, use these commands to set and check the limits:

```sh
edquota quser           # edit quser's limits, in $EDITOR or vi
edquota -p quser a b    # give a and b the same limits as quser
quota -v quser          # show what quser has and may have
repquota /home          # show what everyone has on /home
quotaoff /home          # stop counting on /home
```

Users can run `quota -v` to see their own limits. After `quotaoff`, run
`quotacheck` and `quotaon` to start counting again.

When a program goes past a soft limit, the kernel prints a warning on the
program's terminal and lets it go on, up to the hard limit. There a write
or a new file fails with EDQUOT, "Disc quota exceeded".

A user over a soft limit has three warnings. Each login uses one, and
`login` has the kernel print the warning. With none left, the soft limit
acts as a hard limit until the user is under it again. Root is never
stopped.

The kernel counts the size of each file, not the disk blocks it holds.
`quota` and `repquota` show the counted size in kilobytes.

## The 287

The 287 is the math coprocessor. The kernel as shipped uses the machine's
287 if there is one, and emulates it if not
([processes](processes.md#the-287)). Two lines in `/usr/src/sys/conf/PC`
change that:

- `FPSIM NO` leaves the emulator out, which saves 16K of the kernel's
  code. On a machine without a 287, any program that uses floating point
  is then stopped with `SIGFPE`. `awk` is such a program, and `MAKEDEV`
  uses `awk`.
- `NNPX 0` leaves the 287's driver out, so the kernel emulates the 287
  even on a machine that has one. Use this to see what a program does
  without a 287.

After changing either line, build the kernel
([the kernel](building-on-the-286.md#the-kernel)).

## Crash dumps

When the kernel stops with a panic, it writes the machine's memory to the
disk. To keep that dump, so that you can find out what went wrong, make a
directory for it:

```sh
mkdir /usr/crash
ln -s /usr/crash /etc/crash
```

At the next boot after a panic, `savecore` saves the dump and the kernel
in `/usr/crash`. [Debugging](debugging.md#crash-dumps) explains how to
read them.

A dump is as large as memory plus 384K. To keep some of the disk free,
put a number of kilobytes in `/usr/crash/minfree`. `savecore` then saves
nothing when less than that is free.

## A boot diskette

A boot diskette starts the system on the hard disk when the hard disk
can't start by itself. To make one, put a 1.44 MB or 1.2 MB diskette in
the drive and type:

```sh
flformat /dev/rfl0
newfs /dev/rfl0
mount /dev/fl0 /mnt
cp /boot /unix /mnt
umount /mnt
dd if=/mdec/fluboot of=/dev/rfl0 count=1
```

To use the boot diskette, start the machine from it. At its `:` prompt,
press Enter to start the system on the first IDE, MFM or RLL disk. For a
SCSI disk, type `sd(0,0)unix`. The boot diskette does not remember what
you typed, so type the device at every boot.

The two numbers are the drive and the partition, counted from 0. The
default is `wd(0,0)`, and `sd(0,3)unix` uses partition `d` of the first
SCSI disk as the root. The kernel itself always comes from the diskette
([booting](boot.md#from-a-diskette-with-a-file-system)).

## What runs by itself

`cron` runs these jobs from `/etc/crontab`, and mails root what each one
prints:

| When | What |
|---|---|
| every 15 minutes | `atrun`, for jobs queued with `at` |
| hourly | `sendmail -q`, to send mail still queued |
| 00:05 daily | `/usr/adm/daily`, which totals the accounting if it is on, keeps eight days of the mail and daemon logs, removes old `msgs`, runs each user's `calendar`, lists the mail queue, and cleans UUCP's spool if `uucp` is installed |
| 00:15 Sunday | `/usr/adm/weekly`, which keeps four weeks of `messages` and `cron`'s log, and rebuilds `whatis` for `man -k` and the list that `find` searches by name |
| 00:35 on the 1st | `/usr/adm/monthly`, which totals each user's login time with `ac -p` if `acct` is installed, and keeps six months of `wtmp` |

Each user can add their own jobs with `crontab -e`.

## Games

`adventure` has to be set up once before anyone can play it:

```sh
cd /usr/games/lib/adventure; make install
```

Then start the game with `/usr/games/adventure`.
