#!/usr/bin/env python3
"""Run the build's Python commands, for tools/build/build.sh.

usage: server.py SOCKET SCRIPT...

Many of the commands that the build runs are Python scripts
(commands.sh).  Python takes longer to start than most of them take to
run, and a build runs thousands.  So build.sh starts server.py, which
stays for the whole build, and OUT/bin has a small C program, client.c,
under the name of each of those commands.  When a Makefile runs one,
client.c asks server.py to run the script, over the socket SOCKET.
server.py forks, and the new process, which has Python started already,
runs the script (script.py).  When it ends, client.c ends the same way.

The SCRIPTs are loaded before the first request, because a command may
run them itself without asking the server.  Any other script is loaded
when it is first asked for.

The process that runs a command has all that client.c was started with:
the open files, the directory, the umask, the environment and the
signals that are ignored.  It is in client.c's process group, so an
interrupt from the terminal reaches it as well.  client.c passes on a
SIGTERM.  If client.c is killed, server.py kills the command.

client.c sends one message.  Its first four bytes are the length of the
rest, and carry the open files.  The rest is strings, each ending in a
null byte: the numbers of the open files, the numbers of the ignored
signals, the umask, the directory, the number of arguments with the
script's name, the script, its arguments, and the environment.  After
that, each byte that client.c sends is a signal for the command.
server.py answers with a byte when the command's process is there, and
with the command's status, as wait gives it, when it has ended.

server.py ends when build.sh does.
"""
import array
import gc
import os
import resource
import selectors
import signal
import socket
import struct
import sys
import time

# What the scripts import, so that each finds it loaded.  A module that
# is missing here costs time and nothing else.
import fcntl
import fnmatch          # noqa: F401
import hashlib          # noqa: F401
import random           # noqa: F401
import re               # noqa: F401
import shlex            # noqa: F401
import shutil           # noqa: F401
import stat             # noqa: F401
import subprocess       # noqa: F401
import tempfile         # noqa: F401

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import script           # noqa: E402

FILES = 64      # client.c sends its open files below this number
SIGNALS = (signal.SIGHUP, signal.SIGINT, signal.SIGQUIT, signal.SIGTERM)


def receive(conn):
    """The open files and the strings of a message, or None if client.c
    was killed before it sent them all."""
    files = array.array("i")
    head, parts, _, _ = conn.recvmsg(
        4, socket.CMSG_SPACE(FILES * files.itemsize))
    for level, kind, data in parts:
        if (level, kind) == (socket.SOL_SOCKET, socket.SCM_RIGHTS):
            files.frombytes(data[:len(data) - len(data) % files.itemsize])
    left = struct.unpack("I", head)[0] if len(head) == 4 else -1
    data = []
    while left > 0:
        part = conn.recv(left)
        if not part:
            break
        data.append(part)
        left -= len(part)
    if left:
        for f in files:
            os.close(f)
        return None
    return list(files), b"".join(data).split(b"\0")[:-1]


def become(files, words):
    """Make this process what client.c was, and return the script to run
    and its arguments."""
    numbers = [int(n) for n in words[0].split()]
    # Move the files out of the way first: one may have a number that
    # another is to have.
    files = [fcntl.fcntl(f, fcntl.F_DUPFD_CLOEXEC, FILES) for f in files]
    os.closerange(0, FILES)
    for f, n in zip(files, numbers):
        os.dup2(f, n)
        os.close(f)
    ignored = [int(n) for n in words[1].split()]
    for s in SIGNALS:
        signal.signal(s, signal.SIG_IGN if s in ignored else
                      signal.default_int_handler if s == signal.SIGINT else
                      signal.SIG_DFL)
    os.umask(int(words[2]))
    os.chdir(words[3])
    count = int(words[4])
    zone = os.environ.get("TZ")
    os.environb.clear()
    for v in words[5 + count:]:
        name, _, value = v.partition(b"=")
        os.environb[name] = value
    if os.environ.get("TZ") != zone:
        time.tzset()
    script.streams(numbers)
    args = [os.fsdecode(w) for w in words[5:5 + count]]
    return args[0], args[1:]


