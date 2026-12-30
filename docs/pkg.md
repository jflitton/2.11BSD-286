# Installing software with pkg

`pkg` installs, upgrades and removes packages. A package is a program and
its files, which are installed and removed together. `pkg` downloads
packages from the project's server. Its commands follow those of
FreeBSD's `pkg`, and `man pkg` describes them all.

## Commands

```sh
pkg search                  # what the server has to add
pkg search editor           # those with "editor" in the name or comment
pkg install less            # install a package
pkg upgrade                 # bring every installed package up to date
pkg delete less             # remove a package
pkg info                    # what is installed
pkg info less               # what a package is, installed or not
pkg info -l less            # the files a package installed
pkg which less              # which package a command came from
pkg which /etc/ttys         # which package a file came from
pkg version -v              # installed versions against the server's
pkg check -s                # check installed files against their checksums
pkg add hello-1.0.pkg       # install from a package file
```

`install`, `upgrade` and `delete` show what they will do and ask before
doing it. Add `-y` to skip the question, or `-n` to only see what would
happen. `install` and `upgrade` fetch the server's list of packages
first.

`pkg check` compares each installed file with what `pkg` recorded when it
installed the file, and lists the files that have changed or are missing.
While it works, it shows which package it is checking, such as
`[12/103] Checking less`.
If it finds any in a package that came from the server, it ends with the
command that puts them back:

```
less-1.0: missing file /usr/local/less
To put the files back, type `pkg install -f less'.
```

## Updating the system

The system itself also comes as packages. The `base-` packages hold the
system, and the `src-` packages hold its sources, which go in `/usr/src`.
This means that `pkg upgrade` also installs fixes to the system as they
come out. If your system doesn't have the sources, `pkg install src` adds
them.

The `base-` packages belong together. Upgrading one of them upgrades the
rest, and `pkg delete` won't remove them unless you add `-f`.

Parts that a system can do without are in packages of their own, such as
`cc`, the C compiler, `text`, which has `nroff`, `games`, `news` and
`lp`, the printer spooler. `pkg install games` adds the games, and
`pkg delete games` removes them. An upgrade of the `base-` packages also
upgrades the ones of these that are installed. There is
[a list of all the packages](pkg-internals.md#the-systems-packages).

A package can need other packages. `cc` needs `include`, the headers, and
`clibs`, the libraries, so `pkg install cc` installs all three.
`pkg install` adds the ones that are not installed yet, and tells you
which. If a package needs a later version of one that you have,
`pkg install` upgrades that one first. `pkg delete` won't remove a
package that an installed package needs, and names that package. Delete
both, or add `-f`.

`pkg delete cc` leaves `include` and `clibs` installed, because you may
want them for something else. If no installed package needs them any
more, `pkg` says so, and gives the command that removes them:

```
Nothing installed needs include or clibs now.  To remove them, type
`pkg delete include clibs'.
```

An upgrade never replaces a settings file you have changed, such as
`/etc/rc.conf`. It puts the new version beside yours, as
`/etc/rc.conf.pkgnew`, and tells you so. When an upgrade installs several
packages, it lists these files again at the end, so you don't have to
look for them among the rest. Compare the two files and copy what you
need into yours.

If an upgrade stops part of the way, because the network failed or you
interrupted it, type `pkg upgrade` again. `pkg` removes nothing of the
system until all of the upgrade is installed, so a system that is only
partly upgraded still has all its files. If the machine was reset during
an upgrade, the next `pkg upgrade` says which package was being
installed, and tidies up after it.

If an upgrade includes a new kernel, type `reboot` to start using it. The
old kernel is kept as `/unix.old`. If the new one fails to start, type
`wd(0,0)unix.old` at the boot prompt, `:`, or `sd(0,0)unix.old` if you
start from a SCSI disk.

### What stays compatible

From version 1.0 on, you can rely on two things in every 1.x release:

- A program you built on version 1.0 runs on the new kernel, so you don't
  have to build it again after an upgrade.
- `pkg upgrade` brings a system from any 1.x release up to date. You
  don't have to go through the releases in between, or install the system
  again.

The inside of the kernel can change in any release. A program that reads
the kernel's own tables from memory, as `ps` does, therefore has to match
the kernel. `pkg upgrade` upgrades the programs of this kind that come
with the system along with the kernel. If you wrote one yourself, build
it again after an upgrade that includes a new kernel. A driver you wrote
may need changes before it works in the new kernel.

### Your own kernel

An upgrade can also replace a kernel that didn't come from a package,
such as one you built yourself, or one that `install` took from the
install diskette. When the server has a newer `base-kernel`,
`pkg upgrade` installs that kernel, even if yours is newer still. Before
it asks whether to go ahead, `pkg` tells you that the kernel is not the
one it installed:

```
/unix is not the kernel that base-kernel installed.
It will be replaced, and kept as /unix.old.
```

Your kernel becomes `/unix.old`, and the next upgrade of `base-kernel`
replaces that too. To keep your kernel, answer `n`, and copy it to a name
that `pkg` doesn't use before you upgrade:

```
cp /unix /unix.mine
```

To start it, type `wd(0,0)unix.mine` at the boot prompt, or
`sd(0,0)unix.mine` on a SCSI disk.

If you built the kernel yourself, it is better to build it again after
the upgrade, so that it has the new version's fixes as well as your
changes. Keep your settings in a configuration file of your own, such as
`MINE` ([Configuring the
kernel](building-and-testing.md#configuring-the-kernel)). Upgrades leave
that file alone. After an upgrade, type:

```
cd /usr/src/sys/conf; ./config MINE
cd ../MINE; make; make install
```

If you change the kernel's source files, keep a copy of your changes
outside `/usr/src`. Upgrading the `src-` packages replaces the files you
changed, and doesn't keep yours.

While the kernel isn't the package's, `pkg check` reports `/unix` as
changed, and says that `pkg install -f base-kernel` puts it back. That
command replaces your kernel with the package's.

## Other servers

`pkg` uses the project's server,
`http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/`, unless
`/etc/pkg.conf` says otherwise. In that file you can name a mirror, add a
signing key, or add another repository, which is a server with packages
of its own:

```
server http://mirror.example.com/2.11BSD:1:i286/
key 64-HEX-DIGITS
repo extra http://example.com/pkg/ 64-HEX-DIGITS
```

To install a package from a repository you added, give the repository's
name, as in `pkg install -r extra NAME`. After that, the package is only
ever upgraded from the same repository.

A repository can also be a directory on your own disk, or on a disk or
diskette you have mounted. Write its address as `file://` and the
directory's whole path:

```
server file:///mnt/packages/
```

`pkg` checks the packages there as it checks a server's.
