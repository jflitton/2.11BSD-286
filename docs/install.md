# Installing

How to get 2.11BSD running in 86Box or on a real 286.

| Machine | Method |
|---|---|
| 86Box | [In 86Box](#in-86box) |
| Adaptec AHA-1540/1542 with a SCSI disk, ZuluSCSI or BlueSCSI | [On a SCSI disk](#on-a-scsi-disk) |
| NE1000/NE2000 network card, any disk | [Over the network](#over-the-network) |
| No network card, but another machine running the system | [From a dump](#from-a-dump) |
| A running system and a second disk | [Copying to a second disk](#copying-to-a-second-disk) |

Download the zip and install diskettes from
[Releases](../../../releases).

## Names you'll type

UNIX has no drive letters. Disks and their partitions have names, and
file systems are attached to directories instead.

| Name | What it is |
|---|---|
| `wd0`, `wd1` | the first and second IDE disks |
| `sd0`, `sd1` | the first and second SCSI disks |
| `fl0` | the first diskette drive (A:) |
| `wd0a`, `wd0b`, ... | partitions a, b, ... of `wd0` |
| `/dev/wd0a`, `/dev/rwd0a` | the same partition as a file; the `r` form reads the disk directly ("raw"), as `fsck` and `restor` need |
| `/` | the root file system: the main one, like C: |
| `/mnt` | an empty directory to attach another file system to |
| `root` | the administrator's account |

## In 86Box

1. Install 86Box 6.0 or later, with its ROM set.
2. Unzip `2.11BSD-286-VERSION.zip` into your 86Box machines directory
   and add it, or run `86Box -P 2.11BSD-286-VERSION`.
3. Start it and log in as `root`. For a second session from the host:
   `telnet localhost 2323`.
4. Continue with [After installing](#after-installing).

## On a SCSI disk

Requires an Adaptec AHA-1540/1542.

1. Write `HD0_2.11BSD-286.hda` to a SCSI disk (128 MB or larger,
   ID 0), or copy it to a ZuluSCSI/BlueSCSI SD card.
2. Boot and log in as `root`.
3. Continue with [After installing](#after-installing).

## Over the network

Requires an NE1000/NE2000 or clone, more than 1 MB of RAM (tested with
4 MB), and Internet access. Takes about an hour on a 10 MHz 286.

1. Write `-install-1.44.img` or `-install-1.2.img` to a diskette, or
   copy it to a Gotek USB stick.
2. Boot from it. It starts a small system in memory, with a `#` prompt.
3. [Partition the disk](#partitioning-a-disk).
4. Run, with your network's addresses:

   ```
   newfs wd0a                  # format partition a (like DOS FORMAT)
   mount /dev/wd0a /mnt        # attach it at /mnt
   ifconfig ne0 inet 192.168.1.50 netmask 255.255.255.0 up   # this machine's address
   route add default 192.168.1.1 1                           # the gateway (router)
   echo nameserver 192.168.1.1 > /etc/resolv.conf            # the DNS server
   pkg -r /mnt install -x '^base-' '^pkg$'                   # download the system onto it
   chroot /mnt /bin/sh -c "cd /dev; sh MAKEDEV all"          # create its device files
   umount /mnt                 # detach it
   fsck /dev/rwd0a             # check it (like CHKDSK)
   disklabel -B wd0            # make the disk bootable
   reboot
   ```

5. Continue with [After installing](#after-installing).

Notes:

- SCSI disk: use `sd0` instead of `wd0`. Before `umount`, change
  `wd0` to `sd0` in `/etc/fstab`, the list of file systems attached at
  startup:
  `sed s/wd0/sd0/ /mnt/etc/fstab > /tmp/f; cp /tmp/f /mnt/etc/fstab`.
- Sources: before `umount` run `newfs wd0d`,
  `mount /dev/wd0d /mnt/usr/src` and `pkg -r /mnt install -x '^src-'`,
  then add a `/usr/src` line to `/mnt/etc/fstab`.
- A `lo swap` message when `pkg` starts is harmless.

## From a dump

`dump` backs up a whole file system, and `restor` (2.11BSD's spelling)
puts it back. A full system fills many diskettes, and a dump over more
than one diskette is untested.

On the running system, as root:

1. Make an install diskette (or use the release's):
   `flformat /dev/rfl0; sh /usr/src/sys/i286stand/buildmini fl0`
2. Format each dump diskette with `flformat /dev/rfl0`, then run
   `dump 0Bf 1440 /dev/rfl0 /dev/rwd0a`. It prompts for each new
   diskette.

On the new machine:

3. Boot from the install diskette and
   [partition the disk](#partitioning-a-disk).
4. Insert the first dump diskette and run:

   ```
   newfs wd0a                  # format partition a
   restor rf /dev/rfl0 /dev/rwd0a   # restore the dump onto it
   fsck /dev/rwd0a             # check it
   disklabel -B wd0            # make the disk bootable
   reboot
   ```

5. Continue with [After installing](#after-installing).

## Copying to a second disk

As root on a running system, [partition](#partitioning-a-disk) the
second disk (`wd1` or `sd1`), then run:

```sh
newfs wd1a                      # format its partition a
dump 0f - /dev/rwd0a | restor rf - /dev/rwd1a   # copy this system's root to it
fsck -y /dev/rwd1a              # check it
disklabel -B wd1                # make the disk bootable

newfs wd1d                      # format its partition d, for the sources
mount /dev/wd1d /mnt            # attach it at /mnt
cd /usr/src; tar cf - . | (cd /mnt; tar xpf -)   # copy the sources
cd /; umount /mnt               # detach it
fsck -y /dev/rwd1d              # check it
```

Takes about 20 minutes on a 10 MHz 286. If the disk will boot as
`sd0`, change `wd0` to `sd0` in its `/etc/fstab`.

## Partitioning a disk

The partitions are kept in the disk's label, which `disklabel` writes.
The system takes the whole disk and erases what is on it. To share a
disk with another operating system through the PC partition table, see
[PC partitions](disks.md#pc-partitions).
Use `wd0` for IDE, `sd0` for SCSI, or `wd1`/`sd1` for a second disk.

1. Find the disk's size: run `disklabel wd0`. On a disk with no label,
   the first number on the `a:` line is the whole disk, in 512-byte
   sectors.
2. Choose the partitions, in sectors (2048 sectors = 1 MB). `a` starts
   at 0, `b` where `a` ends, and `d` where `b` ends.

   | Partition | Use | Size in sectors |
   |---|---|---|
   | `a` | root: the main file system | 65536 (32 MB) or more, and room for the root you dump |
   | `b` | swap: where programs go when memory is full | 32768 (16 MB) |
   | `c` | the whole disk | the disk's size, at offset 0 |
   | `d` | sources (optional) | 128000 (62.5 MB) or more |

3. Write the label, with your numbers. For a disk of 272000 sectors:

   ```
   disklabel wd0 | sed '/^[0-9]* partitions:/,$d' > /tmp/label   # the label without its partitions
   echo '4 partitions:' >> /tmp/label                            # then the new ones
   echo ' a: 96000 0 2.11BSD 1024 1024' >> /tmp/label
   echo ' b: 32768 96000 swap' >> /tmp/label
   echo ' c: 272000 0 unused 0 0' >> /tmp/label
   echo ' d: 128000 128768 2.11BSD 1024 1024' >> /tmp/label
   disklabel -W wd0                # allow the label to be written
   disklabel -R -r wd0 /tmp/label  # write it
   disklabel -N wd0                # protect it again
   ```

   Each line is `letter: size offset type`; copy the endings as shown.
   Without `d`, write `3 partitions:` and leave out its line.

## After installing

1. Set a root password: `passwd root`. Until you do, root can log in
   over telnet without one.
2. On a real machine, set its name and network address in
   `/etc/rc.conf` (`vi /etc/rc.conf`):

   ```
   hostname=pc286.example.com
   address=192.168.1.50
   gateway=192.168.1.1
   ```

   Add the name to `/etc/hosts`
   (`192.168.1.50 pc286.example.com pc286`) and your DNS server to
   `/etc/resolv.conf` (`nameserver 192.168.1.1`), then `reboot`.
3. Install updates with `pkg upgrade` ([pkg](pkg.md)).
4. Installed over the network, the system has none of its optional
   parts, such as `games` and `news`: add them with `pkg install games`
   ([the list](pkg-internals.md#the-systems-packages)).
5. Before powering off, run `halt` and wait for `halting`.
