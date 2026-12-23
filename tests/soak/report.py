#!/usr/bin/env python3
"""Report on a soak: what the system's counters did over the hours.

usage: report.py DIRECTORY

DIRECTORY is where tests/soak/run.sh ran, such as obj/tests/soak-n.  The
report is made from serial.txt there, which holds what the system
printed, and from marks.txt, which holds the emulated machine's time at
the start of each cycle.  serial.txt grows during a run, so the report
can be made while the run goes on, and then covers the cycles so far.
The report is printed, and written to report.txt in DIRECTORY.

The table has a line for each time the system printed its counters
(tests/soak/guest/sample.sh): before the first cycle, as cycle 0, and
after each cycle, with nothing running.  Its columns:

    files, procs, inodes, texts
                the entries in use in the kernel's tables
    kept        the programs whose text the kernel keeps, in memory or
                on the swap device, to start them sooner the next time
    mbufs, pages
                the network's buffers in use, small and large
    swap        K of the swap area in use
    free        K of memory free
    root, work  K in use on the root and work file systems
    slots       the fewest slots of the kernel's process table that were
                free at any moment of the cycle ("slots watch")

After the table come the processes of that moment, for the cycle with
the fewest free.

After the table come the reasons the run fails, if any:

  - the run did not reach its end;
  - a check wrote something other than it must, a hog read back a word
    it did not write, or fsck found fault with the work file system;
  - the kernel or a program printed a complaint (TROUBLE, below);
  - a counter that should return to the same value leaked.  With six
    cycles or more, the cycles are cut into three parts.  Files, procs,
    mbufs, pages or swap leaked if the counter's lowest value rose from
    the first part to the second and again from the second to the
    third.  Memory leaked if the most that was free fell both times.
    The lowest and the most are used because a daemon that happens to
    be at work when the counters are printed moves them for that cycle
    alone.  One rise is not a leak, and the report only says where it
    was: the kernel keeps the text of each program that has run until
    it needs the room, so the first run of one more program moves swap
    and free memory once, and the column kept goes up by one;
  - the work file system, which every check leaves empty, has more in
    use after a cycle than before the first;
  - a process that ran from the first cycle to the last grew;
  - a slot of the kernel's process table is on none of its lists
    (slots.c in tests/soak/checks);
  - the system's clock and the emulated machine's differ by more than
    one second in a thousand.

The exit status is 1 if there is any reason, and otherwise 0.
"""
import os
import re
import sys

# What the kernel prints when it is in trouble, and what the shell
# prints when a program dies.  A line of the system's output that
# matches is a reason to fail, wherever it is.
TROUBLE = re.compile(
    r"panic|table full|file system full|out of inodes|no space|"
    r"out of swap|swap space|overfl|hard error|soft error|timeout|"
    r"not responding|trap|stray|Memory fault|Bus error|Illegal instruction|"
    r"Segmentation|core dumped|Killed|Terminated|Floating exception|"
    r"cannot fork|No more processes|Cannot allocate|Not enough|bad block|"
    r"bad free|dup alloc|freeing free|mbuf|lost interrupt|err(or)?[ :]",
    re.I)

PSTAT = [
    ("files", re.compile(r"^\s*(\d+)/\s*\d+ (?:open )?files")),
    ("inodes", re.compile(r"^\s*(\d+)/\s*\d+ (?:active )?inodes")),
    ("procs", re.compile(r"^\s*(\d+)/\s*\d+ processes")),
    ("texts", re.compile(r"^\s*(\d+)/\s*\d+ (?:texts active|active texts)")),
    ("kept", re.compile(r"texts active,\s*(\d+) used")),
    ("swap", re.compile(r"swapmap entries,\s*(\d+) kB used")),
    ("free", re.compile(r"coremap entries,\s*(\d+) kB free")),
    ("mbufs", re.compile(r"^(\d+)/\d+ mbufs in use")),
    ("pages", re.compile(r"^(\d+)/\d+ mapped pages in use")),
    ("denied", re.compile(r"^(\d+) requests for memory denied")),
    ("lost", re.compile(r"^slots: .* (\d+) lost")),
]
COLUMNS = ["files", "procs", "inodes", "texts", "kept", "mbufs", "pages",
           "swap", "free", "root", "work", "slots"]
# Counters that return to the same value when nothing leaks.
STEADY = ["files", "procs", "mbufs", "pages", "swap"]


