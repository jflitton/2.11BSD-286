# Contributing

Pull requests are welcome. This page has the rules for them, and links to
the documents that have the details. To report a problem, or a machine
the system works on, see [reporting a problem](docs/reporting.md). In
issues and reviews, be civil and criticise the code, not the person.

## What goes where

- The programs that come with 2.11BSD stay as they are, so that each one
  behaves as its manual page says. Change one only to fix a bug, to suit
  the compiler, or to set something that 2.11BSD leaves to each machine
  ([porting a program](docs/porting.md#upstreams-programs-and-the-ports-own)).
- New behaviour goes in a new program of the port's own, in
  `usr/src/local`, which installs in `/usr/local`. Its package is built
  and published once it is merged.
- Where 2.11BSD has a way of doing something, use it. For example,
  Makefiles use `install` and `DESTDIR`, `MAKEDEV` makes devices, and
  `dump` and `restor` make copies. Read how 2.11BSD does something before
  you add a new way.
- The `upstream` branch holds 2.11BSD exactly as distributed, with one
  commit per patch level. None of the port's changes go on it, so
  `git diff upstream main -- usr sys` shows everything the port changed
  ([the upstream branch](docs/upstream.md)).
- A program built on version 1.0 must run on the kernel of every 1.x
  release. You can add a system call, but don't change the executable
  format, a system call, or a structure that a system call uses in a way
  that stops such a program from working.
- `pkg upgrade` must work from every 1.x release. The `pkg` of an older
  release has to be able to read the server's list and upgrade itself,
  and the new version has to work with the older release's disks and
  settings files.
- Everything inside the kernel can change in any release. When you change
  something there, don't keep code for the old form. Programs that read
  the kernel's tables, as `ps` does, change with the kernel
  ([programs that read the
  kernel](docs/porting.md#programs-that-read-the-kernel)).

## Building and testing

- [Building and testing](docs/building-and-testing.md) has the setup,
  the build and the test suites.
- Before you send a change, run the test suites that cover it, with the
  system's own build and with the cross build
  (`sh tests/run.sh -t both SUITE...`). The table
  [which test a change wants](docs/building-and-testing.md#which-test-a-change-wants)
  names the suites for each part of the system, and
  [tests/README.md](tests/README.md) says what each suite checks.
- If you can test on a real machine, please say how it went, and name the
  machine and its cards.

## Writing

- Write comments, documents, commit messages and pull requests in plain,
  complete sentences, as you would explain the change to someone new to
  the project. Name the thing instead of writing "it" or "this" where a
  reader could ask which.
- When you add a comment to one of 2.11BSD's own files, start it with
  `80286:`. Never reword the comments that were already there.
- Keep a driver's messages short and factual, as Linux's are. Print the
  port, the interrupt, the model and the size, for example.

## Pull requests

- Start each task from the latest `main`, in a branch and a pull request
  of its own. If the task turns up something else to fix, put the fix in
  the same pull request.
- If users can see the change, update its documents in the same pull
  request. These are the manual page, the page in `docs/`, and, if a
  release shows the change, the README and the boot check in
  `tools/release.py`.
- The commit message says what changed and why, and which tests pass.
  The pull request says which tests ran, with which tools.

## AI assistance

You may use an AI coding tool. Each commit that one helped with ends
with a trailer that names the tool and the model:

```
Assisted-by: TOOL:MODEL
```

For example, `Assisted-by: Claude Code:claude-opus-5-5`. Do not list
the tool as a co-author. The change is yours: read all of it, test it,
and answer for it in review as if you had written it alone.

## License

The port's own work is under the BSD 3-clause license in
[LICENSE](LICENSE), and so is a contribution to it. Upstream's files
keep their own terms ([COPYRIGHT](COPYRIGHT)). A program brought into
`usr/src/local` keeps its own license, in a file beside its source.

Send only work you have the right to send under these licenses. Code
from leaked or proprietary sources, such as XENIX or System V, is not
accepted, not even one function of it.
