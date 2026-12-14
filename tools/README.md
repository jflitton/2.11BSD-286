# Tools

The scripts the build, the tests and releases use. They run on the
host, from the top of the tree. [Building and
testing](../docs/building-and-testing.md) shows the ones a change needs.

| tool | does |
|------|------|
| `tools/fetch-reference.py` | fetches `reference/` from the manifest |
| `tools/install-watcom.sh` | installs the cross-compiler for this host into `toolchain/` |
| `tools/env.sh` | when sourced, puts the toolchain on `PATH` |
| `tools/cc286`, `tools/cc286.h` | compile one C file with the cross compiler, in the system's memory model and calling convention |
| `tools/cc` | compiles programs and links them with the C library, as `cc` would; with `-ccom`, uses the system's own compiler, assembler and linker ([toolchain](../docs/toolchain.md)) |
| `tools/ncc` | compiles one file with the system's own preprocessor, compiler and assembler, as built for the host |
| `tools/ar.py` | makes a library from the system's object files, with its table of contents, as `ar` and `ranlib` do |
| `tools/ccproto.py` | lists `/usr/include` for the root file system |
| `tools/commonize.py` | turns an object file's uninitialised variables into common symbols, as the tree's C code expects |
| `tools/mkerrlst.py` | makes `/etc/syserrlst`, the system's error messages |
| `tools/strfile.py` | makes `fortune`'s table of fortunes, as `strfile -r` does |
| `tools/initdeck.py` | packs `monop`'s cards, as `initdeck` does |
| `tools/setfiles.py` | makes `phantasia`'s character and grail files, as its `setfiles` does when it is installed |
| `tools/mkpasswd.py` | makes `/etc/passwd` and the password database from `master.passwd`, as `mkpasswd -p` does |
| `tools/mkaliases.py` | makes the database for `/etc/aliases`, as `newaliases` does |
| `tools/mktermcap.py` | makes the terminal capability file, as `share/termcap`'s Makefile does |
| `tools/runinv.py` | makes the index `refer` searches `/usr/dict/papers` with, as its `runinv` does |
| `tools/lorder.py` | prints what the system's `lorder` prints for a set of object files |
| `tools/srcmk.py` | writes the system's own `/usr/src`, for building it on the system ([building on the 286](../docs/building-on-the-286.md)) |
| `tools/pkg-build.py` | makes a package for `pkg` from a directory ([how pkg works](../docs/pkg-internals.md)) |
| `tools/pkg-repo.py` | makes the signing key of a repository, and its signed package list; `tools/ed25519.py` signs |
| `tools/pkg-publish.py`, `tools/pkg-upload.sh` | add packages to the repository in S3, and upload a signed list and its packages there |
| `tools/pkg-self.py` | makes `pkg`'s own package from the build, and the root's record of it as installed |
| `tools/pkg-base.py` | makes the system's own packages from a root's proto and the sources', their records as installed, and fetches the newest of them from the server ([how pkg works](../docs/pkg-internals.md#the-systems-packages)) |
| `tools/build/` | builds the system on the host with the system's own Makefiles. It holds `build.sh`, which `make -C usr/src` runs, and versions of the system's commands that run on the host (the C compiler and the rest). Each of these commands puts what `make install` installs into a separate root, and records the mode, owner and group the file would have on the system (`proto.py` lists that root for `mkfs.py`) |
| `tools/ne2aout.py` | converts wlink's output to the system's executable format; `--dump` prints the contents of an executable |
| `tools/stack.asm` | a program's stack, for the cross compiler's linker: `tools/cc` links it after the start-up code, so the stack is the bottom of the data segment, below the data, as the system's own `ld` puts it ([executable format](../docs/executable-format.md)) |
| `tools/mkfd.py` | makes a bootable diskette image from an executable, optionally with a file system image for the kernel's RAM disk |
| `tools/mkfs.py` | makes a file system image from a list of files, with their modes, owners and groups |
| `tools/mkdisk.py` | makes a hard disk image: with or without a partition table, a label, partitions, and the boot sectors |
| `tools/fsck.py` | checks a file system in an image without changing it, prints a file from it, or lists its contents |
| `tools/findcodes.py` | writes `/var/db/find.codes`, the database `find` *name* searches, for a disk's file systems, as the system's `updatedb` would write it; `release.py` puts one in the release's root |
| `tools/card.py` | builds a new system image for a SCSI card emulator (ZuluSCSI, BlueSCSI) and writes it to the card, carrying over the machine's own files from the card's old image; one command ([on a real machine](../docs/building-and-testing.md#on-a-real-machine)) |
| `tools/release.py` | makes a release: builds the system, makes the system's packages, the SCSI disk image and the 86Box machine that runs it, boots the image on that machine, has the system make the install diskettes, and zips them ([releases](../docs/release.md)); with `--packages`, the packages of a fix |
| `tools/kpatch.py` | changes a variable, or one word of a variable, in an executable file, by name |
| `tools/dsfree.py` | says how many bytes of an executable's data segment are free; the kernel's build prints this for the kernel, whose near data must fit in one 64K segment |
| `tools/kprof.py` | shows where the system spent its time: the functions, in the kernel and in programs, that the samples of the emulated processor taken by `runtest.py --profile` fell in, and with `-c` which functions called a kernel function such as `copy` |
| `tools/kstack.py` | says how much of each kernel stack the running kernel has used; `runtest.py` writes the report to `stacks.txt` at the end of a run when `STACKS` in the environment names the kernel: `STACKS=obj/nPC/unix sh tests/run.sh system` ([slots](../docs/processes.md#slots-the-user-structure-and-kernel-stack)) |
| `tools/stackuse.py` | estimates how deep each program's calls go into its stack, from its code, and names the programs whose deepest calls may need more stack than they have (`ld -stack`); the build runs `stackuse.py` on the programs the build keeps with their symbols, `obj/nbuild/syms` or `obj/build/syms`, and prints what it finds. `-a` lists every program, with its deepest chain of calls |
| `tools/strip.py` | copies an executable file without its symbol table, as `strip` would; the programs in the root file system are such copies, unless the root is made with `STRIP=no` |
| `tools/farlint.py` | looks for far pointers that kernel code truncates without the compiler noticing |
| `tools/lmlint.py` | checks a program before it is converted to the large model: a `0` used as a pointer, or a pointer used as an `int`, where no prototype gives the type; a call to an undeclared function that returns a pointer; and calls whose number of arguments differs from the definition |
| `tools/preflight.py` | checks a program before it is built: code the compiler rejects, calls that disagree with a definition in another file or in the library, lines that match problems seen before, and whether it links and how large it is |
| `tools/netcheck.py` | checks the kernel's object files, from either compiler, for calls and references between the kernel and the network code that do not switch the data segment; runs at every link |
| `tools/layouts.py` | compares how the two compilers lay out each structure and union in the headers and in the programs' sources, in each memory model; also compares the host tools' structures with both compilers' layouts (`tests/layouts`) |
| `tools/untap.py` | splits a SimH `.tap` tape image into its files |
| `tools/tar2git.py` | commits tar archives to a branch without unpacking them |
| `tools/import-upstream.sh` | rebuilds the `upstream` import from the tape, to check it |

