# Installing

How to get 2.11BSD running in 86Box or on a real 286.

| Machine | Method |
|---|---|
| 86Box | [In 86Box](#in-86box) |
| Adaptec AHA-1540/1542 with a SCSI disk, ZuluSCSI or BlueSCSI | [On a SCSI disk](#on-a-scsi-disk) |
| NE1000/NE2000, 3C503 or 3C509 network card, any disk | [Over the network](#over-the-network) |

Download the zip and install diskettes from
[Releases](../../../releases).

## In 86Box

1. Install 86Box 6.0 or later, with its ROM set.
2. Unzip `2.11BSD-286-VERSION.zip` into your 86Box machines directory
   and add the machine, or run `86Box -P 2.11BSD-286-VERSION`.
3. Start the machine and log in as `root`. For a second session from the
   host: `telnet localhost 2323`.
4. Continue with [After installing](#after-installing).

## On a SCSI disk

Requires an Adaptec AHA-1540/1542.

1. Write `HD0_2.11BSD-286.hda` to a SCSI disk (128 MB or larger,
   ID 0), or copy it to a ZuluSCSI/BlueSCSI SD card.
2. Boot and log in as `root`.
3. Continue with [After installing](#after-installing).

## Over the network

Requires an NE1000/NE2000 or clone, a 3Com 3C503 or a 3Com 3C509, 2 MB
of RAM or more (tested with 2 MB and 4 MB; the system uses at most 16
MB), and Internet access. A
3C503 must have its shared memory turned on with its jumpers. Takes up
to an hour.

Most routers give out addresses by DHCP, and then you need none. If
yours does not, have three addresses ready: one for the machine you are
installing, your router's, and your DNS server's (often the router's).

1. Put the install diskette where the machine boots from:
   - a diskette: write `2.11BSD-286-VERSION-install-1.44.img` or
     `-install-1.2.img` to it with a raw image writer, such as `dd` or
     RawWrite;
   - a Gotek: copy the image to the Gotek's USB stick;
   - a PicoMEM: copy the image to the `FLOPPY` folder of the PicoMEM's
     SD card, renamed to 13 characters or fewer before `.img`, such as
     `bsd286.img`.
2. Boot from the install diskette, and type `install` at the `#` prompt.
3. Answer `install`'s questions. Enter takes the default in brackets.
   - DHCP: press Enter for `y`, and the router gives the machine its
     address. Answer `n` to type the three addresses instead. If no
     DHCP server answers within 30 seconds, `install` stops: type
     `install` again and answer `n`.
   - Clock: press Enter for `y`, and the system sets its clock from the
     Internet each time it starts.
   - Serial mouse: `com1` or `com2` if a mouse is plugged into that
     port. A PS/2 mouse needs no answer; it works by itself.
   - The disk is `wd0` for IDE, MFM or RLL, or `sd0` for SCSI. An MFM
     or RLL disk needs its drive type set in the BIOS's setup. A disk
     or CompactFlash card on an XT-IDE or XT-CF card is `wd0` too.
   - [Partitioning a disk](#partitioning-a-disk) explains swap and the
     sources partition.
   - Nothing is erased until you answer `y` to `Write label`.
4. At the end, `install` asks for a password for root. Type the password
   twice; it does not show on the screen.
5. When `install` prints `Installation complete`, remove the diskette
   and type `reboot`.
6. Continue with [After installing](#after-installing).

The system's own messages, such as `lo swap` and `no disk label`, can
appear among the questions. They are harmless. If `install` stops with
an error, type `install` again. `install` offers your earlier answers as
the defaults.

### By hand

The same install with 2.11BSD's own commands, typed at the diskette's
`#` prompt. For a SCSI disk, type `sd0` wherever the commands say `wd0`,
and change `wd0` to `sd0` in `/mnt/etc/fstab` before `umount`. For a
3C509, type `ep0` where the commands say `ne0`; for a 3C503, `ec0`.

```
partition wd0                                # divide the disk
swapon /dev/wd0b                             # swap on the disk
newfs wd0a                                   # make the root file system
mount /dev/wd0a /mnt                         # attach it at /mnt
dhclient ne0                                 # the address, from the router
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

Without DHCP, type these three lines in place of `dhclient`, with your
own addresses:

```
ifconfig ne0 inet 192.168.1.50 netmask 255.255.255.0 up
route add default 192.168.1.1 1              # the router, 1 hop away
echo nameserver 192.168.1.1 > /etc/resolv.conf
```

From a dump on diskettes instead, made on a running system with
`dump 0Bf 1440 /dev/rfl0 /dev/rwd0a`: after `newfs`, run
`restor rf /dev/rfl0 /dev/rwd0a`, then the last three lines above
(`fsck`, `disklabel` and `reboot`). Once the new system is up, run
`netsetup`.

## Partitioning a disk

The partitions are kept in the disk's label. Partitioning erases the
disk. `install` runs `partition`; run `partition` yourself to label
another disk. To share a disk with another operating system through the
PC partition table, see [PC partitions](disks.md#pc-partitions).

1. Run `partition` with the disk's name: `wd0` for IDE, MFM or RLL,
   `sd0` for SCSI, or `wd1`/`sd1` for a second disk.

   ```
   partition wd0
   ```

2. Answer `partition`'s two questions. Press Enter for the default in
   brackets.
   - Swap: where programs go when memory is full, 1 to 32 MB. 16 MB
     is enough.
   - Size of /usr/src: 0 puts the sources on the root. A partition of
     their own, 64 MB or more, keeps a big build from filling the
     root. The sources take about 35 MB. If you told `install` to
     install them, the default is 64, or 40 on a small disk, and
     `partition` refuses a /usr/src under 40 MB, or a root under 80 MB
     with no /usr/src. A disk under 59 MB has no room for the
     sources: `install` then installs the system without them.

   The root gets the rest of the disk, and needs 18 MB: on a small
   disk the default swap is smaller, to leave it that. If your
   sizes leave the root less, `partition` asks again.
3. Check the partitions `partition` shows, and type `y`. `partition`
   prints `wd0: labeled`.

The root, `a`, gets the rest of the disk. Swap is `b`, the sources are
`d`, and `c` is the whole disk. For other layouts, use `disklabel`
([disklabel(8)](../usr/src/bin/disklabel/disklabel.8), or
`man 8 disklabel` on a running system).

## After installing

1. Installed from the image: set a root password with `passwd root`.
   Until you do, root can log in over telnet without one.
2. Installed from the image on a real machine: run `netsetup`, answer
   its questions about the machine's name and addresses, then
   `reboot`. Press Enter at its DHCP question if your router gives out
   addresses, as most do, and at its clock question to have the clock
   set from the Internet each time the system starts.
3. Add an account for yourself with `adduser`, which asks for its
   name and password. Answer `wheel` when it asks for other groups:
   then the account can run commands as root with `sudo` and `su`.
   Its shell is tcsh, which has command history, completion and arrow
   keys.
4. Install updates with `pkg upgrade` ([pkg](pkg.md)).
5. Installed over the network, the system has none of its optional
   parts, such as `games`, `news`, `wget` and the editor `ve`.
   `pkg search` lists the optional parts, and `pkg install ve` adds
   one.
6. Before powering off, run `halt` and wait for `halting`. To restart
   without logging in, press Ctrl-Alt-Del.

## Testing the memory

1. Start the machine from the install diskette, or from its hard disk.
2. At the `:` prompt, type `memtest`.
3. Let memtest run a pass or two. A pass over 4 MB takes about 5 minutes
   on a 10 MHz 286, and over 14 MB about 12.
4. memtest lists each error with its address. Press Esc to restart the
   machine.
