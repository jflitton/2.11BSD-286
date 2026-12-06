# pkg

`pkg` installs, upgrades and removes packages: programs and their files,
made to be installed together. It gets them from repositories, servers
whose signed lists say what they have, or from package files. Its
commands and what they print follow FreeBSD's `pkg(8)`. Its manual page
is `pkg(8)`; its source is in `usr/src/local/pkg`.

`pkg` began as the package manager of the A/UX port aux-3-forge (pkg
0.6). The port to the 286 changed its cryptography for a 16-bit machine,
its commands and formats for FreeBSD's, and its server.

## Using it

```sh
pkg install gzip        # from the repositories, after updating their lists
pkg upgrade             # every installed package that has a newer version
pkg delete gzip
pkg info                # what is installed
pkg info -l gzip        # the files it installed
pkg search '^g'         # what the repositories have
pkg version -v          # installed packages against the repositories
pkg which /usr/local/gzip
pkg check -s            # installed files against their checksums
pkg add hello-1.0.pkg   # from a package file
```

`install`, `upgrade` and `delete` show what they will do, and ask; `-y`
goes ahead without asking, `-n` only shows. `install` and `upgrade`
update the lists first, unless `-U`.

The repository `main` is built in: `http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/`,
with its key. The address names the system its packages are for, as
FreeBSD's does: an ABI of 2.11BSD, its first version, on the i286.
`/etc/pkg.conf` can name another server for main, more keys, and other
repositories:

```
server http://mirror.example.com/2.11BSD:1:i286/
key 64-HEX-DIGITS
repo extra http://example.com/pkg/ 64-HEX-DIGITS
```

A package that is installed follows the repository it came from:
`upgrade` takes its new versions from there only. `install -r REPO`
takes a package from another.

## Packages

A package is a tar archive compressed by gzip, named
`NAME-VERSION.pkg`. Its first file is `+PKG`, which describes it; the
rest are its files, by their paths from `/`, without the leading `/`.

`+PKG` is lines of a key, a space and a value. Lines starting with `#`
are comments. `tools/pkg-build.py` writes the first six:

