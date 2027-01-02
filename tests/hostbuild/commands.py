#!/usr/bin/env python3
"""Check that a command of the host build does the same through the
build's server (tools/build/server.py, client.c) as when Python is started
for it.

usage: commands.py DIR

Each case is a small script, run once each way, in DIR.  Both runs must
give the same output, exit status and files.  Then the cases that only the
server has: signals, a client or a server that is killed, many commands at
once, and scripts that run other scripts.
"""
import os
import resource
import shutil
import signal
import subprocess
import sys
import time

TOP = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BUILD = os.path.join(TOP, "tools", "build")
# A shell has a command that it runs in the background ignore these, and
# the commands started below would ignore them too.
for s in (signal.SIGHUP, signal.SIGINT, signal.SIGQUIT):
    signal.signal(s, signal.SIG_DFL)
work = os.path.abspath(sys.argv[1])
shutil.rmtree(work, ignore_errors=True)
for d in ("bin", "commands", "scripts", "with", "without"):
    os.makedirs(os.path.join(work, d))
client = os.path.join(work, "client")
subprocess.check_call(os.environ.get("HOSTCC", "cc").split() +
                      ["-O", "-Wall", "-DCOMMANDS=\"%s/commands\"" % work,
                       "-o", client, os.path.join(BUILD, "client.c")])
bad = 0


def result(what, ok, why=""):
    global bad
    print("%s %s%s" % ("ok " if ok else "BAD", what, "" if ok else ": " + why))
    bad += not ok


def command(name, text, *first):
    """Make bin/NAME, a command that runs the script TEXT, whose first
    arguments are FIRST"""
    path = os.path.join(work, "scripts", name + ".py")
    with open(path, "w") as f:
        f.write(text)
    with open(os.path.join(work, "commands", name), "w") as f:
        f.write("".join(w + "\n" for w in (path,) + first))
    os.link(client, os.path.join(work, "bin", name))
    return os.path.join(work, "bin", name)


# A socket's name has room for about 100 characters.
sockets = subprocess.check_output(["mktemp", "-d", "/tmp/hostbuild.XXXXXX"],
                                  text=True).strip()
SOCKET = os.path.join(sockets, "s")
# The server and the commands that are interrupted below are in a process
# group of their own.
server = subprocess.Popen([sys.executable, "-I",
                           os.path.join(BUILD, "server.py"), SOCKET],
                          preexec_fn=os.setpgrp)
WITHOUT = {"PATH": os.environ["PATH"], "LC_ALL": "C"}
WITH = dict(WITHOUT, BUILD_SERVER=SOCKET)


def wait(what, until, seconds=10):
    end = time.time() + seconds
    while not until():
        if time.time() > end:
            result(what, False, "nothing after %d seconds" % seconds)
            return False
        time.sleep(0.01)
    return True


def gone(pid):
    """Whether process PID has ended.  In a container it may stay in the
    list of processes after that, with nothing to wait for it."""
    state = subprocess.run(["ps", "-o", "stat=", "-p", str(pid)],
                           stdout=subprocess.PIPE, text=True).stdout.strip()
    return not state or state.startswith("Z")


def both(what, argv, env={}, want=None, **kw):
    """Run ARGV each way, and compare"""
    got = []
    for d, e in (("with", WITH), ("without", WITHOUT)):
        r = subprocess.run(argv, cwd=os.path.join(work, d), env=dict(e, **env),
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, **kw)
        files = {}
        for n in sorted(os.listdir(os.path.join(work, d))):
            p = os.path.join(work, d, n)
            with open(p, "rb") as f:
                files[n] = (f.read(), os.stat(p).st_mode)
            os.unlink(p)
        # A traceback names the lines of whatever ran the script.
        err = r.stderr
        if b"Traceback" in err:
            err = err.strip().split(b"\n")[-1]
        here = os.path.join(work, d).encode()
        got.append((r.returncode, r.stdout.replace(here, b"HERE"), err, files))
    if got[0] != got[1]:
        # Only the lines that differ
        a, b = ([repr(x) for g in (one,) for x in
                 [g[0]] + g[1].split(b"\n") + [g[2], g[3]]] for one in got)
        result(what, False, "with the server %s, without %s" % (
            [x for x in a if x not in b], [x for x in b if x not in a]))
    else:
        result(what, want is None or want(*got[0]), "both ways %r" % (got[0],))


