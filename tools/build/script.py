"""Run the tree's Python scripts without starting Python for each one.

A build runs a few thousand short Python scripts (commands.sh), and
starting Python takes longer than most of them run.  Here a script runs
in a process that is forked from one where Python is already started.
server.py, cc.py and install.py use this.

The script sees what it would see if `python3 -I SCRIPT ARG...' had
started it: its arguments, its own __main__, and a module path with only
Python's own modules on it.
"""
import ast
import gc
import io
import os
import re
import signal
import sys
import types

TREE = os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__)))) + os.sep
PATH = [p for p in sys.path if p and not (p + os.sep).startswith(TREE)]
compiled = {}


def load(path):
    """The script PATH, compiled.  It is compiled once, and so are the
    regular expressions that it compiles as it starts: re keeps those,
    and the script then finds them there."""
    if path not in compiled:
        with open(path, "rb") as f:
            tree = ast.parse(f.read(), path)
        for node in tree.body:
            c = getattr(node, "value", None)
            if isinstance(c, ast.Call) and \
                    ast.unparse(c.func) == "re.compile" and \
                    isinstance(c.args[0], ast.Constant):
                flags = 0
                for a in c.args[1:]:
                    if isinstance(a, ast.Attribute):
                        flags |= getattr(re, a.attr)
                re.compile(c.args[0].value, flags)
        compiled[path] = compile(tree, path, "exec")
    return compiled[path]


def interrupted():
    """End as Python does when an interrupt stops it."""
    signal.signal(signal.SIGINT, signal.SIG_DFL)
    os.kill(os.getpid(), signal.SIGINT)


def run(path, args):
    """Run the script PATH with ARGS in this process, and return its exit
    status.  The process should then exit with it, by os._exit."""
    # Forget what the script that forked this process imported from the
    # tree.  tools and tools/build both have an ar.py.
    for name, m in list(sys.modules.items()):
        if (getattr(m, "__file__", None) or "").startswith(TREE) and \
                name != __name__:
            del sys.modules[name]
    sys.path[:] = PATH
    sys.argv = [path] + args
    main = types.ModuleType("__main__")
    main.__file__ = path
    sys.modules["__main__"] = main
    status = 0
    try:
        exec(load(path), main.__dict__)
    except SystemExit as e:
        if isinstance(e.code, int):
            status = e.code & 255
        elif e.code is not None:
            print(e.code, file=sys.stderr)
            status = 1
    except BaseException as e:
        sys.excepthook(type(e), e, e.__traceback__.tb_next)
        if isinstance(e, KeyboardInterrupt):
            interrupted()
        status = 1
    # Close the files that the script left open, as Python does when it
    # ends, so that what it wrote is in them.
    main.__dict__.clear()
    gc.collect()
    try:
        sys.stdout.flush()
        sys.stderr.flush()
    except (OSError, AttributeError):
        status = status or 1
    return status


def call(path, args, stdout=None):
    """Run the script PATH with ARGS in a process of its own, wait for it,
    and return what subprocess.call would.  STDOUT is an open file for its
    standard output."""
    load(path)
    sys.stdout.flush()
    sys.stderr.flush()
    pid = os.fork()
    if pid == 0:
        status = 1
        try:
            if stdout is not None:
                os.dup2(stdout.fileno(), 1)
            status = run(path, args)
        finally:
            os._exit(status)
    try:
        status = os.waitpid(pid, 0)[1]
    except KeyboardInterrupt:
        os.waitpid(pid, 0)      # the interrupt goes to it as well
        raise
    if os.WIFSIGNALED(status):
        return -os.WTERMSIG(status)
    return os.WEXITSTATUS(status)


def streams(numbers):
    """New sys.stdin, sys.stdout and sys.stderr, for those of the files 0
    to 2 that are in NUMBERS."""
    def text(n, mode, **kw):
        if n not in numbers:
            return None
        return io.TextIOWrapper(open(n, mode, closefd=False), **kw)
    sys.stdin = text(0, "rb", errors="surrogateescape")
    sys.stdout = text(1, "wb", errors="surrogateescape")
    sys.stderr = text(2, "wb", errors="backslashreplace", line_buffering=True)
