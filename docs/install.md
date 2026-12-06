# Installing

How to get 2.11BSD running in 86Box or on a real 286.

| Machine | Method |
|---|---|
| 86Box | [In 86Box](#in-86box) |
| Adaptec AHA-1540/1542 with a SCSI disk, ZuluSCSI or BlueSCSI | [On a SCSI disk](#on-a-scsi-disk) |
| NE1000/NE2000 network card, any disk | [Over the network](#over-the-network) |
| No network card, but another machine running the system (untested past one diskette) | [From a dump](#from-a-dump) |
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

The commands are for an IDE disk, `wd0`. For a SCSI disk, type `sd0`
wherever they say `wd0`.

1. Put the install diskette where the machine boots from:
   - a diskette: write `2.11BSD-286-VERSION-install-1.44.img` or
     `-install-1.2.img` to it with a raw image writer, such as `dd` or
     RawWrite;
   - a Gotek: copy the image to its USB stick;
   - a PicoMEM: copy it to the `FLOPPY` folder of its SD card, renamed
     to 13 characters or fewer before `.img`, such as `bsd286.img`.
2. Boot from it. A small system starts in memory, with a `#` prompt.
3. [Partition the disk](#partitioning-a-disk).
4. Make the root file system, and attach it at `/mnt`:

   ```
   newfs wd0a
   mount /dev/wd0a /mnt
   ```

5. Connect to the network, with your own addresses:

   ```
   ifconfig ne0 inet 192.168.1.50 netmask 255.255.255.0 up   # this machine
   route add default 192.168.1.1 1     # the router; 1 is how many hops away it is
   echo nameserver 192.168.1.1 > /etc/resolv.conf            # the DNS server
   ```

6. Download the system onto the disk, and make its device files:

   ```
   pkg -r /mnt install -x '^base-' '^pkg$'
   chroot /mnt /bin/sh -c "cd /dev; sh MAKEDEV all"
   ```

   A `lo swap` message while `pkg` runs is harmless.

7. Give the new system a name and the same network settings. Type the
   three lines after `cat`, then Ctrl-D:

   ```
   cat >> /mnt/etc/rc.conf
   hostname=pc286.example.com
   address=192.168.1.50
   gateway=192.168.1.1
   ```

   ```
   echo '192.168.1.50 pc286.example.com pc286' >> /mnt/etc/hosts
   cp /etc/resolv.conf /mnt/etc/resolv.conf
   ```

8. Optional: the sources, on partition `d`:

   ```
   newfs wd0d
   mount /dev/wd0d /mnt/usr/src
   pkg -r /mnt install -x '^src-'
   umount /mnt/usr/src
   fsck /dev/rwd0d
   echo '/dev/wd0d /usr/src ufs rw 1 2' >> /mnt/etc/fstab
   ```

9. SCSI disk only: the new system's `/etc/fstab`, its list of file
   systems to attach, names `wd0`. Make it `sd0`:

   ```
   sed s/wd0/sd0/ /mnt/etc/fstab > /tmp/fstab; cp /tmp/fstab /mnt/etc/fstab
   ```

10. Detach the disk, check it, make it bootable, and restart:

    ```
    umount /mnt
    fsck /dev/rwd0a
    disklabel -B wd0
    reboot
    ```

11. Continue with [After installing](#after-installing).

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

The partitions are kept in the disk's label. The system takes the whole
disk and erases what is on it. To share a disk with another operating
system through the PC partition table, see
[PC partitions](disks.md#pc-partitions).
Use `wd0` for IDE, `sd0` for SCSI, or `wd1`/`sd1` for a second disk.

1. Save the disk's label to a file, and look at it:

   ```
   disklabel wd0 > /tmp/label
   cat /tmp/label
   ```

   A new disk has no label yet, so the system shows it as one
   partition, `a`, the whole disk. The first number on the `a:` line is
   the disk's size in 512-byte sectors: 1048576 for 512 MB.

2. Choose the partitions, in sectors (2048 sectors = 1 MB). For a
   512 MB disk:

   | Partition | Use | Size | Offset |
   |---|---|---|---|
   | `a` | root: the main file system, 64 MB or more | 131072 | 0 |
   | `b` | swap: where programs go when memory is full | 32768 | 131072 |
   | `c` | the whole disk | 1048576 | 0 |
   | `d` | sources (optional), 64 MB or more | 131072 | 163840 |

   Each partition starts where the one before it ends. `c` is always
   the whole disk.

3. Put your partitions in the file, in place of the ones at its end.
   On the install diskette the editor is `ed`:

   ```
   ed /tmp/label
   /partitions:/,$d
   a
   4 partitions:
     a: 131072 0 2.11BSD 1024 1024
     b: 32768 131072 swap
     c: 1048576 0 unused 0 0
     d: 131072 163840 2.11BSD 1024 1024
   .
   w
   q
   ```

   `/partitions:/,$d` deletes the old partitions, from the
   `partitions:` line to the end. `a` adds the lines typed after it,
   up to a line of just `.`. `w` writes the file, and `q` quits. `ed`
   prints `?` for a line it does not understand. Without `d`, type
   `3 partitions:` and leave out its line. On a running system,
   `vi /tmp/label` does the same.

4. Write the label, and check it:

   ```
   disklabel -W wd0                 # allow the label to be written
   disklabel -R -r wd0 /tmp/label   # write it
   disklabel -N wd0                 # protect it again
   disklabel wd0                    # shows your partitions
   ```

## After installing

1. Set a root password: `passwd root`. Until you do, root can log in
   over telnet without one.
2. Installed from the image or a dump on a real machine: set its name
   and network address in `/etc/rc.conf` (`vi /etc/rc.conf`):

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
