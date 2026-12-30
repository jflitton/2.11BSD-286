# Releases

This page explains how to make and publish a release, or a fix between
releases. It also describes what a release holds, and the server that
`pkg` fetches packages from.

## Making a release

All releases share one set of packages. Once a new version of a package
is published, every system gets it with `pkg upgrade`, whatever release
the system came from. A release is a snapshot of those packages, with a
disk image and diskettes.

So nothing is published before it has been tested the way people will get
it. The package server has a second repository, in its `testing`
directory, which no system uses unless you tell it to. New packages go to
`testing` first. When they have passed the checks, the same files are
copied to the server's own list.

The examples are for v1.1, which follows v1.0. Your computer needs to be
on the Internet throughout.

1. Run the [test suites](building-and-testing.md#testing), with both
   toolchains. If one fails, fix it before you go on.
2. Commit everything, and tag the commit: `git tag v1.1`.
3. Make the release with `python3 tools/release.py v1.1`. It writes the
   zip, the install and base diskettes, their checksums, the packages (in
   `packages/`) and the release's notes, `2.11BSD-286-v1.1.notes.md`, to
   `obj/release`. It signs the base diskettes' list of packages with [the
   signing key](#the-signing-key), so `.env` must be there.
4. At the top of the notes, list what changed since the last release,
   under `Changes since v1.0`, each item on one line.
5. [Test the packages](#testing-before-publishing): on this computer
   first, then from `testing`, in 86Box and on a real machine.
6. Publish the packages that you tested:

   ```sh
   python3 tools/pkg-publish.py -r .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
       http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/
   ```

7. Push the tag: `git push origin v1.1`.
8. Publish the release:

   ```sh
   gh release create v1.1 \
       obj/release/2.11BSD-286-v1.1.zip \
       obj/release/2.11BSD-286-v1.1-install-1.44.img \
       obj/release/2.11BSD-286-v1.1-install-1.2.img \
       obj/release/2.11BSD-286-v1.1-base*.img \
       obj/release/2.11BSD-286-v1.1.sha256 \
       --title "2.11BSD for the 286, v1.1" \
       --notes-file obj/release/2.11BSD-286-v1.1.notes.md
   ```

The order matters:

- You can't undo step 6. A published package can't be replaced, so if you
  find a mistake after step 6, you have to fix it with a new version,
  such as `1.1p1`.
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
   `pkg` has its own version, `PKG_VERSION` in `usr/src/local/pkg/pkg.h`, and
   its package is made again only if that version is new.
3. It makes the image, with the packages' records.
4. It boots a copy of the image on the release's machine, logs in as root
   on the serial port and over telnet, and checks the name, address,
   route and `/usr/src`. It looks up `pc286`, `localhost` and
   `example.com`. It checks that `pkg` finds nothing to upgrade on a server
   with this release's packages, which `release.py` runs on your computer.
   It runs `pkg check` on every package, looks up `resolv.conf` with
   `find`, checks `/etc/sudoers` with `visudo -c`, and halts.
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

## Testing before publishing

`tools/release-check.py` checks a release or a fix in 86Box, starting from
what people have. It upgrades a copy of each published release that you
name, and installs a new system over the network with the install
diskette. If there is a new diskette in `obj/release`, it uses that one,
and otherwise the last published one. Both systems must start again. Then
each package must be the newest version, `pkg check` must find nothing
wrong, a second `pkg upgrade` must find nothing to do, the network must
work, and the C compiler must make a program that runs. It fetches the
published releases from GitHub, once, and checks their sums.

Give the new version first, and then the releases to upgrade: the last one,
and version 1.0, whose systems have the furthest to go. For v1.2 that is
`v1.2 v1.1 v1.0`. For v1.1, v1.0 is both:

1. Check the packages while they are still only on your computer:

   ```sh
   python3 tools/release-check.py --local v1.1 v1.0
   ```

   You can fix a fault found here and make the release again with the same
   version.

2. Put the packages in `testing`. `pkg-publish.py` skips the ones that the
   server already has:

   ```sh
   python3 tools/pkg-publish.py -t .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
       http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/ \
       obj/release/packages/*.pkg
   ```

3. Check them again, this time from `testing`:

   ```sh
   python3 tools/release-check.py v1.1 v1.0
   ```

4. Upgrade a real machine from `testing`. As root on that machine, type:

   ```sh
   echo server http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/testing/ > /etc/pkg.conf
   pkg upgrade
   reboot
   ```

   If `/etc/pkg.conf` already exists, add the `server` line to it instead.
   After the test, take the line out again, and `pkg` goes back to the
   server's own list. The packages that the machine got from `testing` stay
   installed. Once they are published, they are the same as everyone's.

If you find a fault in step 3 or 4, the fix needs a new version, such as
`1.1p1`, because test machines already have a `1.1`, and `pkg` would not
replace it with another `1.1`. For a release, use a [release
candidate](#a-release-candidate) for these steps first. Then the release
itself holds nothing that hasn't been tested, and its version is still
free.

## A fix between releases

A fix is a new version of only the packages it changes, such as
`1.0p1`. Commit the fix, run the
[tests that it needs](building-and-testing.md#which-test-a-change-wants), and
tag the commit `v1.0p1`.

If you tested the fix on a branch and then merged it, the commit you tag is
not the one you tested. Compare the two before you make the packages, with
`git diff BRANCH v1.0p1`:

- If there is no difference, you have tested what you are about to publish.
  Make the packages in the checkout where you ran the tests. The system is
  already built there, so nothing is compiled again unless the fix changed
  a header.
- If there is a difference, something else was merged too, and nobody has
  tested the two together. Check out the tag, and run the tests that both
  changes need before you make the packages. In the checkout where you ran
  the first tests, the build compiles again only what the difference
  affects. After a change to a library or the compiler, that is
  everything.

After a header has changed, the build you test compiles again only the
directories that use the header. `release.py` doesn't rely on that. If any
header has changed since everything was last compiled, `release.py`
compiles everything again, which takes about 5 minutes.

`release.py` doesn't make this comparison, and doesn't run the tests.

Then make the packages:

```sh
python3 tools/release.py --packages v1.0p1
```

[Test them](#testing-before-publishing) as you do a release's, with
`v1.0p1` in place of `v1.1`. A fix has no diskettes of its own, so
`release-check.py` installs the new system with the last release's. Then
publish the packages, and push the tag:

```sh
python3 tools/pkg-publish.py -r .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
    http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/
git push origin v1.0p1
```

- `--packages` builds the system and makes the packages again. If a
  package's files differ from the server's only in their times, the
  package stays the server's version. So only the changed packages get
  the new version, and `pkg-publish.py` lists and uploads only those.
- Each changed file gets the current time, and the unchanged files keep
  their times, so `make` on the system sees a changed source as new.
- `pkg` compares versions as Debian does, so
  `1.0` < `1.0p1` < `1.0p10` < `1.1`.

## A release candidate

A release candidate is a release that people try before the release it
leads to. Its tag ends in `-rc` and a number, such as `v1.1-rc1`. You
make it as you do any release, with these differences:

- `release.py` gives its packages the version `1.1~rc1`, not `1.1-rc1`.
  `pkg` puts `1.1~rc1` before `1.1`, so a system that has the
  candidate's packages gets the release's with `pkg upgrade`. Without
  the `~` the candidate would count as newer than the release.
- Leave its packages in `testing`, and skip `pkg-publish.py -r`. Otherwise
  every system would get the candidate with its next `pkg upgrade`. Say in
  the notes that people who try the candidate need the `server` line
  above in `/etc/pkg.conf`. For a new install, they add it at the install
  diskette's `#` prompt, before they type `install`.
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

Every package goes to `testing` first, and from there to the server's own
list. The first command puts packages in `testing`, and the second
publishes what is there:

```sh
python3 tools/pkg-publish.py -t .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
    http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/ PACKAGE...
python3 tools/pkg-publish.py -r .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
    http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/
```

`testing` is a complete repository, `2.11BSD:1:i286/testing/` in the same
bucket, with the same signing key. With `-t`, `pkg-publish.py` fetches the
server's list and checks its signature. It adds a line to the list for
each new package, signs the new list, and runs `tools/pkg-upload.sh`,
which uploads the list to `testing` with every package that isn't there
yet. The server's own list doesn't change. Each `-t` starts from the
server's list, so `testing` holds only the packages you give, and those
that you gave the last time are dropped. If you give none, `testing` gets
the same list as the server.

With `-r`, `pkg-publish.py` fetches the new packages from `testing`, checks
them against its signed list, and uploads them with that same list and its
signature. So what is published is what was tested, byte for byte. If the
server's list has changed in the meantime, so that `testing` lacks one of
its packages or has an older one, `-r` is refused. Run `-t` and the tests
again.

With `-n`, `pkg-publish.py` stops before uploading and leaves the new
packages and list in `obj/pkg/site`. A package that is already on the
server is skipped if it is the same file. If it is a different file, it is
refused, because a new build needs a new version. That is also true of a
package that has been in `testing`.

The list names only the newest version of each package, so a new
package's line replaces its older version's line. The older package
stays on the server, unlisted. A package older than the one the list
names is refused.

`-d NAME` drops a package from the list. The package stays on the server,
but no `pkg` installs it any more. When `tools/pkg-base.py` stops making a
`base-` or `src-` package, because its files moved to another package, the
old name has to leave the list in the same publish as the new packages.
Otherwise a new system would install both. `pkg-publish.py` refuses to
publish a new package of the system's until you do this, and prints the
`-d` options to add. They go before `.env`:

```sh
python3 tools/pkg-publish.py -t -d base-lp .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
    http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/ obj/release/packages/*.pkg
```

Give the same `-d` options with `-r`.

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

A mirror is a copy of every file at the same paths, except those under
`testing`, updated with `index` and `index.sig` together. A mirror needs no key of its own.