class Server:
    def __init__(self, path):
        self.commands = {}      # each command's process: its connection
        # Each command takes a file here.  A command has the usual limit.
        self.limit = resource.getrlimit(resource.RLIMIT_NOFILE)
        most = 4096 if self.limit[1] == resource.RLIM_INFINITY else \
            min(4096, self.limit[1])
        if self.limit[0] != resource.RLIM_INFINITY and self.limit[0] < most:
            resource.setrlimit(resource.RLIMIT_NOFILE, (most, self.limit[1]))
        self.select = selectors.DefaultSelector()
        # A child that ends puts a byte in this pipe, which wakes run().
        self.ended, wake = os.pipe()
        os.set_blocking(self.ended, False)
        os.set_blocking(wake, False)
        signal.set_wakeup_fd(wake)
        signal.signal(signal.SIGCHLD, lambda *a: None)
        # The terminal's signals are for the commands.  build.sh stops the
        # server.  They are caught, not ignored: one that comes while
        # start() holds signals back must stay for the new process.
        for s in (signal.SIGHUP, signal.SIGINT, signal.SIGQUIT):
            signal.signal(s, lambda *a: None)
        self.own = [self.ended, wake]
        self.listener = socket.socket(socket.AF_UNIX)
        self.listener.bind(path)
        self.listener.listen(128)
        self.select.register(self.listener, selectors.EVENT_READ)
        self.select.register(self.ended, selectors.EVENT_READ)

    def start(self, conn):
        """Run the command that CONN asks for."""
        try:
            asked = receive(conn)
        except OSError:
            asked = None
        if asked is None:
            conn.close()
            return
        files, words = asked
        path = os.fsdecode(words[5])
        try:
            script.load(path)
        except (OSError, SyntaxError):
            pass                # the command says so
        # Hold signals back until the new process has set what it does
        # with them.
        signal.pthread_sigmask(signal.SIG_BLOCK, SIGNALS)
        try:
            pid = os.fork()
        except OSError as e:
            print("build: no process for %s: %s" % (path, e), file=sys.stderr)
            pid = None
        if pid == 0:
            self.command(conn, files, words)
        signal.pthread_sigmask(signal.SIG_UNBLOCK, SIGNALS)
        for f in files:
            os.close(f)
        if pid is None:
            conn.sendall(struct.pack("=bi", 0, 1 << 8))     # exit status 1
            conn.close()
            return
        self.commands[pid] = conn
        self.select.register(conn, selectors.EVENT_READ, pid)
        try:
            conn.sendall(b"\0")
        except OSError:
            pass                # client.c was killed: see signalled()

    def command(self, conn, files, words):
        """Be the process of a command."""
        status = 1
        try:
            signal.set_wakeup_fd(-1)
            signal.signal(signal.SIGCHLD, signal.SIG_DFL)
            for c in [conn, self.listener] + list(self.commands.values()):
                c.close()
            for f in self.own:
                os.close(f)
            try:
                self.select.close()
            except OSError:
                pass            # a kqueue does not outlive fork
            resource.setrlimit(resource.RLIMIT_NOFILE, self.limit)
            gc.enable()
            path, args = become(files, words)
            signal.pthread_sigmask(signal.SIG_UNBLOCK, SIGNALS)
            status = script.run(path, args)
        except KeyboardInterrupt:
            script.interrupted()
        except BaseException as e:
            sys.excepthook(type(e), e, e.__traceback__)
        finally:
            os._exit(status)

    def reap(self):
        """Tell client.c of each command that has ended."""
        try:
            os.read(self.ended, 4096)
        except BlockingIOError:
            pass
        while self.commands:
            pid, status = os.waitpid(-1, os.WNOHANG)
            if pid == 0:
                break
            conn = self.commands.pop(pid)
            if conn in self.select.get_map():
                self.select.unregister(conn)
            try:
                conn.sendall(struct.pack("i", status))
            except OSError:
                pass
            conn.close()

    def signalled(self, conn, pid):
        """client.c passes on a signal, or was killed."""
        try:
            sent = conn.recv(16)
        except OSError:
            sent = b""
        if pid not in self.commands:
            return
        for s in sent or [signal.SIGKILL]:
            os.kill(pid, s)
        if not sent:
            self.select.unregister(conn)

    def run(self, parent):
        while os.getppid() == parent:
            for key, _ in self.select.select(1):
                if key.fileobj is self.listener:
                    self.start(self.listener.accept()[0])
                elif key.fileobj == self.ended:
                    self.reap()
                elif key.fileobj in self.commands.values():
                    self.signalled(key.fileobj, key.data)


def main():
    parent = os.getppid()
    server = Server(sys.argv[1])
    for path in sys.argv[2:]:
        script.load(path)
    # Python's own memory then stays shared with the processes that are
    # forked from this one.
    gc.collect()
    gc.freeze()
    gc.disable()
    server.run(parent)


main()