try:
    if not wait("the server starts", lambda: os.path.exists(SOCKET)):
        sys.exit(1)

    show = command("show", r'''
import os, resource, sys, time
print(sys.argv[1:], __name__, os.path.basename(__file__), os.getcwd())
# macOS adds __CF_USER_TEXT_ENCODING whenever it starts Python.
print(sorted((k, v) for k, v in os.environ.items()
             if k not in ("BUILD_SERVER", "__CF_USER_TEXT_ENCODING")))
print(os.umask(0), time.tzname, sys.path, sys.flags.isolated)
print(resource.getrlimit(resource.RLIMIT_NOFILE)[0])
print(sys.stdin.read())
print("to stderr", file=sys.stderr)
''', "first", "second word")
    both("arguments, environment, directory, umask, time zone and input",
         [show, "a b", "", "c\nd", "$x'\"", b"\xff\xfe"],
         {"TZ": "MST7MDT", "ODD": "a=b\nc", "EMPTY": ""},
         lambda st, out, err, files: st == 0 and b"second word" in out and
         b"typed" in out and b"MST" in out and b"\\udcff" in out,
         input=b"typed\n", preexec_fn=lambda: os.umask(0o26))

    ends = command("ends", r'''
import sys
how = sys.argv[1]
if how == "message":
    sys.exit("a message")
if how == "none":
    sys.exit()
if how == "error":
    open("/none/such")
if how == "import":
    import nothing_of_the_kind
sys.exit(int(how))
''')
    for how, status in (("0", 0), ("3", 3), ("256", 0), ("message", 1),
                        ("none", 0), ("error", 1), ("import", 1)):
        both("exit: " + how, [ends, how],
             want=lambda st, out, err, files: st == status)

    writes = command("writes", r'''
import os, sys
sys.stdout.write("no newline")
sys.stdout.buffer.write(b"\xffbytes")
left = open("left-open", "w")
left.write("x" * 100)
os.close(os.open("made", os.O_CREAT | os.O_WRONLY, 0o666))
if len(sys.argv) > 1:
    os.write(int(sys.argv[1]), b"to a file it was given")
''')
    both("output, a file left open and a new file's mode", [writes],
         want=lambda st, out, err, files:
         files["left-open"][0] == b"x" * 100 and
         sorted(out) == sorted(b"no newline\xffbytes"))
    r, w = os.pipe()
    subprocess.run([writes, str(w)], cwd=os.path.join(work, "with"), env=WITH,
                   pass_fds=[w], stdout=subprocess.DEVNULL)
    os.close(w)
    got = os.read(r, 100)
    os.close(r)
    for f in ("left-open", "made"):
        os.unlink(os.path.join(work, "with", f))
    result("an open file with a number of its own",
           got == b"to a file it was given", repr(got))
    both("standard input closed", ["/bin/sh", "-c", show + " <&-"],
         want=lambda st, out, err, files: st == 1)

    execs = command("execs", r'''
import os, signal, sys
print(*[signal.getsignal(s) == signal.SIG_IGN
        for s in (signal.SIGHUP, signal.SIGINT, signal.SIGQUIT)], flush=True)
os.execv("/bin/sh", ["sh"] + sys.argv[1:])
''')
    both("a script that becomes another program",
         [execs, "-c", "echo $0 $1; exit 7", "zero", "one"],
         want=lambda st, out, err, files: st == 7 and out.endswith(b"zero one\n"))
    both("ignored signals stay ignored",
         ["/bin/sh", "-c", "trap '' HUP INT; exec %s -c :" % execs],
         want=lambda st, out, err, files: out == b"True True False\n")
    for s in ("KILL", "SEGV"):
        both("a command that dies of SIG" + s, [execs, "-c", "kill -%s $$" % s],
             want=lambda st, out, err, files:
             st == -getattr(signal, "SIG" + s))

    # tools and tools/build both have an ar.py, and each script must import
    # its own.  A script that is run by another gets its output's file.
    calls = command("calls", r'''
import sys
sys.path[:0] = [%r]
import script
sys.path[:0] = [%r]
import ar
print(ar.__file__.split("/")[-2], flush=True)
print(script.call(%r, ["4"]), script.call(%r, ["-c", "kill -TERM $$"]))
with open("out", "w") as f:
    script.call(%r, ["x"], stdout=f)
''' % (BUILD, os.path.join(TOP, "tools"),
       os.path.join(work, "scripts", "ends.py"),
       os.path.join(work, "scripts", "execs.py"),
       os.path.join(work, "scripts", "inner.py")))
    command("inner", r'''
import sys
print(sys.argv[1:], "ar" in sys.modules)
''')
    both("a script that runs others", [calls],
         want=lambda st, out, err, files: out.startswith(b"tools\n") and
         b"4 -15" in out and files["out"][0] == b"['x'] False\n")

    # What a script does with a signal: note it, and take a while to end,
    # as a compiler does that removes its files.
    slow = command("slow", r'''
import os, sys, time
open(sys.argv[1], "w").write(str(os.getpid()))
os.rename(sys.argv[1], "pid")
try:
    time.sleep(60)
finally:
    time.sleep(0.3)
    open("ended", "w").close()
''')
    here = os.path.join(work, "with")
    pidfile, ended = os.path.join(here, "pid"), os.path.join(here, "ended")

    def begin():
        for f in (pidfile, ended):
            if os.path.exists(f):
                os.unlink(f)
        p = subprocess.Popen([slow, "new"], cwd=here, env=WITH,
                             stderr=subprocess.DEVNULL,
                             preexec_fn=lambda: os.setpgid(0, server.pid))
        wait("a slow command starts", lambda: os.path.exists(pidfile))
        return p, int(open(pidfile).read())

    # An interrupt from the terminal goes to every process in the group.
    p, pid = begin()
    os.killpg(server.pid, signal.SIGINT)
    status = p.wait()
    result("an interrupt ends the command, which cleans up first",
           status == -signal.SIGINT and os.path.exists(ended) and gone(pid),
           "status %d" % status)
    result("the server is still there after an interrupt",
           server.poll() is None and
           subprocess.run([ends, "5"], env=WITH).returncode == 5)

    p, pid = begin()
    p.terminate()
    status = p.wait()
    result("SIGTERM is passed on", status == -signal.SIGTERM and gone(pid),
           "status %d" % status)
    p, pid = begin()
    p.kill()
    p.wait()
    if wait("a command whose client is killed ends too", lambda: gone(pid)):
        result("a command whose client is killed ends too", True)

    many = [subprocess.Popen([ends, str(i % 200)], env=WITH)
            for i in range(300)]
    wrong = [i for i, p in enumerate(many) if p.wait() != i % 200]
    result("300 commands at once", not wrong, "wrong: %r" % wrong)

    p, pid = begin()
    server.kill()
    server.wait()
    status = p.wait()
    result("a command fails if the server is killed", status in (127, -13),
           "status %d" % status)
    os.kill(pid, signal.SIGKILL)
    result("with no server, a command starts Python itself",
           subprocess.run([ends, "6"], env=WITH).returncode == 6)

    # The server ends when the shell that started it is gone.
    os.unlink(SOCKET)
    p = subprocess.Popen(["/bin/sh", "-c", '"$@" & echo $!; exec sleep 60', "sh",
                          sys.executable, "-I",
                          os.path.join(BUILD, "server.py"), SOCKET],
                         stdout=subprocess.PIPE, text=True)
    pid = int(p.stdout.readline())
    wait("the server starts again", lambda: os.path.exists(SOCKET))
    p.kill()
    p.wait()
    if wait("the server ends when the build is killed", lambda: gone(pid)):
        result("the server ends when the build is killed", True)
finally:
    if server.poll() is None:
        server.kill()
    shutil.rmtree(sockets)
sys.exit(1 if bad else 0)
