# The upstream branch

The `upstream` branch holds 2.11BSD exactly as Steven Schultz distributes
it. It has none of our changes, so `git diff upstream main` shows the
port and nothing else. This page explains how to add a new 2.11BSD patch
to the branch, which parts of 2.11BSD the port leaves out, and where the
branch came from.

## Taking a new patch

No new patch has been taken yet. Patch 501 will be the first.

1. Add the patch to `reference/MANIFEST` as `upstream/patches/NNN` and
   fetch it.
2. Read the patch. A 2.11BSD patch is a mail message that starts with a
   description and instructions, followed by some mix of context diffs,
   shell archives and uuencoded tar files. The instructions assume a
   running system and paths starting at `/`.
3. Check out `upstream` in a separate work tree
   (`git worktree add ../2.11BSD-upstream upstream`) and follow the
   instructions there by hand, treating the work tree as `/`. Skip steps
   that rebuild or install things. You can't apply changes to files that
   are not in `upstream`, so list those changes in the commit message.
4. Commit as "2.11BSD patch NNN", then merge `upstream` into `main`.

## What main leaves out

`main` builds everything in upstream's tree except the programs below.
Each one is specific to the PDP-11 or was only needed on the PDP-11:

| program | why |
|---|---|
| `gt307` | for a PDP-11 clock board |
| `rxformat` | formats an RX02 diskette; `flformat` does the same for PC diskettes |
| `bad144` | manages DEC's bad sector table; our disk drivers don't use the table to remap bad sectors |
| `acucntrl` | switches a DZ11 or DH11 serial line between dial-in and dial-out by changing the driver's data in `/dev/kmem`; `uucico` runs it only when built with `DIALINOUT`, which `uucp.h` does not set |
| `sysgen` | assigns addresses to Qbus and UNIBUS devices |
| `tp` | reads and writes DECtape format |
| `lib2648` | graphics for the HP 2648 terminal |
| `ctimed` | runs `ctime` in a separate process for programs too large to include it |
| `mkovmake`, `libstubs`, `strcompact`, `symcompact`, `symdump`, `symorder` | PDP-11 overlays and the PDP-11 kernel's symbol table |
| `m11`, `l11` | the Macro-11 assembler, written in Macro-11, and its linker |
| `libkern` | the parts of the C library that the PDP-11 kernel uses; the 286 kernel compiles its own (`sys/conf/Make.i286`) |
| `games/pdp` | written in PDP-11 assembly |

`mkhosts` is not installed either. Its Makefile runs but installs
nothing, as in 2.11BSD. The C library can be built with one of two
versions of the code that looks up host names, the one for `/etc/hosts`
(`net/hosttable`) or the one for `named`, and ours has the one for
`named` (`HOSTLOOKUP` in `lib/libc/Makefile`). `mkhosts` needs the
`/etc/hosts` version, so `mkhosts` does not link, and nothing would read
the database it makes.

The manual leaves out the pages for what is not on the system, such as
`ra(4)`, a PDP-11 disk controller. Their sources stay in `usr/src/man`
unchanged, and the Makefile in each section's directory lists only the
pages to install ([the manual](../usr/src/man/README.286)).

## Where it came from

