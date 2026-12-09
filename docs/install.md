# Installing

How to get 2.11BSD running in 86Box or on a real 286.

| Machine | Method |
|---|---|
| 86Box | [In 86Box](#in-86box) |
| Adaptec AHA-1540/1542 with a SCSI disk, ZuluSCSI or BlueSCSI | [On a SCSI disk](#on-a-scsi-disk) |
| NE1000/NE2000 network card, any disk | [Over the network](#over-the-network) |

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

Requires an NE1000/NE2000 or clone, 2 MB of RAM or more (tested with
2 MB and 4 MB), and Internet access. Takes up to 45 minutes on a 10 MHz
286.

Have three addresses ready: one for this machine, your router's, and
your DNS server's (often the router's).

1. Put the install diskette where the machine boots from:
   - a diskette: write `2.11BSD-286-VERSION-install-1.44.img` or
     `-install-1.2.img` to it with a raw image writer, such as `dd` or
     RawWrite;
   - a Gotek: copy the image to its USB stick;
   - a PicoMEM: copy it to the `FLOPPY` folder of its SD card, renamed
     to 13 characters or fewer before `.img`, such as `bsd286.img`.
2. Boot from it, and type `install` at the `#` prompt.
3. Answer its questions. Enter takes the default in brackets.
   - The disk is `wd0` for IDE or `sd0` for SCSI.
   - [Partitioning a disk](#partitioning-a-disk) explains swap and the
     sources partition.
   - Nothing is erased until you answer `y` to `Write this label`.
4. At the end it asks for a password for root. Type it twice; it does
   not show.
5. When it prints `Done`, remove the diskette and type `reboot`.
6. Continue with [After installing](#after-installing).

The system's own messages, such as `lo swap` and `no disk label`, can
appear among the questions. They are harmless. If `install` stops with
an error, type `install` again. It offers your answers as the
defaults.

### By hand

The same install with 2.11BSD's own commands, typed at the diskette's
`#` prompt. For a SCSI disk, type `sd0` wherever they say `wd0`, and
change `wd0` to `sd0` in `/mnt/etc/fstab` before `umount`.

```
partition wd0                                # divide the disk
newfs wd0a                                   # make the root file system
mount /dev/wd0a /mnt                         # attach it at /mnt
ifconfig ne0 inet 192.168.1.50 netmask 255.255.255.0 up
route add default 192.168.1.1 1              # the router, 1 hop away
echo nameserver 192.168.1.1 > /etc/resolv.conf
pkg -r /mnt install base                     # download the system onto it
chroot /mnt sh -c "cd /dev; sh MAKEDEV all"  # make its device files
netsetup /mnt                                # its name and addresses
chroot /mnt passwd root                      # root's password
umount /mnt
fsck /dev/rwd0a                              # check it
disklabel -B wd0                             # make the disk bootable
reboot
```

To add the sources, run `pkg -r /mnt install src` before `umount`.

From a dump on diskettes instead, made on a running system with
`dump 0Bf 1440 /dev/rfl0 /dev/rwd0a`: after `newfs`, run
`restor rf /dev/rfl0 /dev/rwd0a`, then the last three lines. Once the
new system is up, run `netsetup`.

## Partitioning a disk

The partitions are kept in the disk's label. Partitioning erases the
disk. `install` runs `partition`; run it yourself to label another
disk. To share a disk with another operating system through the PC
partition table, see [PC partitions](disks.md#pc-partitions).

1. Run `partition` with the disk's name: `wd0` for IDE, `sd0` for
   SCSI, or `wd1`/`sd1` for a second disk.

   ```
   partition wd0
   ```

2. Answer its two questions. Press Enter for the default in brackets.
   - Swap: where programs go when memory is full, 1 to 32 MB. 16 MB
     is enough.
   - Sources partition: 0 puts the sources on the root. A partition of
     their own, 64 MB or more, keeps a big build from filling the
     root.
3. Check the partitions it shows, and type `y`. It prints
   `wd0: labeled`.

The root, `a`, gets the rest of the disk. Swap is `b`, the sources are
`d`, and `c` is the whole disk. For other layouts, use `disklabel`
([disklabel(8)](../usr/src/bin/disklabel/disklabel.8), or
`man 8 disklabel` on a running system).

## After installing

1. Installed from the image: set a root password with `passwd root`.
   Until you do, root can log in over telnet without one.
2. Installed from the image on a real machine: run `netsetup`, answer
   its questions about the machine's name and addresses, then
   `reboot`.
3. Install updates with `pkg upgrade` ([pkg](pkg.md)).
4. Installed over the network, the system has none of its optional
   parts, such as `games`, `news` and the editor `ve`. `pkg search`
   lists them, and `pkg install games` adds one.
5. Before powering off, run `halt` and wait for `halting`.

## Testing the memory

1. Start the machine from the install diskette, or from its disk.
2. At the `:` prompt, type `memtest`.
3. Let it run a pass or two. A pass over 4 MB takes about 5 minutes on
   a 10 MHz 286, and over 14 MB about 12.
4. It lists each error with its address. Press Esc to restart the
   machine.
