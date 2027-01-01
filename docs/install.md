# Installing

This page explains how to install 2.11BSD in 86Box or QEMU, which are PC
emulators, or on a real 286. Pick the method that matches your machine:

| Machine | Method |
|---|---|
| 86Box | [In 86Box](#in-86box) |
| QEMU | [In QEMU](#in-qemu) |
| Adaptec AHA-1540/1542/1640 with a SCSI disk, ZuluSCSI or BlueSCSI | [On a SCSI disk](#on-a-scsi-disk) |
| NE1000/NE2000, 3C503, 3C509 or 3C529 network card, any disk | [Over the network](#over-the-network) |
| No network card, any disk | [From diskettes](#from-diskettes) |

The files for all of them are on the [Releases](../../../releases) page.
86Box and a SCSI disk use the zip. The other methods use one of the
install diskette images, and installing from diskettes also uses the four
base diskette images. In the file names below, `VERSION` stands for the
release's number.

## In 86Box

1. Install 86Box 6.0 or later, with its ROM set.
2. Unzip `2.11BSD-286-VERSION.zip` into your 86Box machines directory
   and add the machine, or run `86Box -P 2.11BSD-286-VERSION`.
3. Start the machine and log in as `root`. To open a second session from
   your own computer, run `telnet localhost 2323`.
4. Continue with [After installing](#after-installing).

## In QEMU

In QEMU you start with an empty disk, and the install diskette downloads
the system onto it. Your computer needs Internet access. The install
takes a few minutes.

1. Install QEMU. On Debian and Ubuntu the package is `qemu-system-x86`,
   and in Homebrew it is `qemu`.
2. Download `2.11BSD-286-VERSION-install-1.44.img`. In a terminal, go to
   the directory it is in, and make an empty disk of 500 MB:

   ```sh
   qemu-img create -f raw bsd.img 500M
   ```

3. Start the machine from the install diskette. Put the release's number
   in place of `VERSION`:

   ```sh
   qemu-system-i386 -m 16 -drive file=bsd.img,format=raw -drive file=2.11BSD-286-VERSION-install-1.44.img,format=raw,if=floppy -boot once=a -nic user,model=ne2k_isa
   ```

4. At the `#` prompt, type `install`. Press Enter at each question to
   take the default, which is shown in brackets, and answer `y` to
   `Write label`. Then type a password for root twice. It does not show
   on the screen.
5. When `install` prints `Installation complete`, type `reboot`. The
   machine starts again, this time from its hard disk. Log in as `root`.
6. Continue with [After installing](#after-installing).

From then on, start the machine with this command:

```sh
qemu-system-i386 -m 16 -drive file=bsd.img,format=raw -nic user,model=ne2k_isa,hostfwd=tcp:127.0.0.1:2323-:23
```

To open a second session from your own computer, run
`telnet localhost 2323`.

When you click in QEMU's window, QEMU takes the mouse. Press Ctrl-Alt-G
to get the mouse back, or Control-Option-G on a Mac. On Linux and
Windows, Ctrl-Alt-G also lets QEMU have keys that your desktop would
otherwise take for itself, such as Alt-F2.

## On a SCSI disk

Requires an Adaptec AHA-1540/1542, or an AHA-1640 in a PS/2 with Micro
Channel slots.

1. Unzip `2.11BSD-286-VERSION.zip`. Write the disk image in it,
   `HD0_2.11BSD-286.hda`, to a SCSI disk of 128 MB or larger, set to
   ID 0. For a ZuluSCSI or BlueSCSI, copy the image to its SD card.
2. Boot and log in as `root`.
3. Continue with [After installing](#after-installing).

## Over the network

Requires:

- an NE1000/NE2000 or clone, or a 3Com 3C503, 3C509 or 3C529. On a
  3C503, turn on the shared memory with the card's jumpers. For a 3C529,
  first set up the card with the PS/2's Reference Diskette.
- at least 2 MB of RAM. The install has been tested with 2 MB and 4 MB,
  and the system uses at most 16 MB.
- Internet access.

The install takes up to an hour.

Most routers give out addresses by DHCP, so you don't need to know any.
If yours doesn't, have three addresses ready: one for the machine you are
installing, your router's, and your DNS server's (often the same as the
router's).

1. Put the install diskette where the machine boots from:
   - For a real diskette, write `2.11BSD-286-VERSION-install-1.44.img`
     or `2.11BSD-286-VERSION-install-1.2.img` to it with a raw image
     writer, such as `dd` or RawWrite.
   - For a Gotek, copy the image to the Gotek's USB stick.
   - For a PicoMEM, copy the image to the `FLOPPY` folder of the
     PicoMEM's SD card. Rename it so that it has 13 characters or fewer
     before `.img`, such as `bsd286.img`.
2. Boot from the install diskette, and type `install` at the `#` prompt.
3. Answer `install`'s questions. Press Enter to take the default, which
   is shown in brackets.
   - Press Enter at the first question to install from the network. If
     `install` says `No Ethernet card found` instead, check that the card
     is one of those above and is seated properly, then start again.
   - Press Enter at the question about the kernel to install the kernel
     from the network. Answer `d` to install the kernel on the diskette
     instead, for example if you were given a diskette with a fix to try.
     A later upgrade can replace the diskette's kernel
     ([Your own kernel](pkg.md#your-own-kernel)). From a PicoMEM the
     kernel always comes from the network, because 2.11BSD can't read the
     PicoMEM's diskette images once the system has started.
   - If your router gives out addresses by DHCP, press Enter at the DHCP
     question. Answer `n` to type the three addresses instead. If no DHCP
     server answers within 30 seconds, `install` stops. Type `install`
     again and answer `n`.
   - Press Enter at the clock question to have the system set its clock
     from the Internet each time it starts.
   - Press Enter at the source code question to leave the system's source
     code out. Answer `y` if you want to build the system yourself. You
     can add it later with `pkg install src`.
   - Press Enter at the questions about the C compiler and `nroff` to
     install them. You need the compiler to build programs, and `nroff`
     to format documents. The compiler also brings the manual pages for
     system calls and the C library. Answer `n` to leave one out, which
     saves the disk space shown. You can add it later with
     `pkg install cc` or `pkg install text`.
   - If you have a serial mouse, type the port it is plugged into, `com1`
     or `com2`. A PS/2 mouse works by itself, so you can press Enter.
   - Type `wd0` to install on an IDE, MFM or RLL disk, or on a disk or
     CompactFlash card on an XT-IDE or XT-CF card. Type `sd0` to install
     on a SCSI disk. Before you install on an MFM or RLL disk, set its
     drive type in the BIOS setup.
   - `install` prints the disk's partition table and asks which part of
     the disk to use. Press Enter to use the whole disk, which erases it.
     To keep another operating system on the disk, see
     [Sharing a disk](#sharing-a-disk).
   - [Partitioning a disk](#partitioning-a-disk) explains the questions
     about swap and the source code partition.
   - Nothing on the disk changes until you answer `y` to `Write label`.
4. At the end, `install` asks for a password for root. Type the password
   twice. It does not show on the screen.
5. When `install` prints `Installation complete`, remove the diskette
   and type `reboot`.
6. Continue with [After installing](#after-installing).

The system's own messages, such as `lo swap` and `no disk label`, can
appear among the questions. They are harmless. If `install` stops with
an error, type `install` again. It offers your earlier answers as the
defaults. If the install still fails, or the new system doesn't start,
[report the problem](reporting.md).

### By hand

You can also do the same install with 2.11BSD's own commands, typed at
the diskette's `#` prompt. The commands below are for an NE1000/NE2000
and an IDE, MFM or RLL disk. For other hardware, change them like this:

- For a 3C509 or 3C529, type `ep0` instead of `ne0`. For a 3C503, type `ec0`.
- For a SCSI disk, type `sd0` instead of `wd0`. Before `umount`, also
  change `wd0` to `sd0` in `/mnt/etc/fstab`.

```
partition wd0                                # divide the disk
swapon /dev/wd0b                             # swap on the disk
newfs wd0a                                   # make the root file system
mount /dev/wd0a /mnt                         # attach it at /mnt
dhclient ne0                                 # the address, from the router
pkg -r /mnt install base cc text             # download the system onto it
chroot /mnt sh -c "cd /dev; sh MAKEDEV all"  # make its device files
netsetup /mnt                                # its name and addresses
chroot /mnt passwd root                      # root's password
umount /mnt
fsck /dev/rwd0a                              # check it
disklabel -B wd0                             # make the disk bootable
reboot
```

`cc` is the C compiler and `text` has `nroff`. Leave either name out if
you don't want it. To add the source code, run `pkg -r /mnt install src`
before `umount`.

If your network has no DHCP, type these three lines in place of
`dhclient`, with your own addresses:

```
ifconfig ne0 inet 192.168.1.50 netmask 255.255.255.0 up
route add default 192.168.1.1 1              # the router, 1 hop away
echo nameserver 192.168.1.1 > /etc/resolv.conf
```

You can also copy a running system to another machine on diskettes. On
the running system, `dump 0Bf 1440 /dev/rfl0 /dev/rwd0a` writes the
diskettes. On the new machine, type the commands above as far as `newfs`.
Then run `restor rf /dev/rfl0 /dev/rwd0a`, followed by the last three
commands (`fsck`, `disklabel` and `reboot`). Once the new system is up,
run `netsetup`.

## From diskettes

Use this method if the machine has no network card, or has one that
2.11BSD doesn't support. The whole system comes from five diskettes: the
install diskette, which starts the machine, and four base diskettes. Base
diskette 4 holds only the C compiler, so you can do without it if you
don't want the compiler.

Requires:

- a diskette drive for 1.44 MB or 1.2 MB diskettes, as drive A.
- at least 2 MB of RAM.

The install takes up to an hour. You change diskettes for the first five
minutes or so, and after that it needs nothing from you until the end.

1. Make the five diskettes. For 1.44 MB diskettes the images are
   `2.11BSD-286-VERSION-install-1.44.img`, and
   `2.11BSD-286-VERSION-base1-1.44.img` to `base4-1.44.img`. For 1.2 MB
   diskettes, the names end in `1.2.img` instead.
   - For real diskettes, write each image to a diskette of its own with a
     raw image writer, such as `dd` or RawWrite. Label the diskettes, as
     `install` asks for them by number.
   - For a Gotek, copy the five images to the Gotek's USB stick. When
     `install` asks for a diskette, select its image on the Gotek.
   - A PicoMEM can't be used for this method, because 2.11BSD can't read
     its diskette images once the system has started. The PicoMEM is also
     a network card, so install [over the network](#over-the-network).
2. Boot from the install diskette, and type `install` at the `#` prompt.
3. Answer `install`'s questions. Press Enter to take the default, which
   is shown in brackets.
   - If the machine has a network card, `install` first asks where to
     install from. Type `d` for diskettes. With no network card it
     doesn't ask.
   - The hostname is the machine's name. Any short name will do.
   - Press Enter at the questions about the C compiler and `nroff` to
     install them. You need the compiler to build programs, and `nroff`
     to format documents. If you answer `n` to the compiler, `install`
     doesn't ask for base diskette 4.
   - The questions about the mouse, the disk and its partitions are the
     same as when you install [over the network](#over-the-network).
4. When `install` asks for base diskette 1, take the install diskette out
   of the drive, put base diskette 1 in, and press Enter. `install`
   copies the diskette to the hard disk, and then asks for the next one.
   If you put in the wrong diskette, or it can't be read, `install` says
   so and asks for it again.
5. At the end, `install` asks for a password for root. Type the password
   twice. It does not show on the screen.
6. When `install` prints `Installation complete`, remove the diskette
   and type `reboot`.
7. Continue with [After installing](#after-installing).

If `install` stops with an error, type `install` again. It asks for the
base diskettes again from the first. If the install still fails, or the
new system doesn't start, [report the problem](reporting.md).

This method leaves out the system's source code, which would need many
more diskettes, and the optional packages, such as `games` and the editor
`ve`. The optional packages it does install are the C compiler and
`nroff`, if you took them, and `mtools`, which reads MS-DOS diskettes.
You can use `mtools` to add the others, as the next section explains.

If you put a network card in the machine later, run `netsetup` and then
`reboot`. After that, `pkg` can install everything that was left out,
including the source code (`pkg install src`).

### Adding a package from a diskette

A machine with no network can get more software on an MS-DOS diskette.
This example adds `ve`.

1. On a computer with Internet access, open the list of packages in a web
   browser: <http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/index>.
   Each line starts with a package's name and version. It ends with the
   name of the package's file, such as `All/ve-0.12p2.pkg`, and what the
   package is.
2. Download the file. Its address is the list's address with the file's
   name in place of `index`, such as
   `http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/All/ve-0.12p2.pkg`.
3. Copy the file to an MS-DOS diskette, under a name that MS-DOS allows,
   such as `VE.PKG`.
4. Put the diskette in drive A of the 286, log in as `root`, and type:

   ```
   mcopy a:ve.pkg /tmp                       # copy it from the diskette
   pkg add /tmp/ve.pkg                       # install it
   rm /tmp/ve.pkg                            # remove the copy
   ```

`pkg add` can't check who made a package file, so only use files from the
project's server.

Some packages need others. `games` needs `dict`, for example, and the
line for `games` in the list ends with `dict`. `pkg add` refuses a
package until the packages it needs are installed, and names the first
one that is missing. Add those first, in the same way.

## From a serial terminal

The network install and the diskette install both work from a terminal on
COM1. The machine needs no monitor.

1. Connect COM1 to a terminal, or with a null-modem cable to another
   computer that runs a terminal program. Set it to 9600 bits a second, 8
   data bits, no parity, 1 stop bit and no flow control.
2. Boot from the install diskette.
3. Type `unix -h` at the `:` prompt on the terminal within five seconds.
4. When the `#` prompt appears on the terminal, continue with the step
   that types `install`, in [Over the network](#over-the-network) or
   [From diskettes](#from-diskettes).

After the install you can always log in on the terminal. To keep the
console there too, see
[Configuring](configuring.md#a-machine-with-no-display).

## Partitioning a disk

`partition` divides a disk into partitions and records them in the disk's
label. This erases the disk. On a disk that 2.11BSD
[shares](#sharing-a-disk) with another operating system, it divides and
erases only 2.11BSD's part. `install` runs `partition` for you, so you
only need to run it yourself to set up another disk.

1. Run `partition` with the disk's name. The first IDE, MFM or RLL disk
   is `wd0`, and the first SCSI disk is `sd0`. The second ones are `wd1`
   and `sd1`.

   ```
   partition wd0
   ```

2. Answer `partition`'s two questions, or press Enter to take the default
   in brackets.
   - Swap is where programs go when memory is full. It can be 1 to 32 MB,
     and 16 MB is enough.
   - The source code partition, /usr/src, is a separate partition for
     the system's source code, which takes about 35 MB. At 64 MB or more,
     a big build can't fill the root. Type 0 to keep the source code on
     the root instead.

   The root gets the rest of the disk, up to 2047 MB, and needs at least
   18 MB. On a small disk the default swap is smaller, to leave the root
   that much. If your sizes leave the root less, `partition` asks again.

   If you told `install` to install the source code, the default for
   /usr/src is 64 MB, or 40 MB on a small disk. `partition` then refuses
   a /usr/src under 40 MB, or a root under 80 MB with no /usr/src. A disk
   under 59 MB has no room for the source code, so `install` installs the
   system without it.
3. Check the partitions `partition` shows, and type `y`. `partition`
   prints `wd0: labeled`.

The root is partition `a`, swap is `b`, the source code is `d`, and `c`
is the whole disk. For other layouts, use `disklabel`
([disklabel(8)](../usr/src/bin/disklabel/disklabel.8), or
`man 8 disklabel` on a running system).

## Sharing a disk

To keep DOS or another operating system on the disk, answer `e` when
`install` asks which part of the disk to use, and make a partition for
2.11BSD with `fdisk`. The disk needs at least 20 MB that no partition
has.

`install` prints the disk's partition table before it asks. Here DOS has
the first 100 MB of a 504 MB disk:

```
Disk wd0: 16 heads, 63 sectors, 1024 cylinders
Units = cylinders of 1008 * 512 bytes

 Nr Boot    Start       End    Blocks   Id  System
  1   *         1       203    102280+   6  FAT16
Use (W)hole disk or (E)dit the MBR? [whole]
```

1. Back up the disk.
2. Answer `e`. `fdisk` starts. Its commands are the ones Linux's `fdisk`
   has, and `m` lists them.
3. Type `n` to add a partition, and a number that the table doesn't
   have yet. Press Enter twice to give the partition all the free space.
   For less, type a size at the second question, such as `+120M`.
4. Give the new partition the bootable flag, so that the machine starts
   2.11BSD. Type `a` and the number of the partition that has the `*`,
   which takes the flag away. Then type `a` and the new partition's
   number.
5. Type `p` to check the table, and `w` to write it. `q` leaves the disk
   as it was.

```
Command (m for help): n
Partition number (1-4): 2
First cylinder (204-1024, default 204):
Using default value 204
Last cylinder or +size or +sizeM or +sizeK (204-1024, default 1024):
Using default value 1024

Command (m for help): a
Partition number (1-4): 1

Command (m for help): a
Partition number (1-4): 2

Command (m for help): w
The partition table has been altered!

Syncing disks.
```

If `fdisk` says `Reboot your system to ensure the partition table is
updated`, start the machine from the install diskette again and run
`install` again. An earlier run of `install` was using the disk, and the
system can't use the new table until it restarts.

Otherwise `install` goes on with its questions, and installs in the new
partition. When a disk already has a 2.11BSD partition, `install` offers
it:

```
Use (W)hole disk, use the (B)SD area or (E)dit the MBR? [BSD]
```

If 2.11BSD already has the whole disk, the table is empty and `install`
prints `2.11BSD uses the entire disk.` below it. Installing there again
erases that system, and so does adding a partition with `fdisk`. Both ask
before they write anything.

To start DOS again, run `fdisk wd0` as root on 2.11BSD and move the
bootable flag back to the DOS partition with `a`. DOS's `FDISK` can move
it too.

The 2.11BSD partition must begin within the first 1024 cylinders that
`fdisk` shows. The BIOS can't read past them, and the BIOS reads the
kernel when the machine starts.

## After installing

1. If you installed from the image, in 86Box or on a SCSI disk, set a
   root password with `passwd root`. Until you do, anyone can log in as
   root over telnet without a password.
2. If you installed from the image on a real machine, run `netsetup` and
   answer its questions about the machine's name and addresses. Press
   Enter at its DHCP question if your router gives out addresses, as most
   do. Press Enter at its clock question to have the clock set from the
   Internet each time the system starts. Then type `reboot`.
3. Add an account for yourself with `adduser`, which asks for its name
   and password. When it asks for other groups, answer `wheel`, so that
   the account can run commands as root with `sudo` and `su`. The
   account's shell is tcsh, which has command history, completion and
   arrow keys.
4. If the machine has a network, install updates with `pkg upgrade`
   ([pkg](pkg.md)).
5. If you installed in QEMU, over the network or from diskettes, the
   system has the C compiler and `nroff`, if you took them, and none of
   its other optional parts, such as `games`, `news`, `wget` and the
   editor `ve`. `pkg search` lists them, and `pkg install ve` adds one.
   Without a network, you can
   [add them from a diskette](#adding-a-package-from-a-diskette).
6. Before you power off, run `halt` and wait for `halting`. To restart
   without logging in, press Ctrl-Alt-Del.

## Testing the memory

1. Start the machine from the install diskette, or from its hard disk.
2. At the `:` prompt, type `memtest`.
3. Let memtest run a pass or two. On a 10 MHz 286, a pass takes about 5
   minutes with 4 MB and about 12 minutes with 14 MB.
4. Look for errors on the screen. memtest lists each one with its
   address. Press Esc to restart the machine.

[memtest(8)](../usr/src/man/man8/memtest.8), or `man memtest` on a
running system, explains the messages.
