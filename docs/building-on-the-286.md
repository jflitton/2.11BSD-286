# Building the system on the 286

The 286 can build all of the system from its sources: the kernel, the
programs that load the kernel, the libraries, the programs and the
manual. Each part comes out byte for byte the same as the host's build.
All of it takes about 12 hours on a 10 MHz 286, so usually you build
only the part you changed.

## Getting the sources

The sources go on `/usr/src`, which needs room for what is built beside
the sources. `/sys` is another name for `/usr/src/sys`.

- The release's disk has the sources, on partition `d`, mounted on
  `/usr/src`.
- On another system, install the sources with `pkg install src`.
- From the repository, `tools/srcmk.py` and `tools/mkfs.py` make a file
  system of the sources, for partition `d` of a disk image
  (`tools/mkdisk.py ... d=obj/src.fs`):

  ```sh
  python3 tools/srcmk.py obj/src          # obj/src/proto
  python3 tools/mkfs.py -s 64000 obj/src/proto obj/src.fs
  ```

## Building everything

As root:

```sh
cd /usr/src; make build; make installsrc         # all but the kernel
cd /usr/src/sys/i286stand; make; make install    # /boot, the boot blocks
cd /usr/src/sys/PC; make; make install           # the kernel
```

`make build` is upstream's. It builds the C library and the compiler,
then builds both again with themselves, then the other libraries, and
then the programs and the manual with them. `make installsrc` installs
the programs and the manual. The kernel and the boot programs are built
separately, as upstream's are.

## Building one part

`make; make install` in a directory builds and installs that part
alone:

| in | `make` makes | `make install` |
|---|---|---|
| `sys/i286stand` | `boot`, `memtest`, `hdboot.bin`, `flboot.bin`, `mbr.bin`, `fdboot.bin` | `/boot`; `/memtest`; `/mdec/wduboot`, with `sduboot` as another name for it; `/mdec/fluboot` |
| `sys/conf`, `./config PC` | `sys/PC`: its Makefiles, the device counts and `param.c`; and `sys/h/localopts.h` | |
| `sys/PC` | `unix`, and `unix.map` | `/unix`, owner root, group `kmem`, mode 744; the previous kernel becomes `/unix.old` |
| `lib` | the compiler and the C library, as `lib/ccom`, `lib/c2`, `lib/cpp` and `lib/libc` build them | |
| `lib/ccom`, `lib/c2`, `lib/cpp` | `c0` and `c1`; `c2` and `c2l`; `cpp`, and `cpp.0` | `/lib`, keeping the previous ones as `oc0`, `oc1`, `oc2` and `oc2l`; `/usr/man/cat1/cpp.0` |
| `lib/libc` | `libc.a`, `libc_m.a`, `libc_l.a`, and `crt0.o` for each model in `i286/csu`; `libc_p.a` and `mcrt0.o`, for profiling | `/lib`, `/lib/m`, `/lib/l`; `libc_p.a` in `/usr/lib` |
| `usr.lib` | each library, for each model, beside its sources | `/usr/lib`, `/usr/lib/m`, `/usr/lib/l` |
| `share` | `termcap`; `zic` and `zdump` ([what is not a program](build-internals.md#what-is-not-a-program)) | `/usr/share`: `misc`, `tmac`, `me`, `ms`, `tabset`, `learn`, `zoneinfo`; `/etc/termcap`, a symbolic link; `zic` and `zdump` in `/usr/sbin` |
| `bin`, `sbin`, `libexec`, `ucb`, `usr.bin`, `usr.sbin`, `games`, `local`, `new` | each program, beside its sources, and its manual page | each program where upstream's Makefile installs it, with the mode, owner and group the Makefile gives |
| `man` | the pages in `man1` to `man8` | `/usr/man/cat1` to `cat8`, with links for their other names; `/usr/man/whatis` |

`make` in a program's own directory, such as `/usr/src/bin/sed`, builds
only that program. `make clean` in any of these directories removes
what was built.

## The kernel

```sh
cd /usr/src/sys/conf; ./config PC       # only after changing conf/PC
cd /usr/src/sys/PC; make; make install
```

The new kernel runs after `reboot`, and the old kernel is kept as
`/unix.old`. If the new kernel fails to start, type `wd(0,0)unix.old`
(`sd(0,0)unix.old` on SCSI) at the boot prompt, `:`. To make a kernel of
your own, see [Configuring the
kernel](building-and-testing.md#configuring-the-kernel).

## How long it takes

On a 10 MHz 286 with 4 MB, as 86Box emulates it:

| | time on the 286 |
|---|---|
| `/boot`, the boot blocks and the kernel | 37 minutes |
| the C library, for each model | 20 to 25 minutes |
| the other libraries, for all three models | 24 minutes |
| the programs | 7 hours 10 minutes |
| installing the programs | 7 minutes |
| building and installing `share` and the manual | 2 hours 40 minutes |
| all of it | 12 hours |

The compiler handles about 20 lines a second. Among the programs,
`tcsh`, `ex`, `hack`, `sendmail` and `window` each take half an hour or
more.
