# Releases

A release is a disk image of the system and an 86Box machine that runs
it, in one zip file on the project's GitHub releases page, with two
diskettes that install it over the network. Its system's files are
packages on `pkg`'s server ([pkg](pkg.md#the-systems-packages)). It is
for people who want the system running without building it.

## What a release holds

`2.11BSD-286-VERSION.zip` holds one directory, `2.11BSD-286-VERSION`,
which 86Box opens as a machine:

| file | what it is |
|---|---|
| `HD0_2.11BSD-286.hda` | a 128 MB SCSI disk: the root on `sd0a` (48 MB), swap on `sd0b` (16 MB), and the sources on `sd0d` (64 MB), mounted on `/usr/src` |
| `86box.cfg` | the machine: a GW-286CT GEAR, an AT clone with the C&T SCAT chipset, at 25 MHz with a 287 and 16 MB, VGA, an Adaptec AHA-1542CF with the disk at SCSI id 0, and an 8-bit NE2000 on 86Box's own network, SLiRP, with the host's port 2323 forwarded to the machine's telnet port |
| `nvr/gw286ct.nvr` | the machine's CMOS memory, as the BIOS's setup left it; without it the BIOS stops and asks for its setup |
| `README.txt` | what the release holds, and a link to [installing](install.md), which says how to run and install it; the release's notes say the same |

Beside the zip:

| file | what it is |
|---|---|
| `2.11BSD-286-VERSION-install-1.44.img` | a 1.44 MB diskette that installs the system on a machine with nothing on its disk ([installing](install.md#over-the-network)) |
| `2.11BSD-286-VERSION-install-1.2.img` | the same, for a 5.25 inch drive |
| `2.11BSD-286-VERSION.sha256` | the SHA-256 of the zip and of each diskette: `shasum -a 256 -c 2.11BSD-286-VERSION.sha256` checks them |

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
- `/var/db/find.codes`, which `find` *name* searches, lists the names
  on the disk, as `updatedb` would when the weekly run makes it
  (`tools/findcodes.py`). The build's is empty, as upstream's is;
- `/etc/resolv.conf` is added, naming SLiRP's name server, 10.0.2.3;
- `/var/db/pkg/installed` has a record of each of the system's
  packages, so `pkg upgrade` installs fixes to them.

The C library asks that server for each name, and looks in `/etc/hosts`
for a name the server does not find
([named](userland.md#named-identd-and-rdist)). So `pc286` and
`localhost` come from `/etc/hosts`, and other names from the host's
own name server, through SLiRP. SLiRP answers at 10.0.2.3 from 86Box
6.0 on, so [installing](install.md#in-86box) asks for 6.0 or later. On
a real machine, `resolv.conf` names that network's server instead.

The first four are config files of the system's packages, which an
upgrade does not overwrite and `pkg check` passes over: `release.py`
fails if one of the files it changes is not.

Root has no password, and the pseudo-terminals are marked `secure`, so
root can log in over telnet. 86Box accepts connections on the forwarded
port from other machines too. The first step
[after installing](install.md#after-installing) is `passwd root`.

## Making one

1. Commit everything, and tag the commit: `git tag v0.1`.
2. Run `tools/release.py v0.1`. It builds the system and fetches the
   newest of the system's packages from `pkg`'s server
   (`pkg-base.py previous`). It makes the system's packages, version
   `0.1`, into `obj/release/packages`: one whose files are the same as
   on the server is the server's, as it was. It makes the image, with
   their records. It boots a copy of the image on the release's
   machine, logs in as root on the serial port and over telnet, checks
   the name, address, route and `/usr/src`, looks up `pc286`,
   `localhost` and `example.com`, runs `pkg update` and checks that the
   package server has the image's `pkg`, runs `pkg check` on every
   package, looks up `resolv.conf` in `find`'s database, and halts.
   Fetching from the server, the lookup of `example.com` and
   `pkg update` need the host to reach the Internet, and a new `pkg`
   must be published ([pkg](pkg.md)) before its release. Then it boots
   copies of the image on the test harness's PS/2, which has diskette
   drives, and has the system make the install diskettes with
   `buildmini`. Last it writes
   `obj/release/2.11BSD-286-v0.1.zip`, the diskettes, their checksums
   in `obj/release/2.11BSD-286-v0.1.sha256`, and the release's notes,
   `obj/release/2.11BSD-286-v0.1.notes.md`. The notes are `README.txt`
   with each paragraph and list item on one line: GitHub breaks the
   lines of a release's notes where the text breaks them.
3. At the top of the notes, list what changed since the last release,
   under `Changes since v0.0`, each item on one line.
4. Publish the system's packages. Those already on the server are left
   as they are:

   ```sh
   tools/pkg-publish.py .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
       http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/ \
       obj/release/packages/*.pkg
   ```

5. Push the tag: `git push origin v0.1`.
6. Publish the release:

   ```sh
   gh release create v0.1 \
       obj/release/2.11BSD-286-v0.1.zip \
       obj/release/2.11BSD-286-v0.1-install-1.44.img \
       obj/release/2.11BSD-286-v0.1-install-1.2.img \
       obj/release/2.11BSD-286-v0.1.sha256 \
       --title "2.11BSD for the 286, v0.1" \
       --notes-file obj/release/2.11BSD-286-v0.1.notes.md
   ```

A fix between releases goes out as packages alone, with a version such
as `0.1p1` ([pkg](pkg.md#a-fix)).

`tools/release.py` will not run unless `HEAD` is the tag and the tree
has no changes. `tools/release.py --snapshot NAME` skips that check and
releases whatever the tree holds, to try the script out.
