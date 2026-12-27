"""Check that the commands in the documentation can be started.

usage: check.py

Every page (*.md) in the repository is read, for its code blocks and for the
`code` in its sentences.  Two things are checked:

- a script or program in tools/ or tests/ that a page names is there;
- one that a command starts by its own name, as in `tools/mkfd.py x.img`,
  has its execute bit in git and a #! line.  Without them the shell says
  "Permission denied".  `python3 FILE`, `sh FILE` and `. FILE` need neither.

A name alone in a sentence, with no arguments, is not a command.  Nothing is
run, so this does not say that a command does what the page says it does.
"""
import re
import subprocess
import sys

NAME = re.compile(r"(?:\./)?((?:tools|tests)/[\w./-]*\w)$")
SETTING = re.compile(r"\w+=")
JOINS = ("|", "||", "&&", ";", "(")


def spans(text):
    """(line number, code, whether in a block) for the code on a page."""
    rest, block, joined, start = [], False, "", 0
    for n, line in enumerate(text.split("\n"), 1):
        fence = line.lstrip().startswith("```")
        rest.append("" if fence or block else line)
        if fence:
            block = not block
        elif block:
            start = start if joined else n
            joined += line
            if joined.endswith("\\"):
                joined = joined[:-1] + " "
                continue
            yield start, joined, True
            joined = ""
    rest = "\n".join(rest)
    for m in re.finditer(r"`([^`]+)`", rest):
        yield rest.count("\n", 0, m.start()) + 1, m.group(1), False


def words(code):
    """The words of a command line, without its comment and quotes."""
    code = re.sub(r"(^|\s)#.*", "", code)
    return re.sub(r"(;|&&|\|\|?|\()", r" \1 ", code).replace("'", " ").replace('"', " ").split()


def main():
    modes = {}
    for line in subprocess.check_output(["git", "ls-files", "-s"], text=True).splitlines():
        about, path = line.split("\t")
        modes[path] = about.split()[0]
    dirs = {p[:i] for p in modes for i, c in enumerate(p) if c == "/"}
    pages = sorted(p for p in modes if p.endswith(".md"))
    named = started = bad = 0
    for page in pages:
        with open(page) as f:
            text = f.read()
        for n, code, block in sorted(spans(text)):
            command = True      # the next word is what the shell starts
            line = words(code)
            for word in line:
                first, command = command, word in JOINS or command and bool(SETTING.match(word))
                m = NAME.match(word)
                if not m or m.group(1) in dirs:
                    continue
                path = m.group(1)
                named += 1
                if path not in modes:
                    print("%s:%d: there is no %s" % (page, n, path))
                    bad += 1
                elif first and (block or len(line) > 1):
                    started += 1
                    with open(path, "rb") as f:
                        script = f.read(2) == b"#!"
                    if modes[path] != "100755" or not script:
                        print("%s:%d: %s cannot be started by its name" % (page, n, path))
                        bad += 1
    print("tests/docs: %d pages name %d files in tools and tests, and start %d by name: %s" % (
        len(pages), named, started, "%d wrong" % bad if bad else "all can be"))
    sys.exit(1 if bad or not started else 0)


main()
