# Releases

A release is a disk image of the system and an 86Box machine that runs
it, in one zip file on the project's GitHub releases page. It is for
people who want the system running without building it.

## What a release holds

`2.11BSD-286-VERSION.zip` holds one directory, `2.11BSD-286-VERSION`,
which 86Box opens as a machine:

| file | what it is |
|---|---|
| `HD0_2.11BSD-286.hda` | a 128 MB SCSI disk: the root on `sd0a` (48 MB), swap on `sd0b` (16 MB), and the sources on `sd0d` (64 MB), mounted on `/usr/src` |
| `86box.cfg` | the machine: a GW-286CT GEAR, an AT clone with the C&T SCAT chipset, at 25 MHz with a 287 and 16 MB, VGA, an Adaptec AHA-1542CF with the disk at SCSI id 0, and an 8-bit NE2000 on 86Box's own network, SLiRP, with the host's port 2323 forwarded to the machine's telnet port |
| `nvr/gw286ct.nvr` | the machine's CMOS memory, as the BIOS's setup left it; without it the BIOS stops and asks for its setup |
| `README.txt` | how to run it in 86Box and on a real machine; the release's notes say the same |

The machine is the test harness's machine with `CPU=at`
(`tests/harness/86box-at.cfg`). `86box.cfg` is written by the same
function that writes the tests' machines (`tests/harness/runtest.py`,
`machine_config`), so the machine that ships is the one the release was
booted on. It is a fast, ordinary AT rather than the PS/2 Model 30 286
that the other tests use, which is there to match one real machine.

The disk's name is the one ZuluSCSI and BlueSCSI give SCSI id 0, so it
can be copied to such a card as it is. A SCSI image suits any AHA-1540
or 1542, whatever the size of the disk, because the adapter's BIOS
always presents 64 heads and 32 sectors per track
([disks](disks.md#the-adaptec-scsi-adapter-sysi286atahac-sdc)). An IDE
image would depend on the drive type that each machine's CMOS memory
sets, so there is none.

The root is the one the build makes (`TOOLS=native`), with these
changes:

- `/etc/fstab` names `sd0` and mounts `/usr/src`;
- `/etc/rc.conf` names the machine `pc286` and gives it the address
  that 86Box's SLiRP expects, 10.0.2.15, with 10.0.2.2 as the gateway;
- `/etc/hosts` names `pc286`, in the domain `home.arpa`, the domain set
  aside for home networks;
- `/etc/motd` gives the release;
- `/var/db/find.codes`, which `find` *name* searches, lists the names
  on the disk, as `updatedb` would when the weekly run makes it
  (`tools/findcodes.py`). The build's is empty, as upstream's is;
- `/etc/resolv.conf` is added, naming SLiRP's name server, 10.0.2.3.

The C library asks that server for each name, and looks in `/etc/hosts`
for a name the server does not find
([named](userland.md#named-identd-and-rdist)). So `pc286` and
`localhost` come from `/etc/hosts`, and other names from the host's
own name server, through SLiRP. SLiRP answers at 10.0.2.3 from 86Box
6.0 on, so the README asks for 6.0 or later. On a real machine,
`resolv.conf` names that network's server instead.

Root has no password, and the pseudo-terminals are marked `secure`, so
root can log in over telnet. 86Box accepts connections on the forwarded
port from other machines too. In the README, the step after the first
login is `passwd root`, for 86Box and for a real machine.

## Making one

1. Commit everything, and tag the commit: `git tag v0.1`.
2. Run `tools/release.py v0.1`. It builds the system, makes the image,
   boots a copy of it on the release's machine, logs in as root on the
   serial port and over telnet, checks the name, address, route and
   `/usr/src`, looks up `pc286`, `localhost` and `example.com`, runs
   `pkg update` and checks that the package server has the image's
   `pkg`, looks up `resolv.conf` in `find`'s database, and halts. The
   lookup of `example.com` and `pkg update` need the host to reach the
   Internet, and a new `pkg` must be published ([pkg](pkg.md)) before
   its release. Then it
   writes
   `obj/release/2.11BSD-286-v0.1.zip`,
   `obj/release/2.11BSD-286-v0.1.zip.sha256`, and the release's notes,
   `obj/release/2.11BSD-286-v0.1.notes.md`. The notes are `README.txt`
   with each paragraph and list item on one line: GitHub breaks the
   lines of a release's notes where the text breaks them.
3. At the top of the notes, list what changed since the last release,
   under `Changes since v0.0`, each item on one line.
4. Push the tag: `git push origin v0.1`.
5. Publish the release:

   ```sh
   gh release create v0.1 \
       obj/release/2.11BSD-286-v0.1.zip \
       obj/release/2.11BSD-286-v0.1.zip.sha256 \
       --title "2.11BSD for the 286, v0.1" \
       --notes-file obj/release/2.11BSD-286-v0.1.notes.md
   ```

`tools/release.py` will not run unless `HEAD` is the tag and the tree
has no changes. `tools/release.py --snapshot NAME` skips that check and
releases whatever the tree holds, to try the script out.