| key | |
|---|---|
| `format` | 1, or 2 for a package with a hard link, a `config` line or a `kernel` line, which `pkg` 0.8 first reads |
| `name` | lower-case letters, digits and `+ - . _`, starting with a letter or digit, at most 64; not ending in `.pkg` |
| `version` | letters, digits and `+ - . _ ~`, at most 64. Versions compare as Debian's do: `1.10` is after `1.9`, and `1.0~rc1` before `1.0` |
| `comment` | one line saying what it is |
| `abi` | the system it is for: `2.11BSD:1:i286`. `pkg` refuses any other |
| `flatsize` | the bytes its files take |
| `origin`, `www`, `maintainer`, `licenses`, `prefix` | shown by `pkg info` |
| `desc` | a line of the description, as many as it has |
| `shell` | a program in the package that is a login shell, as a path from `/`, as many as it has |
| `config` | a file of the package that the system may change, its settings, as a path from `/`, as many as it has ([below](#settings-and-the-kernel)) |
| `kernel` | a file of the package that is a kernel ([below](#settings-and-the-kernel)) |

`pkg` keeps keys it does not know, and shows them nowhere. It adds each
`shell` to `/etc/shells` when it installs the package, and takes it out
when it removes it. It refuses to remove a shell, or upgrade to a
version without it, while it is someone's login shell.

A file must be a regular file, a directory, a symbolic link, or another
name for a file before it in the package (a hard link). A path
must not have `.` or `..` in it, or anything in `/var/db/pkg`, or start
with `+`. `pkg` will not install a file where there is one already,
unless an older version of the same package put it there. It writes
each file under a temporary name in its own directory, and renames them
into place only once the whole package has been read and checked: a
package that fails leaves nothing behind.

### Making one

```sh
tools/pkg-build.py DIR OUTDIR
```

`DIR` holds `+PKG`, with at least `name`, `version` and `comment`, and
the files laid out as they are installed: `DIR/usr/local/hello` becomes
`/usr/local/hello`. A `+DESC` file there is the description. Files keep
their modes and times, and are owned by root. A file with several names
goes in once, with the other names as links to it. The output is the same
each time for the same `DIR`. A name in a path may be 63 bytes at most,
as on 2.11BSD, and a whole path 255.

## The package list

A repository is a directory of files: the packages, `index` listing them
and `index.sig` signing it. `tools/pkg-repo.py index DIR KEY` writes
both:

```
pkg-index 2
date 1796490349
hello	1.0	304	36	f96429ac...	All/hello-1.0.pkg	Prints a greeting
```

After the first two lines, each line is a package: its name, version,
size, `flatsize`, BLAKE2s-256 hash, path in the repository and comment,
separated by tabs. The date is when the list was made, in seconds since
1970. The first line says the list's format: 2, which `pkg` 0.8 reads,
as it does 1. `pkg` 0.7 refuses a list of format 2 ("for a newer pkg;
upgrade pkg") rather than fetch a package it cannot install
([below](#pkg-itself)). `pkg` refuses a list older than the one it has
from the same address (`update -f` takes it), so no one can keep
updates from a machine by sending it an old list.

`index.sig` has a line for each key that signs the list: `ed25519`, the
public key and the signature, in hex, separated by tabs. What is signed
is the BLAKE2s-256 hash of `index`. A list is taken if one line is a
good signature by a key `pkg` trusts for that repository. A list that
has not changed since the last update is not checked again.

On a 10 MHz 286, checking a signature takes 4.8 seconds, and BLAKE2s
hashes 16 KB a second. Ed25519 there works in 16-bit limbs, with the
field multiplication in assembly (`fe.s`), as is BLAKE2s's compression
function (`b2s.s`). SHA-512 runs only inside Ed25519, over 96 bytes.

## What pkg keeps

In `/var/db/pkg`:

- `installed/NAME`, a record of each installed package: its `+PKG`
  lines, when it was installed, from where, and a line for each file
  and directory it made. A file's line has its mode, owner, group, size
  and CRC-32, which `check -s` compares.
- `lists/NAME`, each repository's list, and `servers`, which says whose
  lists those are, their key and their date.
- `download`, where packages are fetched to, and removed once
  installed.
- `lock`, while a `pkg` changes things.

## The repository

The server is an S3 bucket behind CloudFront, answering plain HTTP. The
tools are in `tools/` and run from the top of the tree.

### The key

The secret key is in `.env` at the top of the tree, as
`PKG_KEY=ed25519-secret ...`; git ignores `.env`. Keep a copy of it
somewhere safe: without it, no new list can be signed that the
`pkg`s already out there will take. Its public key is in
`usr/src/local/pkg/defaults.h`.

`tools/pkg-repo.py keygen FILE` makes a key. To change keys, add the new
public key to `defaults.h` beside the old, and release that `pkg`;
or put the new key in `.env` as `PKG_KEY` and the old as `PKG_OLD_KEY`,
and the tools sign with both until no one needs the old one.

### Publishing

```sh
tools/pkg-publish.py .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
    http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/ PACKAGE...
```

`pkg-publish.py` fetches the server's list and checks its signature,
fetches every package it names and checks each against it, adds the new
packages under `All/`, lists and signs them all again, and runs
`tools/pkg-upload.sh` to upload. `-n` stops before uploading and leaves
the result in `obj/pkg/site`. A package already there is fine if it is
the same file, and refused if not: a new build needs a new version.

The first list on a server is made by hand: build the packages into
`SITE/All`, run `tools/pkg-repo.py index SITE .env`, then
`tools/pkg-upload.sh SITE s3://BUCKET/DIR http://SERVER/DIR/`.

`pkg-upload.sh` uploads the new packages, reads each back through the
server, then uploads `index.sig` and `index`. It needs the AWS CLI,
signed in.

### What a server needs

- Plain HTTP, without a redirect to HTTPS. `pkg` cannot use HTTPS. The
  lists are signed and give each package's hash, so HTTP is enough.
- `index` and `index.sig` not cached, or only briefly: `pkg` reads them
  as a pair. `pkg-upload.sh` uploads them with `no-cache`.
- Packages may be cached for ever: a package never changes once it is
  up. `pkg-upload.sh` gives them a year.
- A missing file must be a 404, not a 403: a missing `index.sig` means
  the list is not signed.

A mirror is a copy of every file at the same paths, updated with
`index` and `index.sig` together. It needs no key of its own.

## pkg itself

`pkg` is a package too, made from the build by `tools/pkg-self.py`:
`/usr/local/pkg` and its manual page. The build records it in each root
it makes as installed from main (`tools/build/build.sh`), so a system
from a release or a card upgrades `pkg` with `pkg upgrade`. `pkg`
upgrades itself before anything else, then runs the new `pkg` to do the
rest.

```sh
tools/pkg-self.py package obj/nbuild/dest DIR   # DIR/pkg-VERSION.pkg
```

`pkg` 0.7, in release v0.5, cannot install a file of 64K or more: it
cut each piece of a file to 16 bits of what was left, and so never
finished one. Every `pkg` from 0.8 on is larger than that, so 0.7
cannot upgrade itself. A system of v0.5 gets a newer `pkg` from a newer
release: its image, or its `/usr/local/pkg` copied over.

## The system's packages

The system's own files are packages too, as FreeBSD's are with
pkgbase. A fix to the system goes out as a new version of the packages
it changes, and `pkg upgrade` installs it. `tools/pkg-base.py` cuts a
root's proto (`obj/nbuild/root.proto`) into packages by path:

| package | what it has |
|---|---|
| `base-kernel` | `/unix`, `/boot`, `/mdec` |
| `base-root` | `/bin`, `/sbin`, `/etc`, `/dev`'s `MAKEDEV`, the empty directories, the spool and log directories |
| `base-dev` | the compiler's passes, the libraries, `/usr/include` |
| `base-usr-bin`, `base-ucb`, `base-usr-sbin` | the commands in `/usr/bin`, `/usr/ucb`, and `/usr/sbin` with `/usr/libexec` |
| `base-games`, `base-new`, `base-local`, `base-learn`, `base-share` | `/usr/games`, `/usr/new`, `/usr/local` but `pkg`, `learn`, and `/usr/share`, `/usr/dict`, `/usr/pub` |
| `base-man`, `base-man-dev` | the manual; its sections 2 and 3 |
| `src-bin`, `src-sys`, ... | the sources, one package for each directory of `/usr/src` (`tools/srcmk.py`) |

`pkg install -x '^base-'` installs the system without its sources.
`pkg` stays a package of its own. Left out are the devices, which
`MAKEDEV` makes, and `/var/db/pkg`.

A release's image has the packages of its version installed: its
`/var/db/pkg/installed` has their records (`pkg-base.py records`). The
same diskette that restores a dump installs them over the network
([installing](install.md#over-the-network)).

### Settings and the kernel

A system's settings are its own, and an upgrade must not undo them.
`+PKG` names those files in `config` lines: in `/etc` every file but a
program, and `.profile`, `/root`, `/var`, `/usr/adm`, `/usr/spool`, the
`whatis` files and the games' scores. For each, an upgrade:

- replaces it if it is as the last version installed it;
- leaves it if it is already the new version's, or if the new version
  has not changed it;
- otherwise leaves it, and writes the new version's beside it as
  `FILE.pkgnew`, saying so: `/etc/rc.conf was changed here, so it is
  kept: the package's new one is /etc/rc.conf.pkgnew`.

`delete` keeps a config file that was changed, and `check` passes over
them all.

`base-kernel`'s `kernel /unix` line makes `pkg` keep the kernel it
replaces as `/unix.old`, as the kernel's Makefile does, and say that
the new one runs once the system is started again.

### A fix

A fix between releases is a new version of the packages it changes,
such as `0.6p1`. Commit it, tag it `v0.6p1`, then:

```sh
tools/release.py --packages v0.6p1
tools/pkg-publish.py .env s3://bsd286pkg-zerobytesfree-org/2.11BSD:1:i286 \
    http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/ obj/release/packages/*.pkg
```

`release.py --packages` builds the system, fetches the newest version
of each system package from the server, checked against its signed
list (`pkg-base.py previous`), and makes the packages again into
`obj/release/packages`. One whose files are all the same as the
server's, but for their times, is the server's again, so only the
packages the fix changed get the new version, and `pkg-publish.py`
uploads only those. It lists them. A file the fix changed gets the
time now, and the others keep theirs, so `make` on the system sees a
changed source as new. Versions compare as Debian's: `0.6` < `0.6p1` <
`0.6p10` < `0.7`.

## On the 286

`pkg` is a large-model program ([memory model](memory-model.md)): what
it holds of a package grows with the package, and the system's packages
have hundreds of files. A record is read and written a line at a time,
so it may be any size. A package list is read whole, and may be 32,000
bytes, some 300 packages. `+PKG` may be 4K. `fe.s` and `b2s.s` take far
pointers and return far. Packages are unpacked by `/usr/local/gunzip`,
in a process of its own.

On a 10 MHz 286, `pkg update` takes 5 seconds when the list has changed
and 0.2 when it has not, and installing a small package a second.

## Tests

`tests/pkg` builds `pkg` for the host, and runs it against repositories
made by the tools and served on the host: over 180 checks of every
command, the formats, the signatures and old lists, servers that
misbehave, files in the way, login shells, hard links, config files and
kernels. Then it makes the system's packages from the build's root and
the sources, installs them all, and checks that they give back the
root and the sources, file for file; and it upgrades them with a fix.
`tests/programs` has `pkg` install, upgrade, check and remove packages
on the 286, a file of 64K among them, and checks the record of `pkg`
itself.

`tests/netinstall` has the system make the install diskette. A
machine with it, a blank disk and an NE2000 on 86Box's network is
booted, and installs [over the network](install.md#over-the-network),
from the system's packages made from the build's root and served from
the host with a key of the test's own. The disk must have nothing
wrong with it, and must hold what the build's root has, but for
`pkg`'s records. Started from that disk alone, `pkg check -a` must find
every file as it was installed.
