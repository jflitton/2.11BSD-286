# Releases

How to make and publish a release, or a fix between releases, and what
a release holds.

## Making a release

The packages are one rolling stream for every release: once a version
is published, every system gets it with `pkg upgrade`, whatever release
it came from. A release is a snapshot of that stream, with an image and
diskettes.

The examples are for v0.6. The host needs the Internet throughout.

1. Commit everything, and tag the commit: `git tag v0.6`.
2. If `pkg` itself has a new version, publish it first: the release
   checks that the server has the image's `pkg`.

   ```sh
   make -C usr/src root
   tools/pkg-self.py package obj/nbuild/dest obj/pkg-self
   tools/pkg-publish.py .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
       http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/ obj/pkg-self/pkg-*.pkg
   ```

3. Make the release: `tools/release.py v0.6`. `release.py` writes to
   `obj/release`: the zip, the two diskettes, their checksums, the
   system's packages in `packages/`, and the release's notes,
   `2.11BSD-286-v0.6.notes.md`.
4. At the top of the notes, list what changed since the last release,
   under `Changes since v0.5`, each item on one line.
5. Publish the system's packages. Those already on the server are
   skipped:

   ```sh
   tools/pkg-publish.py .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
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
       obj/release/2.11BSD-286-v0.6.sha256 \
       --title "2.11BSD for the 286, v0.6" \
       --notes-file obj/release/2.11BSD-286-v0.6.notes.md
   ```

The order matters:

- Step 5 is the point of no return. A published package can't be
  replaced, so a mistake found after step 5 is fixed with a new version,
  such as `0.6p1`.
- Publish the packages before the GitHub release. Otherwise the new
  diskettes can install the previous release's packages.
- Push the tag before `gh release create`, which otherwise makes the
  tag itself, from the default branch.

`release.py` runs only when `HEAD` is the tag and the tree has no
changes. `tools/release.py --snapshot NAME` skips that check, to try
the script out.

What `release.py` does, in order:

- Builds the system with its own tools.
- Fetches the newest system packages from the server, checked against
  the server's signed list (`pkg-base.py previous`), and makes this
  version's packages. A package whose files are unchanged stays the
  server's version.
- Makes the image, with the packages' records.
- Boots a copy of the image on the release's machine. `release.py` logs
  in as root on the serial port and over telnet, and checks the name,
  address, route and `/usr/src`. It looks up `pc286`, `localhost` and
  `example.com`, runs `pkg update`, checks that the server has the
  image's `pkg`, runs `pkg check` on every package, looks up
  `resolv.conf` with `find`, and halts.
- Boots copies of the image on the test harness's PS/2, which has
  diskette drives, and has the system make the install diskettes with
  `buildmini`. The diskettes must check clean, begin with the boot block
  and hold the `memtest` that was built, and the miniroot on each must
  check clean.
- Writes the zip, the diskettes, the checksums and the notes. The
  notes are `README.txt` with each paragraph on one line, because
  GitHub breaks a release's notes where the text breaks.

## A fix between releases

A fix is a new version of only the packages it changes, such as
`0.6p1`. Commit the fix, tag the commit `v0.6p1`, then:

```sh
tools/release.py --packages v0.6p1
tools/pkg-publish.py .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
    http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/ obj/release/packages/*.pkg
```

- `--packages` builds the system and makes the packages again. A
  package whose files are all the same as the server's, but for their
  times, stays the server's, so only the changed packages get the new
  version, and `pkg-publish.py` lists and uploads only those.
- A changed file gets the time now, and the unchanged files keep their
  times, so `make` on the system sees a changed source as new.
- Versions compare as Debian's: `0.6` < `0.6p1` < `0.6p10` < `0.7`.

## What a release holds

`2.11BSD-286-VERSION.zip` holds one directory, `2.11BSD-286-VERSION`,
which 86Box opens as a machine:

| File | What it is |
|---|---|
| `HD0_2.11BSD-286.hda` | a 128 MB SCSI disk: the root on `sd0a` (48 MB), swap on `sd0b` (16 MB), and the sources on `sd0d` (64 MB), mounted on `/usr/src` |
| `86box.cfg` | the machine (below) |
| `nvr/gw286ct.nvr` | the machine's CMOS memory, as the BIOS's setup left it; without it the BIOS stops and asks for its setup |
| `README.txt` | what the release holds, and a link to [Installing](install.md); the release's notes say the same |

