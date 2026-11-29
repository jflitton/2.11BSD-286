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
| `README.txt` | how to run it in 86Box and on a real machine; also the release's notes |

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
- `/etc/rc.conf` names the machine `pc286`, gives it the address that
  86Box's SLiRP expects, 10.0.2.15, with 10.0.2.2 as the gateway, and
  starts `named`;
- `/etc/hosts` names `pc286`;
- `/etc/motd` gives the release, and says that root has no password;
- `/etc/resolv.conf`, `/etc/named.boot` and the zones in `/etc/namedb`
  are added.

`named` answers for `pc286` and `localhost` in the domain `home.arpa`,
the domain set aside for home networks, and for their addresses. It
passes every other question to SLiRP's name server, 10.0.2.3
(`forwarders` and `slave` in `/etc/named.boot`). 86Box 5.3's SLiRP did
not answer there and 6.0's does, so the README asks for 86Box 6.0 or
later. `named` still needs the root's servers and their addresses,
`/etc/namedb/root.cache`, although as a slave it never asks them
anything: it sends no question, even to a forwarder, until it has an
address for one of them ([named](userland.md#named-identd-and-rdist)).
`named` is needed because the C library reads `/etc/hosts` only when
no name server answers. With
`resolv.conf` naming SLiRP's server alone, `pc286` and `localhost`
would not be found.

Root has no password, as in 2.11BSD, and the pseudo-terminals are
marked `secure`, as upstream's are, so root can log in over telnet.
86Box accepts connections on the forwarded port from other machines
too, so the README and `/etc/motd` tell the user to set a password.

## Making one

1. Commit everything, and tag the commit: `git tag v0.1`.
2. Run `tools/release.py v0.1`. It builds the system, makes the image,
   boots a copy of it on the release's machine, logs in as root on the
   serial port and over telnet, checks the name, address, route and
   `/usr/src`, looks up `pc286`, `localhost` and `example.com`, and
   halts. The last lookup needs the host to reach the Internet. Then it
   writes
   `obj/release/2.11BSD-286-v0.1.zip` and
   `obj/release/2.11BSD-286-v0.1.zip.sha256`.
3. Push the tag: `git push origin v0.1`.
4. Publish the release:

   ```sh
   gh release create v0.1 \
       obj/release/2.11BSD-286-v0.1.zip \
       obj/release/2.11BSD-286-v0.1.zip.sha256 \
       --title "2.11BSD for the 286, v0.1" \
       --notes-file obj/release/2.11BSD-286-v0.1/README.txt
   ```

`tools/release.py` will not run unless `HEAD` is the tag and the tree
has no changes. `tools/release.py --snapshot NAME` skips that check and
releases whatever the tree holds, to try the script out.