def processes(lines):
    """{pid: (size, command)} from the lines of ps alx."""
    head = None
    procs = {}
    for line in lines:
        words = line.split()
        if "PID" in words and "COMMAND" in words:
            # A number is under its heading, right-aligned: it ends
            # where the heading ends.
            ends = {w: line.index(" " + w) + 1 + len(w) for w in ("PID", "SZ")}
            head = (ends, line.index("COMMAND"))
        elif head:
            ends, command = head
            try:
                pid = int(line[:ends["PID"]].split()[-1])
                size = int(line[:ends["SZ"]].split()[-1])
            except (ValueError, IndexError):
                continue
            procs[pid] = (size, line[command:].strip())
    return procs


def samples(text):
    """The samples in what the system printed: a list of dicts, each
    with "cycle", "seconds", "procs_by_pid" and the counters found."""
    found = []
    for block in re.findall(r"^@sample (\d+) (\d+)\n(.*?)^@end$", text, re.M | re.S):
        s = {"cycle": int(block[0]), "seconds": int(block[1])}
        lines = block[2].split("\n")
        for line in lines:
            for name, pattern in PSTAT:
                m = pattern.search(line)
                if m:
                    s[name] = int(m.group(1))
            words = line.split()
            # df: the device, its size, the K in use, the K free, how
            # full it is, and where it is mounted.
            if line.startswith("/dev/") and len(words) >= 6:
                if words[-1] == "/":
                    s["root"] = int(words[2])
                elif words[-1] == "/work":
                    s["work"] = int(words[2])
        s["procs_by_pid"] = processes(lines)
        found.append(s)
    return found


def clock(path):
    """[(the emulated machine's seconds, the system's seconds)] for the
    soak's start, each cycle's start and the soak's end, from marks.txt:
    both counted from the soak's start."""
    times = []
    try:
        lines = open(path).read().split("\n")
    except OSError:
        return times
    for line in lines:
        m = re.match(r"(\d+) \d+ (soak start|cycle \d+ start (\d+)|soak end (\d+))", line)
        if m:
            times.append((int(m.group(1)) / 1000.0, int(m.group(3) or m.group(4) or 0)))
    return [(ms - times[0][0], secs) for ms, secs in times]