Beside the zip:

| File | What it is |
|---|---|
| `2.11BSD-286-VERSION-install-1.44.img` | a 1.44 MB diskette that installs the system over the network ([Installing](install.md#over-the-network)); `memtest` at its `:` prompt tests the memory ([Installing](install.md#testing-the-memory)) |
| `2.11BSD-286-VERSION-install-1.2.img` | the same, for a 5.25 inch drive |
| `2.11BSD-286-VERSION.sha256` | the SHA-256 of the zip and of each diskette, for `shasum -a 256 -c` |

The system's files are also packages on `pkg`'s server
([how pkg works](pkg-internals.md#the-systems-packages)).

### The machine

A GW-286CT GEAR, an AT clone with the C&T SCAT chipset, at 25 MHz with
a 287 and 16 MB, VGA, an Adaptec AHA-1542CF with the disk at SCSI ID 0,
and an 8-bit NE2000 on 86Box's own network, SLiRP. The host's port 2323
is forwarded to the machine's telnet port, and 86Box accepts
connections to port 2323 from other machines too.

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
is no IDE image: an IDE image would depend on the drive type that each
machine's CMOS memory sets.

The root is the build's, with these changes:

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

The first four are config files of the system's packages, which an
upgrade leaves alone and `pkg check` skips. `release.py` fails if it
changes a file that is not such a config file.

Root has no password, and the pseudo-terminals are marked `secure`, so
root can log in over telnet until the user runs `passwd root`, the
first step [after installing](install.md#after-installing).

## The package server

An S3 bucket behind CloudFront, answering plain HTTP. The tools are in
`tools/` and run from the top of the tree.

### The signing key

Keep a copy of `.env` somewhere safe. `.env` holds the secret key, as
`PKG_KEY=ed25519-secret ...`; without that key, no new package list can be
signed that the `pkg`s already out there will accept. Git ignores
`.env`. The public key is in `usr/src/local/pkg/defaults.h`.

`tools/pkg-repo.py keygen FILE` makes a key. To change keys, either add
the new public key to `defaults.h` beside the old one and release that
`pkg`, or put the new key in `.env` as `PKG_KEY` and the old as
`PKG_OLD_KEY`: the tools then sign with both until no one needs the
old key.

### Uploading

```sh
tools/pkg-publish.py .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
    http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/ PACKAGE...
```

`pkg-publish.py` fetches the server's list and checks its signature.
The signed list vouches for the packages already on the server, so
those packages are not fetched. `pkg-publish.py` adds a line for each new
package to the list's lines, signs the new list, and runs
`tools/pkg-upload.sh` with the new packages' paths. Publishing takes
seconds, however many packages the server holds. `-n`
stops before uploading, leaving the new packages and list in
`obj/pkg/site`. A package already on the server is skipped if it is the
same file, and refused if not: a new build needs a new version.

The list names only the newest version of each package: a new
package's line replaces its older version's line. The older package
stays on the server, unlisted. A package older than the one the list
names is refused. Given no packages, `pkg-publish.py` only drops the
lines of older versions, if the list has any.

`pkg-upload.sh` checks that each new package is not in the bucket,
uploads it, reads it back through the server, then uploads `index.sig`
and `index`. `pkg-upload.sh` needs the AWS CLI, signed in. Given no
paths, it looks for every package of the list in the bucket, as for a
new server.

A new server's first list is made by hand: build the packages into
`SITE/All`, run `tools/pkg-repo.py index SITE .env`, then
`tools/pkg-upload.sh SITE s3://BUCKET/DIR http://SERVER/DIR/`.

### What a server needs

- Plain HTTP, without a redirect to HTTPS: `pkg` cannot use HTTPS. The
  lists are signed and give each package's hash, so HTTP is enough.
- `index` and `index.sig` not cached, or only briefly: `pkg` reads them
  as a pair. `pkg-upload.sh` uploads them with `no-cache`.
- Packages may be cached forever: a package never changes once it is
  up. `pkg-upload.sh` gives packages a year.
- A missing file must be a 404, not a 403: a missing `index.sig` means
  the list is not signed.

A mirror is a copy of every file at the same paths, updated with
`index` and `index.sig` together. A mirror needs no key of its own.