The `upstream` branch comes from the patch level 500 install tape ("35th
Anniversary Edition", November 2026), `PL500.tap.bz2`, at
<https://www.tuhs.org/Archive/Distributions/UCB/2BSD/2.11BSD/Patches/>.
Each later patch is published as its own file in the same directory.
2.11BSD's maintainer also has a site, `ftp.2bsd.com`.

The tape is a SimH `.tap` image that holds nine files:

| file | contents | in `upstream` |
|------|----------|---------------|
| 0 | boot blocks | no |
| 1–4 | standalone `disklabel`, `mkfs`, `restor`, `icheck` (PDP-11 binaries) | no |
| 5 | the root file system, as a `dump` | no |
| 6 | tar of `/usr`: binaries, manual pages, `/usr/doc`, `/usr/include`, Ingres | only the parts with no source in `usr/src`: `include/`, `dict/`, `doc/`, `ingres/`, `pub/` and the scripts in `adm/`; also `share/font/`, which `usr/src` has as well |
| 7 | tar of `/usr/src/sys` | yes, as `usr/src/sys` |
| 8 | tar of the rest of `/usr/src` | yes, as `usr/src` |

In 2.11BSD, `/usr/include` is not under `/usr/src`, so it comes from
file 6. Most of `/usr/include`'s files are links into `/sys`, and `/sys`
is itself a link to `usr/src/sys`. The import adds that one link at the
top of the tree so the others work.

The first commit on `upstream` holds the source trees, which are files 7
and 8 and `/usr/include`. The second commit holds the rest of `/usr` that
has no source in `usr/src`, taken from file 6:

| path | contents |
|------|----------|
| `usr/dict` | the word lists `words`, `web2`, `web2a` and `connectives`, and `refer`'s papers |
| `usr/doc` | the troff sources of the manuals |
| `usr/ingres` | INGRES: its source, documentation and demo |
| `usr/pub` | `ascii`, `eqnchar` and `greek` |
| `usr/adm` | `daily`, `weekly` and `monthly`, the scripts `cron` runs |

The third commit holds `usr/share/font` from file 6, the font width
tables that `troff` uses for the phototypesetter. `usr/src/share/font`
has the same files, and its Makefile installs them, so `main` does not
keep the copy in `usr/share/font`.

These parts of the tape are not imported:

- PDP-11 programs and libraries, including INGRES's `bin/` and `lib/`.
- Files built from `usr/src` or from the imported files.
- The formatted manual pages, the games' data files and the rest of
  `/usr/share`.
- `spell`'s hashed word lists in `/usr/dict`, and `refer`'s indexes
  (`Ind.*`).
- `/usr/dict/spellhist`, which is a link to `/dev/null`.
- The logs in `/usr/adm`.
- Everything in the root dump (`/etc`, `/dev`, `/VERSION`, the `GENERIC`
  kernel). Reading the root dump needs a program that understands the
  old `dump` format, and no tool in this repository reads that format
  yet.

Git can't keep everything that is on the tape. It loses owners, time
stamps, empty directories, and file modes other than the executable bit.
The empty directories are each library's `profiled/` (where the Makefiles
put profiled object files), `usr.sbin/sendmail.MX/cf.named`, and INGRES's
`data/base`. A build has to create the `profiled/` directories.

## Checking the import

These commands import the tape again, onto a branch named
`upstream-check`, and compare that branch with `upstream`:

```sh
tools/fetch-reference.py PL500
tools/import-upstream.sh                  # builds the branch upstream-check
git diff --stat upstream-check~2 "$(git rev-list --reverse upstream | sed -n 1p)"
git diff --stat upstream-check~1 "$(git rev-list --reverse upstream | sed -n 2p)"
git diff --stat upstream-check "$(git rev-list --reverse upstream | sed -n 3p)"
git branch -D upstream-check
```

If the diffs print nothing, the three import commits match the tape.

## 2.11BSD's own papers

2.11BSD comes with papers that document the code we keep. They are in
`usr/doc`, as troff source. These are the ones that matter for the port:

| under `usr/doc/` | what |
|------|------|
| `2.10/kchanges.2.11`, `kchanges.2.10`, `setup.2.11` | what changed in the 2.11BSD kernel, and how to set up the system |
| `2.10/ovpap`, `ovtutorial` | how overlays work, in the kernel and in user programs |
| `2.10/assembler` | the PDP-11 assembler that `sys/pdp/*.s` is written for |
| `smm/02.config` | kernel configuration |
| `smm/14.fastfs`, `smm/15.net` | the file system and the networking implementation |
| `smm/19.porttour` | a tour of the portable C compiler |
