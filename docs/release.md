# Releases

This page explains how to make and publish a release, or a fix between
releases. It also describes what a release holds, and the server that
`pkg` fetches packages from.

## Making a release

All releases share one set of packages. Once a new version of a package
is published, every system gets it with `pkg upgrade`, whatever release
the system came from. A release is a snapshot of those packages, with a
disk image and diskettes.

The examples are for v0.6. Your computer needs to be on the Internet
throughout.

1. Commit everything, and tag the commit: `git tag v0.6`.
2. If `pkg` itself has a new version, publish it first, because
   `release.py` checks that the server has the image's `pkg`.

   ```sh
   make -C usr/src root
   python3 tools/pkg-self.py package obj/nbuild/dest obj/pkg-self
   python3 tools/pkg-publish.py .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
       http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/ obj/pkg-self/pkg-*.pkg
   ```

3. Make the release with `python3 tools/release.py v0.6`. It writes the
   zip, the install and base diskettes, their checksums, the system's
   packages (in `packages/`) and the release's notes, `2.11BSD-286-v0.6.notes.md`, to
   `obj/release`. It signs the base diskettes' list of packages with [the
   signing key](#the-signing-key), so `.env` must be there.
4. At the top of the notes, list what changed since the last release,
   under `Changes since v0.5`, each item on one line.
5. Publish the system's packages. `pkg-publish.py` skips the ones that
   are already on the server:

   ```sh
   python3 tools/pkg-publish.py .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
       http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/ \
       obj/release/packages/*.pkg
   ```

6. Push the tag: `git push origin v0.6`.
7. Publish the release:

   ```sh
   gh release create v0.6 \
       obj/release/2.11BSD-286-v0.6.zip \
       obj/release/2.11BSD-286-v0.6-install-1.44.img \
       obj/release/2.11BSD-286-v0.6-install-1.2.img \
       obj/release/2.11BSD-286-v0.6-base*.img \
       obj/release/2.11BSD-286-v0.6.sha256 \
       --title "2.11BSD for the 286, v0.6" \
       --notes-file obj/release/2.11BSD-286-v0.6.notes.md
   ```

The order matters:

- You can't undo step 5. A published package can't be replaced, so if you
  find a mistake after step 5, you have to fix it with a new version,
  such as `0.6p1`.
- Publish the packages before the GitHub release. Otherwise the new
  diskettes can install the previous release's packages.
- Push the tag before `gh release create`, which otherwise makes the
  tag itself, from the default branch.

`release.py` runs only when `HEAD` is the tag and the tree has no
changes. If you want to try the script out, run
`python3 tools/release.py --snapshot NAME`, which skips that check.

`release.py` does these things, in order:

1. It builds the system with the system's own tools.
2. It fetches the newest system packages from the server, checks them
   against the server's signed list (`pkg-base.py previous`), and makes
   this version's packages. A package whose files are unchanged stays the
   server's version, unless you give [`--all`](#giving-every-package-the-releases-version).
3. It makes the image, with the packages' records.
4. It boots a copy of the image on the release's machine, logs in as root
   on the serial port and over telnet, and checks the name, address,
   route and `/usr/src`. It looks up `pc286`, `localhost` and
   `example.com`, runs `pkg update`, checks that the server has the
   image's `pkg`, runs `pkg check` on every package, looks up
   `resolv.conf` with `find`, checks `/etc/sudoers` with `visudo -c`,
   and halts.
5. It boots copies of the image on the test harness's PS/2, which has
   diskette drives, and has the system make the install diskettes with
   `buildmini`. The diskettes must check clean, begin with the boot block
   and hold the `memtest` that was built. The miniroot on each diskette,
   which is the small system that runs the install, must check clean too.
6. It makes the base diskettes from this version's packages
   (`tools/pkg-diskettes.py`), in both sizes. Then it runs
   `tests/flinstall` with the release's own diskettes, once for each size.
   A machine with no network card installs the system from them, starts
   from its hard disk, and checks every file. It installs the C compiler
   from the 1.44 MB diskettes, and leaves it out with the 1.2 MB ones.
7. It writes the zip, the diskettes, the checksums and the notes. The
   notes are `README.txt` with each paragraph on one line, because
   GitHub breaks a release's notes where the text breaks.

## A fix between releases

A fix is a new version of only the packages it changes, such as
`0.6p1`. Commit the fix, tag the commit `v0.6p1`, and run these commands
to make the packages and publish them:

```sh
python3 tools/release.py --packages v0.6p1
python3 tools/pkg-publish.py .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
    http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/ obj/release/packages/*.pkg
```

- `--packages` builds the system and makes the packages again. If a
  package's files differ from the server's only in their times, the
  package stays the server's version. So only the changed packages get
  the new version, and `pkg-publish.py` lists and uploads only those.
- Each changed file gets the current time, and the unchanged files keep
  their times, so `make` on the system sees a changed source as new.
- `pkg` compares versions as Debian does, so
  `0.6` < `0.6p1` < `0.6p10` < `0.7`.

## A release candidate

A release candidate is a release that people try before the release it
leads to. Its tag ends in `-rc` and a number, such as `v1.0-rc1`. You
make and publish it as you do any release, with two differences:

- `release.py` gives its packages the version `1.0~rc1`, not `1.0-rc1`.
  `pkg` puts `1.0~rc1` before `1.0`, so a system that has the
  candidate's packages gets the release's with `pkg upgrade`. Without
  the `~` the candidate would count as newer than the release.
- Give `gh release create` the option `--prerelease`, so that GitHub
  does not show the candidate as the latest release.

## Giving every package the release's version

`release.py` normally gives the release's version only to the packages
that changed. The others keep the version that the server has, so that
`pkg upgrade` doesn't download them again. With `--all`, every one of the
system's packages gets the release's version:

```sh
python3 tools/release.py --all v1.0
```

Version 1.0 was made this way, so that `pkg info` shows 1.0 for the whole
system. A package that a later release changes then stands out by its
version. Every system downloads all of its packages again after such a
release, so use `--all` only when a new version number for everything is
worth that. The unchanged files keep their times, so `make` does not build
them again.

`pkg` has its own version, `PKG_VERSION` in `usr/src/local/pkg/pkg.h`.

## What a release holds

`2.11BSD-286-VERSION.zip` holds one directory, `2.11BSD-286-VERSION`,
which 86Box opens as a machine:

| File | What it is |
|---|---|
| `HD0_2.11BSD-286.hda` | a 128 MB SCSI disk: the root on `sd0a` (48 MB), swap on `sd0b` (16 MB), and the sources on `sd0d` (64 MB), mounted on `/usr/src` |
| `86box.cfg` | the machine (below) |
| `nvr/gw286ct.nvr` | the machine's CMOS memory, as the BIOS's setup left it; without it the BIOS stops and asks for its setup |
| `README.txt` | what the release holds, and links to [Installing](install.md) and [Reporting a problem](reporting.md); the release's notes say the same |

A release also has these files beside the zip:

| File | What it is |
|---|---|
| `2.11BSD-286-VERSION-install-1.44.img` | a 1.44 MB diskette that starts a machine and installs the system, over the network ([Installing](install.md#over-the-network)) or from the base diskettes; `memtest` at its `:` prompt tests the memory ([Installing](install.md#testing-the-memory)) |
| `2.11BSD-286-VERSION-install-1.2.img` | the same, for a 5.25 inch drive |
| `2.11BSD-286-VERSION-base1-1.44.img` and those after it | 1.44 MB diskettes that hold the system's packages, for a machine with no network card ([Installing](install.md#from-diskettes)). The install diskette starts the machine, and asks for these. The last one holds the C compiler alone |
| `2.11BSD-286-VERSION-base1-1.2.img` and those after it | the same, for a 5.25 inch drive |
| `2.11BSD-286-VERSION.sha256` | the SHA-256 of the zip and of each diskette, for `shasum -a 256 -c` |

The system's files are also packages on `pkg`'s server
([how pkg works](pkg-internals.md#the-systems-packages)).

### The machine

The machine is a GW-286CT GEAR, an AT clone with the C&T SCAT chipset. It
runs at 25 MHz and has a 287, 16 MB of memory, VGA, an Adaptec AHA-1542CF
with the disk at SCSI ID 0, and an 8-bit NE2000 on 86Box's own network,
SLiRP. Port 2323 of the computer that runs 86Box is forwarded to the
machine's telnet port, and 86Box accepts connections to port 2323 from
other computers too.

This machine is the test harness's machine with `CPU=at`
(`tests/harness/86box-at.cfg`), written by the same function
(`runtest.py`, `machine_config`), so the machine that ships is the one
the release was booted on.

### The disk

The image's name is the one ZuluSCSI and BlueSCSI give SCSI ID 0, so
the image can be copied to such a card as it is. A SCSI image suits any
AHA-1540 or 1542, whatever the size of the disk, because the adapter's
BIOS always presents 64 heads and 32 sectors per track
([disks](disks.md#the-adaptec-scsi-adapter-sysi286atahac-sdc)). There
is no IDE image, because an IDE image would depend on the drive type that
each machine's CMOS memory sets.

The root is the one that the build makes, with these changes:

- `/etc/fstab` names `sd0` and mounts `/usr/src`.
- `/etc/rc.conf` names the machine `pc286`, with SLiRP's address for
  it, 10.0.2.15, and 10.0.2.2 as the gateway.
- `/etc/hosts` names `pc286`, in `home.arpa`, the domain set aside for
  home networks.
- `/var/db/find.codes`, which `find` *name* searches, lists the disk's
  files, as the weekly `updatedb` would (`tools/findcodes.py`). The
  build's is empty, as upstream's is.
- `/etc/resolv.conf` names SLiRP's DNS server, 10.0.2.3. SLiRP answers
  there from 86Box 6.0 on, so [Installing](install.md#in-86box) asks for
  6.0 or later. Names SLiRP's server doesn't know, such as `pc286`, come
  from `/etc/hosts` ([named](../usr/src/usr.sbin/named/README.286)).
- `/var/db/pkg/installed` has a record of each system package, so
  `pkg upgrade` installs fixes to those packages.

The files in the first four items are config files of the system's
packages, which an upgrade leaves alone and `pkg check` skips.
`release.py` fails if it changes a file that is not a config file.

Root has no password, and the pseudo-terminals are marked `secure`, so
root can log in over telnet until the user runs `passwd root`, the
first step [after installing](install.md#after-installing).

## The package server

`pkg` fetches packages from an S3 bucket behind CloudFront, which answers
plain HTTP. The tools that publish to it are in `tools/`, and you run
them from the top of the tree.

### The signing key

The file `.env`, at the top of the tree, holds the secret key that signs
the package list, as `PKG_KEY=ed25519-secret ...`. Git ignores `.env`, so
keep a copy of it somewhere safe. If the key is lost, you can't sign a
new package list that the copies of `pkg` already installed will accept.
The public key is in `usr/src/local/pkg/defaults.h`.

`python3 tools/pkg-repo.py keygen FILE` makes a key. There are two ways
to change keys. You can add the new public key to `defaults.h` beside the old one
and release that `pkg`. Or you can put the new key in `.env` as `PKG_KEY`
and the old key as `PKG_OLD_KEY`, and the tools then sign with both keys
until no one needs the old one.

### Uploading

This command publishes one or more packages:

```sh
python3 tools/pkg-publish.py .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
    http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/ PACKAGE...
```

`pkg-publish.py` fetches the server's list and checks its signature.
The signed list vouches for the packages already on the server, so
those packages are not fetched. `pkg-publish.py` adds a line to the list
for each new package, signs the new list, and runs `tools/pkg-upload.sh`
with the new packages' paths. Publishing takes seconds, however many
packages the server holds. With `-n`, `pkg-publish.py` stops before
uploading and leaves the new packages and list in `obj/pkg/site`. A
package that is already on the server is skipped if it is the same file.
If it is a different file, it is refused, because a new build needs a new
version.

The list names only the newest version of each package, so a new
package's line replaces its older version's line. The older package
stays on the server, unlisted. A package older than the one the list
names is refused. If you give `pkg-publish.py` no packages, it only drops
the lines of older versions, if the list has any.

`-d NAME` drops a package from the list. The package stays on the server,
but no `pkg` installs it any more. When `tools/pkg-base.py` stops making a
`base-` or `src-` package, because its files moved to another package, the
old name has to leave the list in the same publish as the new packages.
Otherwise a new system would install both. `pkg-publish.py` refuses to
publish a new package of the system's until you do this, and prints the
`-d` options to add. They go before `.env`:

```sh
python3 tools/pkg-publish.py -d base-lp .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
    http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/ obj/release/packages/*.pkg
```

`pkg-upload.sh` checks that each new package is not in the bucket,
uploads it, reads it back through the server, then uploads `index.sig`
and `index`. `pkg-upload.sh` needs the AWS CLI, signed in. If you give it
no paths, it looks for every package of the list in the bucket, which is
what a new server needs.

You make a new server's first list by hand. Build the packages into
`SITE/All`, run `python3 tools/pkg-repo.py index SITE .env`, and then run
`sh tools/pkg-upload.sh SITE s3://BUCKET/DIR http://SERVER/DIR/`.

### What a server needs

- The server must answer plain HTTP, without a redirect to HTTPS, because
  `pkg` cannot use HTTPS. The lists are signed and give each package's
  hash, so HTTP is enough.
- `index` and `index.sig` must not be cached, or only briefly, because
  `pkg` reads them as a pair. `pkg-upload.sh` uploads them with
  `no-cache`.
- Packages may be cached forever, because a package never changes once it
  is on the server. `pkg-upload.sh` lets them be cached for a year.
- The server must answer 404 for a missing file, not 403, because `pkg`
  takes a missing `index.sig` to mean that the list is not signed.

A mirror is a copy of every file at the same paths, updated with
`index` and `index.sig` together. A mirror needs no key of its own.