def hms(seconds):
    return "%d:%02d" % (seconds // 3600, seconds // 60 % 60)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__.split("\n\n")[1])
    out = sys.argv[1]
    try:
        with open(os.path.join(out, "serial.txt"), encoding="latin-1", newline="") as f:
            text = f.read().replace("\r", "")
    except OSError:
        sys.exit("report.py: no serial.txt in %s: the machine did not start" % out)
    said = []
    reasons = []

    got = samples(text)
    # A cycle's peak is printed before the sample that ends the cycle.
    peaks = re.findall(r"^@peak (\d+) free\n(.*?)^@endpeak$", text, re.M | re.S)
    for s, peak in zip([s for s in got if s["cycle"] >= 1], peaks):
        s["slots"] = int(peak[0])
    said.append("cycle   time " + " ".join("%6s" % c for c in COLUMNS))
    for s in got:
        said.append("%5d %6s " % (s["cycle"], hms(s["seconds"])) + " ".join(
            "%6s" % s.get(c, "-") for c in COLUMNS))
    said.append("")
    if peaks:
        n = min(range(len(peaks)), key=lambda i: int(peaks[i][0]))
        said += ["the processes when %s slots were free, in cycle %d:"
                 % (peaks[n][0], n + 1),
                 "  PID  PPID S M PRI CPU COMMAND", peaks[n][1].rstrip("\n"), ""]

    # The checks, the hogs and fsck, cycle by cycle.
    cycles = re.findall(r"^cycle (\d+): (\d+) ok, (\d+) bad, hogs (\d+) ok (\d+) bad, fsck (\w+)$",
                        text, re.M)
    end = re.search(r"^soak: (\d+) cycles, (\d+) ok, (\d+) bad$", text, re.M)
    hogs = sum(int(c[3]) for c in cycles)
    if end:
        said.append("%s cycles in %s: %s checks passed, and %d hogs read back what they wrote"
                    % (end.group(1), hms(got[-1]["seconds"]) if got else "?",
                       end.group(2), hogs))
    else:
        stopped = re.search(r"^soak: .*$", text, re.M)
        reasons.append("the run did not reach its end: %s"
                       % (stopped.group(0) if stopped else
                          "%d cycles are done" % len(cycles)))
    for name in re.findall(r"^BAD (\w+ \S+)$", text, re.M):
        reasons.append("check %s wrote something other than it must" % name)
    for line in re.findall(r"^hog \d+ BAD.*$", text, re.M):
        reasons.append(line)
    for c in cycles:
        if c[5] != "ok":
            reasons.append("cycle %s: fsck found fault with the work file system" % c[0])
    for c in cycles:
        if c[3] == "0":
            reasons.append("cycle %s: no hog finished" % c[0])

    # Complaints, outside what the checks wrote when they failed and
    # outside the samples, where ps lists commands by name.
    quiet = re.sub(r"^BAD (\w+ \S+)\n.*?^END \1$", "", text, flags=re.M | re.S)
    quiet = re.sub(r"^@sample .*?^@end$", "", quiet, flags=re.M | re.S)
    quiet = re.sub(r"^@watch$.*?^@endwatch$", "", quiet, flags=re.M | re.S)
    quiet = re.sub(r"^@peak .*?^@endpeak$", "", quiet, flags=re.M | re.S)
    seen = set()
    for line in quiet.split("\n"):
        if TROUBLE.search(line) and line not in seen:
            seen.add(line)
            reasons.append("the system printed: %s" % line.strip())

    # Leaks.
    after = [s for s in got if s["cycle"] >= 1]
    if len(after) >= 6:
        third = len(after) // 3
        parts = [after[:third], after[third:2 * third], after[2 * third:]]
        spans = ["cycles %d-%d" % (p[0]["cycle"], p[-1]["cycle"]) for p in parts]
        for c in STEADY + ["free"]:
            if c == "free":
                v = [max(s.get(c, 0) for s in p) for p in parts]
                leaked = v[0] > v[1] > v[2]
                what = "free memory: at most %dK in %s, %dK in %s, %dK in %s"
            else:
                v = [min(s.get(c, 0) for s in p) for p in parts]
                leaked = v[0] < v[1] < v[2]
                k = "K" if c == "swap" else ""
                what = c + ": at least %%d%s in %%s, %%d%s in %%s, %%d%s in %%s" % (k, k, k)
            if v[0] != v[1] or v[1] != v[2]:
                line = what % (v[0], spans[0], v[1], spans[1], v[2], spans[2])
                if leaked:
                    reasons.append("a leak, " + line)
                else:
                    said.append(line)
    elif end:
        said.append("fewer than six cycles: too few to look for leaks in the counters")
    if got and "work" in got[0]:
        for s in after:
            if s.get("work", 0) > got[0]["work"]:
                reasons.append("the work file system has %dK in use after cycle %d, "
                               "and had %dK before the first"
                               % (s["work"], s["cycle"], got[0]["work"]))
                break
    if len(after) >= 2:
        first, last = after[0]["procs_by_pid"], after[-1]["procs_by_pid"]
        for pid in sorted(first):
            if pid in last and first[pid][1] == last[pid][1] \
                    and last[pid][0] > first[pid][0]:
                reasons.append("%s (process %d) grew from %d to %d"
                               % (first[pid][1], pid, first[pid][0], last[pid][0]))
    for s in got:
        if s.get("lost"):
            reasons.append("%d process slots are on no list after cycle %d: "
                           "the kernel lost them" % (s["lost"], s["cycle"]))
            break
    fixed = len(re.findall(r"^.*IN IFREE LIST \(FIXED\)$", text, re.M))
    if fixed:
        said.append("fsck took a file's inode off the list of free inodes "
                    "after %d cycles, which the kernel allows for" % fixed)
    denied = [s.get("denied", 0) for s in got]
    if denied and denied[-1] > denied[0]:
        reasons.append("the network was refused memory %d times"
                       % (denied[-1] - denied[0]))
    if got and "root" in got[0]:
        said.append("the root file system grew by %dK"
                    % (got[-1]["root"] - got[0]["root"]))

    # The clock.
    times = clock(os.path.join(out, "marks.txt"))
    if len(times) >= 2 and times[-1][0] > 0:
        machine, system = times[-1]
        drift = round(system - machine) + 0
        said.append("the system's clock counted %d seconds while the machine ran "
                    "%.0f: %+.0f seconds" % (system, machine, drift))
        if abs(drift) > max(2, machine / 1000):
            reasons.append("the system's clock is %+.0f seconds from the "
                           "machine's after %s" % (drift, hms(int(machine))))

    try:
        stacks = open(os.path.join(out, "stacks.txt")).read().rstrip()
        said += ["", "the most the kernel used of its stacks:", stacks]
    except OSError:
        pass
    said.append("")
    if reasons:
        said.append("FAILED:")
        said += ["  " + r for r in reasons]
    else:
        said.append("no leak and no fault found")
    report = "\n".join(said) + "\n"
    sys.stdout.write(report)
    with open(os.path.join(out, "report.txt"), "w") as f:
        f.write(report)
    sys.exit(1 if reasons else 0)


if __name__ == "__main__":
    main()
