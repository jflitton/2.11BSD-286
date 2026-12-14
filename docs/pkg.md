# Installing software with pkg

`pkg` installs, upgrades and removes packages. A package is a program
and its files, installed and removed together. `pkg` fetches packages
over the network from the project's server. Its commands follow FreeBSD's
`pkg`; `man pkg` describes them all.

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

`install`, `upgrade` and `delete` show what they will do and ask
first: `-y` skips the question, `-n` only shows. `install` and
`upgrade` fetch the server's list of packages first.

## Updating the system

The system itself is packages: the `base-` packages hold the system,
and the `src-` packages its sources in `/usr/src`. So `pkg upgrade`
also installs fixes to the system as they come out. The `base-`
packages go together: upgrading one upgrades the rest, and
`pkg delete` keeps the `base-` packages unless given `-f`.
`pkg install src` adds the sources to a system without them.

Parts a system can do without are packages of their own, such as
`games`, `news` and `uucp`: `pkg install games` adds one, and
`pkg delete games` removes it. [The list](pkg-internals.md#the-systems-packages)
has them all.

- A settings file you changed, such as `/etc/rc.conf`, is kept. The
  new version goes beside it as `/etc/rc.conf.pkgnew`, and `pkg` says
  so. Compare the two and merge what you need.
- A new kernel runs after `reboot`, and the old one is kept as
  `/unix.old`. If the new kernel fails to start, type `wd(0,0)unix.old`
  (`sd(0,0)unix.old` on SCSI) at the boot prompt, `:`.

## Other servers

`pkg` uses the project's server,
`http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/`, unless
`/etc/pkg.conf` says otherwise. That file can name a mirror, add a
signing key, or add another repository (a server of packages):

```
server http://mirror.example.com/2.11BSD:1:i286/
key 64-HEX-DIGITS
repo extra http://example.com/pkg/ 64-HEX-DIGITS
```

A package upgrades only from the repository it came from.
`pkg install -r extra NAME` installs from a named repository.
