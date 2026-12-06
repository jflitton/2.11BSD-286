# Installing

| Machine | Method |
|---|---|
| 86Box | [In 86Box](#in-86box) |
| Adaptec AHA-1540/1542 with a SCSI disk, ZuluSCSI or BlueSCSI | [On a SCSI disk](#on-a-scsi-disk) |
| NE1000/NE2000 network card, any disk | [Over the network](#over-the-network) |
| No network card | [From a dump](#from-a-dump) |
| Running system with a second disk | [Another disk](#another-disk) |

Download the zip and install diskettes from
[Releases](../../../releases).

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
2. Boot from it.
3. [Partition the disk](#partitioning-a-disk).
4. Run, with your network's addresses:

   ```
   newfs wd0a
   mount /dev/wd0a /mnt
   ifconfig ne0 inet 192.168.1.50 netmask 255.255.255.0 up
   route add default 192.168.1.1 1
   echo nameserver 192.168.1.1 > /etc/resolv.conf
   pkg -r /mnt install -x '^base-' '^pkg$'
   chroot /mnt /bin/sh -c "cd /dev; sh MAKEDEV all"
   umount /mnt
   fsck /dev/rwd0a
   disklabel -B wd0
   reboot
   ```

5. Continue with [After installing](#after-installing).

Notes:

- SCSI disk: use `sd0` instead of `wd0`, and before `umount` run
  `sed s/wd0/sd0/ /mnt/etc/fstab > /tmp/f; cp /tmp/f /mnt/etc/fstab`.
- Sources: before `umount` run `newfs wd0d`,
  `mount /dev/wd0d /mnt/usr/src` and `pkg -r /mnt install -x '^src-'`,
  then add a `/usr/src` line to `/mnt/etc/fstab`.
- A `lo swap` message when `pkg` starts is harmless.

## From a dump

Untested with a dump spanning more than one diskette.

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
   newfs wd0a
   restor rf /dev/rfl0 /dev/rwd0a
   fsck /dev/rwd0a
   disklabel -B wd0
   reboot
   ```

5. Continue with [After installing](#after-installing).

## Another disk

As root on a running system, [partition](#partitioning-a-disk) the second
disk (`wd1` or `sd1`), then run:

```sh
newfs wd1a
dump 0f - /dev/rwd0a | restor rf - /dev/rwd1a
fsck -y /dev/rwd1a
disklabel -B wd1

newfs wd1d                      # the sources
mount /dev/wd1d /mnt
cd /usr/src; tar cf - . | (cd /mnt; tar xpf -)
cd /; umount /mnt
fsck -y /dev/rwd1d
```

Takes about 20 minutes on a 10 MHz 286. If the disk will boot as
`sd0`, change `wd0` to `sd0` in its `/etc/fstab`.

## Partitioning a disk

Used by [Over the network](#over-the-network),
[From a dump](#from-a-dump) and [Another disk](#another-disk). Examples
use `wd0` (IDE). Use `sd0` for SCSI, or `wd1`/`sd1` for a second disk.

The system takes the whole disk and erases what is on it. To share a
disk with another operating system, see
[Whose disk it is](disks.md#whose-disk-it-is).

1. Find the disk's size: run `disklabel wd0`. On a disk with no label,
   the first number on the `a:` line is the whole disk, in 512-byte
   sectors.
2. Choose the partitions, in sectors (2048 sectors = 1 MB). `a` starts
   at 0, `b` where `a` ends, and `d` where `b` ends.

   | Partition | Use | Size in sectors |
   |---|---|---|
   | `a` | root | 65536 (32 MB) or more, and room for the root you dump |
   | `b` | swap | 32768 (16 MB) |
   | `c` | the whole disk | the disk's size, at offset 0 |
   | `d` | sources (optional) | 128000 (62.5 MB) or more |

3. Write the label, with your numbers. For a disk of 272000 sectors:

   ```
   disklabel wd0 | sed '/^[0-9]* partitions:/,$d' > /tmp/label
   echo '4 partitions:' >> /tmp/label
   echo ' a: 96000 0 2.11BSD 1024 1024' >> /tmp/label
   echo ' b: 32768 96000 swap' >> /tmp/label
   echo ' c: 272000 0 unused 0 0' >> /tmp/label
   echo ' d: 128000 128768 2.11BSD 1024 1024' >> /tmp/label
   disklabel -W wd0
   disklabel -R -r wd0 /tmp/label
   disklabel -N wd0
   ```

   Each line is `letter: size offset type`; copy the endings as shown.
   Without `d`, write `3 partitions:` and leave out its line.

## After installing

1. Set a root password: `passwd root`. Until you do, root can log in
   over telnet without one.
2. On a real machine, set the hostname and IP address in
   `/etc/rc.conf`, the hostname in `/etc/hosts`, and the DNS server in
   `/etc/resolv.conf`, then `reboot`.
3. Install updates with `pkg upgrade` ([pkg](pkg.md)).
4. Before powering off, run `halt` and wait for `halting`.
