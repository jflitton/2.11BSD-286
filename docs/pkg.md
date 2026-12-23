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
pkg info -l less            # the files a package installed
pkg which /usr/local/less   # which package a file came from
pkg version -v              # installed versions against the server's
pkg check -s                # check installed files against their checksums
pkg add hello-1.0.pkg       # install from a package file
```

`install`, `upgrade` and `delete` show what they will do and ask before
doing it. Add `-y` to skip the question, or `-n` to only see what would
happen. `install` and `upgrade` fetch the server's list of packages
first.

## Updating the system

The system itself also comes as packages. The `base-` packages hold the
system, and the `src-` packages hold its sources, which go in `/usr/src`.
This means that `pkg upgrade` also installs fixes to the system as they
come out. If your system doesn't have the sources, `pkg install src` adds
them.

The `base-` packages belong together. Upgrading one of them upgrades the
rest, and `pkg delete` won't remove them unless you add `-f`.

Parts that a system can do without are in packages of their own, such as
`games`, `news` and `lp`, the printer spooler. `pkg install games` adds
the games, and `pkg delete games` removes them. There is
[a list of all the packages](pkg-internals.md#the-systems-packages).

An upgrade never replaces a settings file you have changed, such as
`/etc/rc.conf`. It puts the new version beside yours, as
`/etc/rc.conf.pkgnew`, and tells you so. Compare the two files and copy
what you need into yours.

If an upgrade includes a new kernel, type `reboot` to start using it. The
old kernel is kept as `/unix.old`. If the new one fails to start, type
`wd(0,0)unix.old` at the boot prompt, `:`, or `sd(0,0)unix.old` if you
start from a SCSI disk.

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
