# Contributing

Pull requests are welcome. This page has the rules. The documents it
links have the details. In issues and reviews, be civil: criticise the
code, not the person.

## What goes where

- Upstream's programs stay as 2.11BSD has them, so that each behaves as
  its manual page says. Change one only to fix a bug, to suit the
  compiler, or to set what upstream leaves to each machine
  ([porting a program](docs/porting.md#upstreams-programs-and-the-ports-own)).
- New behaviour goes in a new program of the port's own, in
  `usr/src/local`, which installs in `/usr/local`. Its package is built
  and published once it is merged.
- Where 2.11BSD has a way of doing something, use it: `install` and
  `DESTDIR` in Makefiles, `MAKEDEV` for devices, `dump` and `restor` for
  copies. Read how upstream does a thing before adding a new way.
- The `upstream` branch is 2.11BSD exactly as distributed, one commit
  per patch level. Nothing of the port's goes on it, so
  `git diff upstream main -- usr sys` is the port
  ([the upstream branch](docs/upstream.md)).
- Until 1.0 the system keeps no backward compatibility. Change a format
  or an interface outright, with no code for the old one and no
  migration path.

## Building and testing

- [Building and testing](docs/building-and-testing.md) has the setup,
  the build and the test suites.
- Before you send a change, run the test suites that cover it, with the
  system's own build and with the cross build
  (`sh tests/run.sh -t both SUITE...`). The table
  [which test a change wants](docs/building-and-testing.md#which-test-a-change-wants)
  names the suites for each part of the system, and
  [tests/README.md](tests/README.md) says what each suite checks.
- A result on a real machine is welcome. Name the machine and its cards.

## Writing

- Write short, plain sentences, in comments, documents, commit messages
  and pull requests. Name the thing instead of writing "it" or "this"
  where a reader could ask which.
- In an upstream file, start each note of the port's with `80286:`.
  Never reword upstream's own comments.
- A driver's messages are short and factual, as Linux's are: the port,
  the interrupt, the model, the size.

## Pull requests

- One task per branch and per pull request, branched from the latest
  `main`. A fix the task turns up goes in the same pull request.
- A change users can see carries its documents in the same pull
  request: the manual page, the page in `docs/`, and, if a release
  shows it, the README and the boot check in `tools/release.py`.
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
