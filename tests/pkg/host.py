#!/usr/bin/env python3
"""pkg from end to end on the host.  Builds packages and signed
repositories with tools/, serves them over HTTP, and runs pkg against a
scratch root (pkg -r).

  host.py PKG

The server answers under a few prefixes, for the ways a server or network
can behave: /plain/ (as it is), /chunked/ (chunked replies), /redirect/ (a
302 to /plain/), /https/ (a redirect to HTTPS), /tampered/ (the list
changed after signing), /unsigned/ (no index.sig), /future/ (no
index.sig, and a list in a format pkg doesn't read yet), /damaged/
(packages changed after the list was made).  /second/ is another
repository, with its own key.  /s3/ is what the aws command below has put
in its bucket.  The server has no file whose name is in
MISSING, which is how a test makes one package fail to arrive.
"""
import contextlib, gzip, http.server, importlib.util, io, os, pty, random, re, shutil, signal
import subprocess, sys, tarfile, tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, '..', '..', 'tools')
PKG = os.path.abspath(sys.argv[1])
WORK = tempfile.mkdtemp(prefix='pkg-test.')
ROOT = os.path.join(WORK, 'root')
REPO = os.path.join(WORK, 'repo')
REPO2 = os.path.join(WORK, 'repo2')
KEY = os.path.join(WORK, 'key')
KEY2 = os.path.join(WORK, 'key2')
CONF = os.path.join(ROOT, 'etc', 'pkg.conf')
DB = os.path.join(ROOT, 'var', 'db', 'pkg')
S3 = os.path.join(WORK, 's3')
META = b'format 1\nname evil\nversion 1\ncomment x\nabi 2.11BSD:1:i286\n'
MISSING = set()         # files the server answers 404 for
passed = failed = 0
date = 1764900000       # each list's date: one later than the last, unless told


# The aws command that tools/pkg-upload.sh runs, for a bucket that is a directory in S3
AWS = """#!%s -I
import os, shutil, sys
S3 = %r
a = sys.argv[1:]
there = lambda name: os.path.join(S3, name[len('s3://'):] if name.startswith('s3://') else name)
if a[:2] == ['s3api', 'list-objects-v2']:       # (its output with --query, as text)
    top, prefix = there(a[a.index('--bucket') + 1]), a[a.index('--prefix') + 1]
    keys = [os.path.relpath(os.path.join(d, f), top) for d, _, fs in os.walk(top) for f in fs]
    print('\\n'.join(k for k in sorted(keys) if k.startswith(prefix)) or 'None')
elif a[:2] == ['s3', 'cp'] and a[3] == '-':
    sys.stdout.buffer.write(open(there(a[2]), 'rb').read())
elif a[:2] == ['s3', 'cp']:
    os.makedirs(os.path.dirname(there(a[3])), exist_ok=True)
    shutil.copyfile(a[2], there(a[3]))
else:
    sys.exit('aws: not a command this test knows: %%s' %% a)
""" % (sys.executable, S3)


def check(ok, what, detail=''):
    global passed, failed
    if ok:
        passed += 1
        print('ok   %s' % what)
    else:
        failed += 1
        print('FAIL %s\n%s' % (what, ''.join('     | %s\n' % l for l in str(detail)
                                                  .splitlines())))


def pkg(*args, root=True, cwd=None, split=False, input='', path=None):
    """pkg's exit status and output; split gives stdout and stderr apart; path is
    its PATH"""
    env = dict(os.environ, PATH=path) if path is not None else None
    p = subprocess.run([PKG] + (['-r', ROOT] if root else []) + list(args), cwd=cwd,
                       capture_output=True, text=True, input=input, env=env)
    return (p.returncode, p.stdout, p.stderr) if split else (p.returncode,
                                                             p.stdout + p.stderr)


def on_terminal(*args, stdout=True):
    """pkg's exit status, what a terminal shows of its messages, as lines, and, unless
    stdout is the terminal too, its output"""
    master, slave = pty.openpty()
    p = subprocess.Popen([PKG, '-r', ROOT] + list(args), stdin=subprocess.DEVNULL,
                         stdout=slave if stdout else subprocess.PIPE, stderr=slave)
    os.close(slave)
    seen = b''
    while True:
        try:
            more = os.read(master, 4096)
        except OSError:         # Linux's end of a terminal nobody has open
            more = b''
        if not more:
            break
        seen += more
    os.close(master)
    out = '' if stdout else p.stdout.read().decode()
    lines = []
    for line in seen.decode().replace('\r\n', '\n').split('\n'):
        shown = ''
        for part in line.split('\r'):   # each starts again at the left, over the last
            shown = part + shown[len(part):]
        lines.append(shown.rstrip())
    return p.wait(), lines, seen.decode(), out


def tool(*args):
    return subprocess.run([sys.executable, '-I'] + list(args), check=True,
                          capture_output=True, text=True).stdout


def make_tree(top, meta, files, desc=None):
    """files: path -> bytes (a file, mode 644), (bytes, mode), ('link', target), or
    ('hard', path): another name of the file at path, made before it"""
    os.makedirs(top)
    with open(os.path.join(top, '+PKG'), 'w') as f:
        f.write(''.join('%s %s\n' % kv for kv in meta))
    if desc is not None:
        with open(os.path.join(top, '+DESC'), 'w') as f:
            f.write(desc)
    for path, what in files.items():
        full = os.path.join(top, path)
        os.makedirs(os.path.dirname(full), exist_ok=True)
        if isinstance(what, tuple) and what[0] == 'link':
            os.symlink(what[1], full)
            continue
        if isinstance(what, tuple) and what[0] == 'hard':
            os.link(os.path.join(top, what[1]), full)
            continue
        data, mode = what if isinstance(what, tuple) else (what, 0o644)
        with open(full, 'wb') as f:
            f.write(data)
        os.chmod(full, mode)


def build(name, version, files, comment='A test package', extra=(), repo=REPO, desc=None):
    top = os.path.join(WORK, 'src', os.path.basename(repo), '%s-%s' % (name, version))
    make_tree(top, [('name', name), ('version', version), ('comment', comment)] +
              list(extra), files, desc)
    os.makedirs(os.path.join(repo, 'All'), exist_ok=True)
    return tool(os.path.join(TOOLS, 'pkg-build.py'), top, os.path.join(repo, 'All')).strip()


def package_members(path):
    """A package's +PKG, as text, and its other members, by name"""
    with gzip.open(path) as z, tarfile.open(fileobj=z, mode='r|') as tar:
        meta, members = '', {}
        for m in tar:
            if m.name == '+PKG':
                meta = tar.extractfile(m).read().decode('ascii')
            else:
                members[m.name] = m
    return meta, members


def record(name):
    path = os.path.join(DB, 'installed', name)
    return open(path).read() if os.path.exists(path) else ''


def raw_package(path, members):
    """A package made by hand, for the bad ones: members are (name, bytes or None)."""
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode='w', format=tarfile.USTAR_FORMAT) as tar:
        for name, data in members:
            info = tarfile.TarInfo(name)
            if data is None:
                info.type = tarfile.DIRTYPE
                tar.addfile(info)
            else:
                info.size = len(data)
                tar.addfile(info, io.BytesIO(data))
    with open(path, 'wb') as f:
        f.write(gzip.compress(buf.getvalue()))


def index(repo=REPO, key=KEY, when=None):
    global date
    date += 1
    tool(os.path.join(TOOLS, 'pkg-repo.py'), 'index', '-d', str(when or date), repo, key)


def conf(*lines):
    with open(CONF, 'w') as f:
        f.write(''.join(l + '\n' for l in lines))


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, *args):
        pass

    def send(self, code, body=b'', headers=()):
        self.send_response(code)
        for k, v in headers:
            self.send_header(k, v)
        if ('Transfer-Encoding', 'chunked') not in headers:
            self.send_header('Content-Length', str(len(body)))
        self.send_header('Connection', 'close')
        self.end_headers()
        if ('Transfer-Encoding', 'chunked') in headers:
            for i in range(0, len(body), 1000):
                part = body[i:i + 1000]
                self.wfile.write(b'%x\r\n%s\r\n' % (len(part), part))
            self.wfile.write(b'0\r\nX-Trailer: yes\r\n\r\n')
        else:
            self.wfile.write(body)

    def do_GET(self):
        m = re.match(r'/(\w+)/(.*)$', self.path)
        if not m:
            return self.send(404)
        mode, rel = m.groups()
        if mode == 'redirect':
            return self.send(302, headers=[('Location', '/plain/' + rel)])
        if mode == 'https':
            return self.send(301, headers=[('Location', 'https://example.com/' + rel)])
        full = os.path.join({'second': REPO2, 's3': S3}.get(mode, REPO), rel)
        if '..' in rel or not os.path.isfile(full) or os.path.basename(rel) in MISSING:
            return self.send(404, b'not here')
        if mode in ('unsigned', 'future') and rel == 'index.sig':
            return self.send(404)
        body = open(full, 'rb').read()
        if mode == 'future' and rel == 'index':
            body = re.sub(rb'^pkg-index \d+', b'pkg-index 3', body)
        if mode == 'tampered' and rel == 'index':
            body = body.replace(b'A test package', b'A test pAckage')
        if mode == 'damaged' and rel.endswith('.pkg'):
            body = body[:-20] + bytes([body[-20] ^ 1]) + body[-19:]
        headers = [('Transfer-Encoding', 'chunked')] if mode == 'chunked' else []
        self.send(200, body, headers)


def files_under(top):
    out = []
    for dirpath, dirs, files in os.walk(top):
        out += [os.path.relpath(os.path.join(dirpath, f), top) for f in files + dirs]
    return sorted(out)


def temporaries():
    return [f for f in files_under(ROOT) if '.pkg-' in f or f.endswith(('.part', '.new'))]


def wait_for(ready, seconds=20):
    """Whether ready() came true in time"""
    end = time.time() + seconds
    while not ready():
        if time.time() > end:
            return False
        time.sleep(0.01)
    return True


def default_sigint():
    """For Popen's preexec_fn.  pkg leaves a signal ignored if it starts with that
    signal ignored, and tests/run.sh runs this test in the background, where the
    interrupt is ignored."""
    signal.signal(signal.SIGINT, signal.SIG_DFL)


def stopped_add(path, sig, ready):
    """Runs pkg add on the package at path and sends pkg the signal sig part of the way
    through.  pkg reads the package from a FIFO, which gets only its first three fifths,
    so pkg has installed some files and waits for the rest.  The signal is sent once
    ready() is true.  Returns whether ready() came true, pkg's exit status and its
    output."""
    fifo = os.path.join(WORK, 'fifo.pkg')
    if os.path.exists(fifo):
        os.unlink(fifo)
    os.mkfifo(fifo)
    data = open(path, 'rb').read()
    p = subprocess.Popen([PKG, '-r', ROOT, 'add', fifo], stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, text=True, preexec_fn=default_sigint)
    ok = False
    try:
        with open(fifo, 'wb') as f:
            f.write(data[:len(data) * 3 // 5])
            f.flush()
            ok = wait_for(ready)
            p.send_signal(sig if ok else signal.SIGKILL)
            try:
                p.wait(20)
            except subprocess.TimeoutExpired:   # the signal did not end it
                ok = False
                p.kill()
                p.wait()
    except BrokenPipeError:     # pkg gave up before it had read that much
        p.wait()
    # The FIFO is closed first.  If pkg was killed, its gunzip is still reading the
    # FIFO, and holds pkg's output open until it reaches the end.
    out = p.stdout.read()
    os.unlink(fifo)
    return ok, p.returncode, out


def publishing(base):
    """tools/pkg-publish.py, with a server whose bucket is a directory: a new package goes
    to the server's testing directory (-t), a system that uses that directory gets it, and
    then the same files become the server's own (-r)."""
    live, testing = os.path.join(S3, 'bucket', 'sys'), os.path.join(S3, 'bucket', 'sys/testing')
    url = base + '/s3/bucket/sys/'
    new = os.path.join(WORK, 'new')
    root = os.path.join(WORK, 'root3')
    bin = os.path.join(WORK, 'bin')
    for d in (bin, os.path.join(root, 'etc')):
        os.makedirs(d)
    with open(os.path.join(bin, 'aws'), 'w') as f:
        f.write(AWS)
    os.chmod(os.path.join(bin, 'aws'), 0o755)
    pub = tool(os.path.join(TOOLS, 'pkg-repo.py'), 'pubkey', KEY).strip()

    def publish(*args):
        """pkg-publish.py's status and output.  Its SITE is in WORK, not in obj."""
        load = ('import importlib.util as u, sys; '
                's = u.spec_from_file_location("p", sys.argv[1]); p = u.module_from_spec(s); '
                's.loader.exec_module(p); p.SITE = sys.argv[2]; del sys.argv[1:3]; p.main()')
        flags = [a for a in args if not a.endswith('.pkg')]
        p = subprocess.run([sys.executable, '-I', '-c', load,
                            os.path.join(TOOLS, 'pkg-publish.py'), os.path.join(WORK, 'site3')] +
                           flags + [KEY, 's3://bucket/sys', url] +
                           [os.path.join(new, 'All', a) for a in args if a.endswith('.pkg')],
                           capture_output=True, text=True,
                           env=dict(os.environ, PATH=bin + ':' + os.environ['PATH']))
        return p.returncode, p.stdout + p.stderr

    def on(server, *args):
        """pkg on a system of its own, root3, that uses server"""
        with open(os.path.join(root, 'etc/pkg.conf'), 'w') as f:
            f.write('server %s\nkey %s\n' % (server, pub))
        p = subprocess.run([PKG, '-r', root] + list(args), capture_output=True, text=True,
                           input='')
        return p.returncode, p.stdout + p.stderr

    def listed(top):
        """name -> version, in top's list"""
        return dict(l.split('\t')[:2] for l in open(os.path.join(top, 'index')) if '\t' in l)

    def files(top):
        """path -> contents, of every file under top but testing's"""
        return {f: open(os.path.join(top, f), 'rb').read() for f in files_under(top)
                if os.path.isfile(os.path.join(top, f)) and not f.startswith('testing')}

    for name in ('ant', 'bee', 'cat'):
        build(name, '1', {'bin/' + name: b'%s 1\n' % name.encode()}, repo=live)
    index(live)
    for name, version in (('ant', '2'), ('bee', '2'), ('dog', '1'), ('ant', '3')):
        build(name, version, {'bin/' + name: ('%s %s\n' % (name, version)).encode()}, repo=new)
    was = files(live)
    code, out = on(url, 'install', '-y', 'ant', 'cat')
    check(code == 0, 'a system with two packages, from a server whose files are in a bucket',
          out)

    code, out = publish('ant-2.pkg')
    check(code != 0 and '-t' in out and files(live) == was and not os.path.exists(testing),
          'pkg-publish publishes nothing without -t or -r', out)
    code, out = publish('-r')
    check(code != 0 and 'testing' in out and files(live) == was,
          '-r is refused when there is nothing in testing', out)
    code, out = publish('-t', 'ant-2.pkg')
    check(code == 0 and listed(testing) == {'ant': '2', 'bee': '1', 'cat': '1'} and
          files(live) == was,
          '-t makes testing of the server\'s list and the new package, and leaves the '
          'server as it was', out)
    code, out = on(url, 'upgrade', '-y')
    check(code == 0 and 'up to date' in out, '...so a system that uses the server gets nothing',
          out)
    code, out = on(url + 'testing/', 'upgrade', '-y')
    check(code == 0 and 'Upgrading ant from 1 to 2' in out and 'cat' not in
          out.split('affected')[-1], '...and one that uses testing gets the new package', out)
    code, out = on(url + 'testing/', 'install', '-y', 'bee')
    check(code == 0, '...and can install the others from testing', out)
    code, out = on(url, 'update')
    check(code == 0 and 'refused' not in out, 'it can go back to the server', out)

    code, out = publish('-t', 'dog-1.pkg')
    check(code == 0 and listed(testing) == {'ant': '1', 'bee': '1', 'cat': '1', 'dog': '1'},
          '-t again starts from the server\'s list, not from testing\'s', out)
    shutil.copytree(new, new + '.was')
    build('ant', '2', {'bin/ant': b'ant 2, again\n'}, repo=os.path.join(WORK, 'again'))
    shutil.copyfile(os.path.join(WORK, 'again/All/ant-2.pkg'), os.path.join(new, 'All/ant-2.pkg'))
    code, out = publish('-t', 'ant-2.pkg')
    check(code != 0 and 'needs a new version' in out and
          listed(testing) == {'ant': '1', 'bee': '1', 'cat': '1', 'dog': '1'},
          'a package that has been in testing can\'t be replaced by another file', out)
    shutil.rmtree(new)
    os.rename(new + '.was', new)

    code, out = publish('-t', 'ant-3.pkg', 'dog-1.pkg')
    check(code == 0, 'a second try, with a new version', out)
    code, out = publish('-r', '-n')
    check(code == 0 and 'ant 3' in out and 'dog 1' in out and files(live) == was,
          '-r -n says what would be published, and publishes nothing', out)
    code, out = publish('-r')
    now, test = files(live), files(testing)
    check(code == 0 and all(now.get(f) == test[f] for f in
                            ('index', 'index.sig', 'All/ant-3.pkg', 'All/dog-1.pkg')) and
          'All/ant-2.pkg' not in now and all(now[f] == was[f] for f in was if f[:4] == 'All/'),
          '-r makes the server\'s list testing\'s, byte for byte, and adds its new packages',
          out)
    code, out = on(url, 'upgrade', '-y')
    check(code == 0 and 'Upgrading ant from 2 to 3' in out, '...which a system then gets', out)
    code, out = publish('-r')
    check(code == 0 and 'nothing new' in out and files(live) == now,
          '-r again has nothing to do', out)

    # The server's list changes after testing was made from it
    build('cat', '2', {'bin/cat': b'cat 2\n'}, repo=live)
    index(live, when=int(time.time()))
    was = files(live)
    code, out = publish('-r')
    check(code != 0 and 'cat 2' in out and files(live) == was,
          '-r is refused when the server has a newer package than testing', out)
    code, out = publish('-t', '-d', 'dog', 'bee-2.pkg')
    check(code == 0 and listed(testing) == {'ant': '3', 'bee': '2', 'cat': '2'},
          'testing without a package that the server has', out)
    code, out = publish('-r')
    check(code != 0 and '-d dog' in out and files(live) == was,
          '-r is refused until -d names the package that goes', out)
    code, out = publish('-r', '-d', 'dog')
    check(code == 0 and listed(live) == {'ant': '3', 'bee': '2', 'cat': '2'} and
          'All/dog-1.pkg' in files(live), '...and then drops it from the list', out)
    code, out = publish('-t')
    check(code == 0 and 'nothing new' in out, '-t with no package, when testing is the '
          'server\'s list already', out)

    # The packages that a release starts from (pkg-base.py previous): the server's, but for
    # those of the release's own version that are in testing.  pkg has a version of its own.
    old = os.path.join(S3, 'bucket', 'old')
    for repo, versions in ((old, {'base-mail': '1', 'games': '1', 'pkg': '1'}),
                           (old + '/testing', {'base-mail': '2', 'games': '3', 'pkg': '5'})):
        for name, version in versions.items():
            build(name, version, {name: version.encode()}, repo=repo)
        index(repo)
    spec = importlib.util.spec_from_file_location('pkg_base', os.path.join(TOOLS, 'pkg-base.py'))
    pkg_base = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pkg_base)
    pkg_base.pkg_self.SRC = os.path.join(WORK, 'pkgsrc')
    os.makedirs(pkg_base.pkg_self.SRC)
    with open(os.path.join(pkg_base.pkg_self.SRC, 'pkg.h'), 'w') as f:
        f.write('#define PKG_VERSION "5"\n#define ABI "x"\n')
    with open(os.path.join(pkg_base.pkg_self.SRC, 'defaults.h'), 'w') as f:
        f.write('#define DEFAULT_SERVER "%s/s3/bucket/old/"\n"%s"\n' % (base, pub))
    got = []
    for version in (None, '2', '4'):
        pkg_base.previous(os.path.join(WORK, 'previous'), version)
        got.append(sorted(os.listdir(os.path.join(WORK, 'previous'))))
    check(got == [['base-mail-1.pkg', 'games-1.pkg', 'pkg-1.pkg'],
                  ['base-mail-2.pkg', 'games-1.pkg', 'pkg-5.pkg'],
                  ['base-mail-1.pkg', 'games-1.pkg', 'pkg-5.pkg']],
          'a release starts from the server\'s packages, and its own that are in testing', got)


def main():
    os.makedirs(os.path.join(ROOT, 'etc'))
    server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    port = server.server_address[1]
    base = 'http://localhost:%d' % port
    url = base + '/plain/'
    spec = importlib.util.spec_from_file_location('pkg_build',
                                                  os.path.join(TOOLS, 'pkg-build.py'))
    pkg_build = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pkg_build)

    pub = tool(os.path.join(TOOLS, 'pkg-repo.py'), 'keygen', KEY).strip()
    hello10 = build('hello', '1.0', {
        'usr/local/bin/hello': (b'#!/bin/sh\necho hello\n', 0o755),
        'usr/local/bin/hi': ('link', 'hello'),
        'usr/local/share/hello/README': b'Says hello.\n',
    }, comment='Prints a greeting', extra=[('www', 'http://example.com/hello'),
                                          ('maintainer', 'nobody@example.com')],
        desc='Hello says hello.\n\nThat is all.\n')
    build('odd', '1.0', {
        'usr/local/lib/odd/a name': (b'\0\1odd', 0o755),
        'usr/local/lib/odd/%a name': b'\0\5percent',
    })
    build('clash', '1.0', {'usr/local/bin/hello': b'mine\n'})
    bad = os.path.join(WORK, 'bad')
    os.makedirs(bad)
    raw_package(os.path.join(bad, 'nopkg.pkg'), [('usr/x', b'x')])
    raw_package(os.path.join(bad, 'dotdot.pkg'), [('+PKG', META), ('../etc/x', b'x')])
    raw_package(os.path.join(bad, 'future.pkg'), [('+PKG', META.replace(b'format 1',
                                                                        b'format 5'))])
    raw_package(os.path.join(bad, 'noshell.pkg'), [('+PKG', META + b'shell /usr/x\n'),
                                                   ('usr/y', b'1')])
    raw_package(os.path.join(bad, 'relshell.pkg'), [('+PKG', META + b'shell usr/y\n'),
                                                    ('usr/y', b'1')])
    raw_package(os.path.join(bad, 'own.pkg'), [('+PKG', META),
                                               ('var/db/pkg/installed/x', b'x')])
    raw_package(os.path.join(bad, 'twice.pkg'), [('+PKG', META), ('usr/y', b'1'),
                                                 ('usr/y', b'2')])
    raw_package(os.path.join(bad, 'pkgkey.pkg'), [('+PKG', META + b'server main\n')])
    raw_package(os.path.join(bad, 'pdp11.pkg'), [('+PKG', META.replace(b'i286', b'pdp11'))])
    raw_package(os.path.join(bad, 'noabi.pkg'), [('+PKG', META.replace(
        b'abi 2.11BSD:1:i286\n', b''))])
    with open(os.path.join(bad, 'text.pkg'), 'w') as f:
        f.write('not a package\n')

    # the package lists
    conf('# test', 'key %s' % pub)
    code, out = pkg('update')
    check(code == 1 and "no repository to get packages from" in out, 'update without a repository', out)
    index()
    conf('server %s' % url, 'key %s' % pub)
    code, out = pkg('update')
    check(code == 0 and out == 'Updating main repository catalogue...\n'
          'main repository update completed. 3 packages processed.\n'
          'All repositories are up to date.\n', 'update', out)
    code, out = pkg('update')
    check(code == 0 and 'main repository is up to date.\n' in out and 'completed' not in out,
          'update when nothing has changed', out)
    code, out = pkg('update', '-f')
    check(code == 0 and 'update completed' in out, 'update -f', out)
    conf('server %s' % (base + '/tampered/'), 'key %s' % pub)
    code, out = pkg('update')
    check(code == 1 and "is not signed by a trusted key" in out and
          'using the old package list from main' in out, 'tampered list refused', out)
    code, out = pkg('search', 'hello')
    check(code == 0 and 'hello-1.0' in out, '...leaving the one pkg had', out)
    conf('server %s' % (base + '/unsigned/'), 'key %s' % pub)
    code, out = pkg('update')
    check(code == 1 and "is not signed" in out, 'unsigned list refused', out)
    conf('server %s' % (base + '/unsigned/'), 'key %s' % pub, 'unsigned')
    code, out = pkg('update')
    check(code == 0 and "the package list from main is not signed" in out, 'unsigned list taken', out)
    code, out = pkg('install', '-yU', 'odd')
    check(code == 0 and "is not signed: installing odd unchecked" in out,
          '...and what is installed from it is marked', out)
    pkg('delete', '-y', 'odd')
    check(open(os.path.join(REPO, 'index')).read().startswith('pkg-index 2\n'),
          'the tools make lists of format 2', open(os.path.join(REPO, 'index')).read())
    conf('server %s' % (base + '/future/'), 'key %s' % pub, 'unsigned')
    code, out = pkg('update')
    check(code == 1 and 'is for a newer pkg; upgrade pkg' in out,
          'a list of a newer format refused', out)
    conf('server %s' % (base + '/unsigned/'), 'key %s' % pub, 'unsigned')
    conf('server %s' % url, 'key %s' % pub)
    pkg('update')

    # an old list
    index(when=date - 5)
    code, out = pkg('update')
    check(code == 1 and 'older than the one pkg has' in out, 'an older list refused', out)
    code, out = pkg('update', '-f')
    check(code == 0 and 'update completed' in out, '...unless with -f', out)
    index()
    code, out = pkg('update')
    check(code == 0 and 'update completed' in out, 'a newer one taken', out)

    # a long list: pkg reads it a line at a time, so it may be any size
    fills = [pkg_build.write([('name', 'fill%03d' % i), ('version', '1'),
                              ('comment', 'A package to make the list long')], [],
                             [pkg_build.Member('usr', 'd', 0o755)], os.path.join(REPO, 'All'))
             for i in range(400)]
    index()
    size = os.path.getsize(os.path.join(REPO, 'index'))
    code, out = pkg('update')
    check(code == 0 and '403 packages processed' in out and size > 40000,
          'a list of more than 32000 bytes', '%d bytes\n%s' % (size, out))
    conf('server %s' % (base + '/chunked/'), 'key %s' % pub)
    code, out = pkg('update')
    check(code == 0 and '403 packages processed' in out, '...sent in chunks', out)
    code, out = pkg('install', '-y', 'fill399')
    check(code == 0 and record('fill399'), '...and its packages install', out)
    pkg('delete', '-y', 'fill399')
    for f in fills:
        os.remove(f)
    conf('server %s' % url, 'key %s' % pub)
    index()
    code, out = pkg('update')
    check(code == 0 and '3 packages processed' in out, '...and a short one after it', out)

    # finding packages
    code, out = pkg('search', 'hel')
    check(code == 0 and re.search(r'^hello-1\.0 +Prints a greeting$', out, re.M) and
          'odd' not in out, 'search', out)
    code, out = pkg('search', '-c', 'GREET')
    check(code == 0 and 'hello-1.0' in out and 'odd' not in out, 'search -c', out)
    code, out = pkg('search', 'greeting')
    check(code == 0 and 'hello-1.0' in out and 'odd' not in out, 'search finds comments', out)
    code, out = pkg('search')
    check(code == 0 and len(out.splitlines()) == 3, 'search without a word lists them', out)
    code, out = pkg('search', '^ell')
    check(code == 1 and "No packages matching '^ell'" in out, 'search without a match', out)
    code, out = pkg('search', '.')
    check(code == 0 and len(out.splitlines()) == 3, 'search . finds them all', out)
    code, out = pkg('search', 'h.*o$')
    check(code == 0 and out.startswith('hello-1.0'), 'search with * and $', out)
    code, out = pkg('info')
    check(code == 0 and out == '', 'info with nothing installed', out)
    code, out = pkg('info', '-F', hello10)
    check(code == 0 and 'Name           : hello\n' in out and
          'WWW            : http://example.com/hello\n' in out and
          'Architecture   : 2.11BSD:1:i286\n' in out and
          'Description    :\nHello says hello.\n\nThat is all.\n' in out and
          'Installed on' not in out, 'info -F', out)

    # installing
    hello = os.path.join(ROOT, 'usr/local/bin/hello')
    code, out = pkg('install', '-n', 'hello')
    check(code == 0 and 'New packages to be INSTALLED:\n\thello: 1.0\n' in out and
          'Number of packages to be installed: 1\n' in out and
          '\nThe process will require 33 B more space.\n' in out and
          'to be downloaded.\n' in out and 'Proceed' not in out and
          not os.path.exists(hello), 'install -n', out)
    code, out = pkg('install', 'hello')
    check(code == 1 and out.endswith('Proceed with this action? [y/N]: \n') and
          not os.path.exists(hello), 'install asks, and no answer is no', out)
    code, out = pkg('install', 'hello', input='y\n')
    check(code == 0 and '[1/1] Installing hello-1.0...\n' in out and os.path.exists(hello),
          'install, answered yes', out)
    check(open(hello).read() == '#!/bin/sh\necho hello\n' and
          os.stat(hello).st_mode & 0o777 == 0o755, 'installed file and mode')
    check(os.readlink(os.path.join(ROOT, 'usr/local/bin/hi')) == 'hello', 'installed link')
    code, out = pkg('install', '-y', 'hello')
    check(code == 0 and 'main repository is up to date.\n' in out and
          'The most recent versions of packages are already installed\n' in out,
          'install updates first, and again does nothing', out)
    code, out = pkg('install', '-yf', 'hello')
    check(code == 0 and 'Installed packages to be REINSTALLED:\n\thello-1.0\n' in out and
          '[1/1] Reinstalling hello-1.0...\n' in out, 'install -f reinstalls', out)
    code, out = pkg('info')
    check(code == 0 and re.match(r'hello-1\.0 +Prints a greeting\n$', out), 'info', out)
    code, out = pkg('info', 'hello')
    check(code == 0 and out.startswith('hello-1.0\nName           : hello\n') and
          re.search(r'^Installed on   : \d{4}-\d\d-\d\d \d\d:\d\d UTC$', out, re.M) and
          'Repository     : main\n' in out and 'Flat size      : 33 B\n' in out and
          'Maintainer     : nobody@example.com\n' in out, 'info of a package', out)
    code, out = pkg('info', '-l', 'hello')
    check(code == 0 and out == 'hello-1.0:\n\t/usr/local/bin/hello\n\t/usr/local/bin/hi\n'
          '\t/usr/local/share/hello/README\n', 'info -l', out)
    code, out = pkg('info', '-e', 'hello')
    check(code == 0 and out == '', 'info -e', out)
    code, out = pkg('info', '-e', 'nope')
    check(code == 1 and out == '', 'info -e of one not installed', out)
    code, out = pkg('info', 'nope')
    check(code == 1 and out == "pkg: nope: not installed\n",
          'info of one not installed, which no repository has', out)
    code, out = pkg('which', '/usr/local/bin/hello')
    check(code == 0 and out == '/usr/local/bin/hello was installed by package hello-1.0\n',
          'which', out)
    code, out = pkg('which', '/usr//local/bin/hello/')
    check(code == 0 and out.startswith('/usr/local/bin/hello was installed'),
          'which, with // and a trailing /', out)
    code, out = pkg('which', '/usr/local/share/hello')
    check(code == 0 and 'by package hello-1.0' in out, 'which of a directory it made', out)
    code, out = pkg('which', '/etc/pkg.conf')
    check(code == 1 and out == '/etc/pkg.conf was not found in the database\n',
          'which of a file no package installed', out)
    code, out = pkg('which', '/etc')
    check(code == 1 and 'not found' in out, "which of a directory it didn't make", out)
    # A name with no / in it is a command, looked for along PATH
    along = '/nowhere::bin:/usr/local/bin:/usr/local/share/hello'
    code, out = pkg('which', 'hello', path=along)
    check(code == 0 and out == '/usr/local/bin/hello was installed by package hello-1.0\n',
          'which of a command finds it along PATH', out)
    code, out = pkg('which', 'README', path=along)
    check(code == 1 and out == 'README was not found along PATH\n',
          '...but not a file there that is not a command', out)
    code, out = pkg('which', 'hello', path='/nowhere')
    check(code == 1 and out == 'hello was not found along PATH\n',
          '...and says so of one that is not along PATH', out)
    stray = os.path.join(ROOT, 'usr/local/bin/stray')
    with open(stray, 'w') as f:
        f.write('#!/bin/sh\n')
    os.chmod(stray, 0o755)
    code, out = pkg('which', 'stray', path=along)
    check(code == 1 and out == '/usr/local/bin/stray was not found in the database\n',
          '...and of a command along PATH that no package installed', out)
    os.unlink(stray)
    code, out = pkg('version')
    check(code == 0 and re.match(r'hello-1\.0 +=\n$', out), 'version', out)
    code, out = pkg('version', '-v')
    check(code == 0 and 'up-to-date with remote' in out, 'version -v', out)

    # checking
    code, out = pkg('check', '-s')
    check(code == 0 and out == '', 'check -s', out)
    code, lines, seen, _ = on_terminal('check')
    check(code == 0 and '[1/1] Checking hello' in seen and
          lines == ['1 package checked, no problems found.', ''],
          'check on a terminal says how far it is, and what it found', seen)
    readme = os.path.join(ROOT, 'usr/local/share/hello/README')
    with open(readme, 'w') as f:
        f.write('Says hullo.\n')
    code, out = pkg('check', '-s', 'hello')
    repair = "To put the files back, type `pkg install -f hello'.\n"
    check(code == 1 and out == 'hello-1.0: checksum mismatch for '
          '/usr/local/share/hello/README\n' + repair,
          'check finds a change, and says how to put the file back', out)
    code, lines, seen, _ = on_terminal('check')
    check(code == 1 and lines == (out.replace(repair, '1 package checked, 1 with problems.\n') +
                                  repair).split('\n'),
          '...on a line of its own on a terminal', seen)
    code, lines, seen, alone = on_terminal('check', stdout=False)
    check(code == 1 and alone == out and
          lines == ['1 package checked, 1 with problems.', ''],
          '...and with the output in a file, the terminal has the rest', (seen, alone))
    with open(readme, 'w') as f:
        f.write('Says hello.\n')
    os.chmod(hello, 0o700)
    code, out = pkg('check')
    check(code == 1 and 'permissions changed for /usr/local/bin/hello' in out and
          out.endswith(repair), 'check finds a mode changed', out)
    os.chmod(hello, 0o755)
    os.rename(hello, hello + '.x')
    code, out = pkg('check', '-a')
    check(code == 1 and 'hello-1.0: missing file /usr/local/bin/hello' in out and
          out.endswith(repair), 'check finds a file gone', out)
    code, out = pkg('install', '-fy', 'hello')
    code2, out2 = pkg('check', '-a')
    check(code == 0 and code2 == 0 and out2 == '' and os.path.exists(hello),
          '...and what check said to type puts it back', (out, out2))
    os.unlink(hello + '.x')
    # A package added from a file is in no repository, so check does not say to
    # install it from one.
    lonely = os.path.join(WORK, 'lonely')
    lonely = os.path.join(lonely, 'All', build('lonely', '1', {'lonely/file': b'one\n'},
                                               repo=lonely))
    code, out = pkg('add', lonely)
    with open(os.path.join(ROOT, 'lonely/file'), 'w') as f:
        f.write('two\n')
    code, out = pkg('check', 'lonely')
    check(code == 1 and out == 'lonely-1: checksum mismatch for /lonely/file\n',
          'check of a changed package that came from a file says only what changed', out)
    code, out = pkg('delete', '-y', 'lonely')

    # files in the way
    before = files_under(ROOT)
    code, out = pkg('install', '-yU', 'clash')
    check(code == 1 and 'already exists, from package hello' in out,
          "won't overwrite another package's file", out)
    check(files_under(ROOT) == before and not os.path.exists(os.path.join(
        DB, 'installed/clash')), '...and changes nothing',
        set(files_under(ROOT)) ^ set(before))
    odd = os.path.join(ROOT, 'usr/local/lib/odd')
    os.makedirs(odd)
    with open(os.path.join(odd, 'a name'), 'w') as f:
        f.write('mine')
    before = files_under(ROOT)
    code, out = pkg('install', '-yU', 'odd')
    check(code == 1 and 'is not from a package' in out,
          "won't overwrite a file no package installed", out)
    check(files_under(ROOT) == before, '...and changes nothing',
          set(files_under(ROOT)) ^ set(before))
    shutil.rmtree(odd)
    code, out = pkg('install', '-yU', 'odd')
    check(code == 0 and os.path.exists(os.path.join(odd, '%a name')),
          'names with spaces and %', out)

    # upgrading
    build('hello', '1.1', {
        'usr/local/bin/hello': (b'#!/bin/sh\necho hello again\n', 0o755),
        'usr/local/bin/hi': ('link', 'hello'),
        'usr/local/share/hello/NEWS': b'Now says it again.\n',
    }, comment='Prints a greeting')
    index()
    pkg('update')
    code, out = pkg('version', '-v')
    check(re.search(r'^hello-1\.0 +<   needs updating \(remote has 1\.1\)$', out, re.M) and
          re.search(r'^odd-1\.0 +=', out, re.M), 'version shows an upgrade', out)
    code, out = pkg('upgrade', '-n')
    check(code == 0 and 'Installed packages to be UPGRADED:\n\thello: 1.0 -> 1.1\n' in out
          and 'Number of packages to be upgraded: 1\n' in out and 'odd' not in out,
          'upgrade -n', out)
    code, out = pkg('upgrade', '-y')
    check(code == 0 and '[1/1] Upgrading hello from 1.0 to 1.1...\n' in out, 'upgrade', out)
    check('again' in open(hello).read() and not os.path.exists(readme) and
          os.path.exists(os.path.join(ROOT, 'usr/local/share/hello/NEWS')),
          'upgrade replaces, removes and adds files')
    code, out = pkg('upgrade', '-y')
    check(code == 0 and out.endswith('Your packages are up to date.\n'),
          'upgrade with nothing to do', out)
    code, out = pkg('check', '-s')
    check(code == 0, 'check after upgrading', out)

    # a release candidate, 1.0~rc1, is before its release, 1.0
    news = 'usr/local/share/rc/NEWS'
    build('rc', '1.0~rc1', {news: b'The candidate.\n'})
    index()
    pkg('update')
    code, out = pkg('install', '-y', 'rc')
    check(code == 0 and 'candidate' in open(os.path.join(ROOT, news)).read(),
          'a package whose version has a ~ is fetched and installed', out)
    build('rc', '1.0', {news: b'The release.\n'})
    index()
    pkg('update')
    code, out = pkg('upgrade', '-y')
    check(code == 0 and '[1/1] Upgrading rc from 1.0~rc1 to 1.0...\n' in out and
          'release' in open(os.path.join(ROOT, news)).read(),
          'upgrade takes 1.0 over 1.0~rc1', out)
    pkg('delete', '-y', 'rc')
    for f in os.listdir(os.path.join(REPO, 'All')):
        if f.startswith('rc-'):
            os.remove(os.path.join(REPO, 'All', f))
    index()
    pkg('update')

    # deleting
    code, out = pkg('delete', '-n', 'hello')
    check(code == 0 and 'Installed packages to be REMOVED:\n\thello: 1.1\n' in out and
          'Number of packages to be removed: 1\n' in out and
          '\nThe operation will free ' in out and os.path.exists(hello), 'delete -n', out)
    code, out = pkg('delete', 'hello')
    check(code == 1 and 'Proceed with deinstalling packages? [y/N]: ' in out and
          os.path.exists(hello), 'delete asks', out)
    code, out = pkg('delete', '-y', 'hello')
    check(code == 0 and '[1/1] Deinstalling hello-1.1...\n' in out, 'delete', out)
    check(not os.path.exists(hello) and not os.path.exists(os.path.join(
        ROOT, 'usr/local/share')), 'delete takes files and the directories it made',
        files_under(ROOT))
    code, out = pkg('delete', '-y', 'hello')
    check(code == 1 and "hello: not installed" in out, 'delete what is not installed', out)
    code, out = pkg('remove', '-y', 'odd')
    check(code == 0 and 'Deinstalling odd-1.0' in out, 'remove is delete', out)

    # from a file, and bad files
    code, out = pkg('add', hello10)
    check(code == 0 and out == 'Installing hello-1.0...\n', 'add', out)
    code, out = pkg('info', 'hello')
    check('Installed from : %s\n' % hello10 in out, '...recording where it came from', out)
    check(open(os.path.join(DB, 'installed/hello')).read().startswith(
        'format 1\nname hello\nversion 1.0\ncomment Prints a greeting\n'
        'abi 2.11BSD:1:i286\nflatsize 33\n'), 'the record')
    code, out = pkg('add', hello10)
    check(code == 0 and 'the most recent version of hello-1.0 is already installed' in out,
          'add again', out)
    code, out = pkg('add', '-f', hello10)
    check(code == 0 and out == 'Reinstalling hello-1.0...\n', 'add -f', out)
    pkg('delete', '-y', 'hello')
    for name, expect in (('nopkg', "does not start with +PKG"),
                         ('dotdot', 'not allowed'),
                         ('future', 'newer pkg'),
                         ('own', "pkg's own directory"),
                         ('twice', 'in the package twice'),
                         ('pkgkey', 'installed, from and server lines are not allowed'),
                         ('noshell', "shell /usr/x is not a file in the package"),
                         ('relshell', "must start with /"),
                         ('pdp11', "built for 2.11BSD:1:pdp11, not 2.11BSD:1:i286"),
                         ('noabi', 'no abi line'),
                         ('text', 'gzip file')):
        before = files_under(ROOT)
        code, out = pkg('add', os.path.join(bad, name + '.pkg'))
        check(code == 1 and expect in out and files_under(ROOT) == before,
              'bad package refused: %s' % name, out)
    code, out = pkg('add', 'nothere.pkg', cwd=WORK)
    check(code == 1 and "can't open nothere.pkg" in out, 'add of a file not there', out)

    # what pkg-build refuses
    local = os.path.join(WORK, 'local')
    for what, files, extra, expect in (
            ('a shell not in it', {'usr/local/bin/other': b'x'},
             [('shell', '/usr/local/bin/ksh2')], 'of a file in the package'),
            ('pkg\'s own key', {'usr/x': b'x'}, [('flatsize', '1')], 'pkg-build or pkg'),
            ('a long name', {'usr/' + 'x' * 64: b'x'}, [], 'longer than 63')):
        try:
            build('ksh2', '0', files, repo=local, extra=extra)
            out = 'built'
        except subprocess.CalledProcessError as e:
            out = e.stderr
        check(expect in out, 'pkg-build refuses %s' % what, out)
        shutil.rmtree(os.path.join(WORK, 'src', 'local', 'ksh2-0'))

    # shells
    shells = os.path.join(ROOT, 'etc', 'shells')
    stock = '# List of known shells\n/bin/sh\n/bin/csh'    # no newline at the end
    with open(shells, 'w') as f:
        f.write(stock)
    os.chmod(shells, 0o640)
    passwd = os.path.join(ROOT, 'etc', 'passwd')

    def users(shell):
        with open(passwd, 'w') as f:
            f.write('root::0:0::/:/bin/sh\nuser::100:100:User:/home/user:%s\n' % shell)

    users('/bin/sh')
    ksh21 = build('ksh2', '1', {'usr/local/bin/ksh2': (b'x', 0o755)}, repo=local,
                  extra=[('shell', '/usr/local/bin/ksh2')])
    code, out = pkg('add', ksh21)
    check(code == 0 and 'Added /usr/local/bin/ksh2 to /etc/shells' in out,
          'add puts its shell in /etc/shells', out)
    check(open(shells).read() == stock + '\n/usr/local/bin/ksh2\n' and
          os.stat(shells).st_mode & 0o777 == 0o640, "...keeping the file's lines and mode",
          open(shells).read())
    code, out = pkg('info', 'ksh2')
    check('Shells         : /usr/local/bin/ksh2\n' in out, 'info shows the shell', out)
    with open(shells, 'w') as f:
        f.write(stock + '\n')
    code, out = pkg('check', 'ksh2')
    check(code == 1 and 'ksh2-1: not in /etc/shells: /usr/local/bin/ksh2' in out,
          'check finds the shell gone from /etc/shells', out)
    with open(shells, 'a') as f:
        f.write('/usr/local/bin/ksh2\n')
    users('/usr/local/bin/ksh2')
    before = files_under(ROOT)
    code, out = pkg('delete', '-y', 'ksh2')
    check(code == 1 and '/usr/local/bin/ksh2 is the login shell of user' in out and
          files_under(ROOT) == before, "delete refused while it's someone's login shell", out)
    ksh22 = build('ksh2', '2', {'usr/local/bin/ksh3': (b'x', 0o755)}, repo=local,
                  extra=[('shell', '/usr/local/bin/ksh3')])
    code, out = pkg('add', ksh22)
    check(code == 1 and 'login shell of user' in out and files_under(ROOT) == before,
          '...and so is an upgrade that drops it', out)
    users('/bin/sh')
    code, out = pkg('add', ksh22)
    check(code == 0 and 'Took /usr/local/bin/ksh2 out of /etc/shells' in out and
          'Added /usr/local/bin/ksh3' in out, 'an upgrade changes its shells', out)
    code, out = pkg('delete', '-y', 'ksh2')
    check(code == 0 and 'Took /usr/local/bin/ksh3 out of /etc/shells' in out and
          open(shells).read() == stock + '\n', 'delete takes its shell out', out)
    os.remove(shells)
    code, out = pkg('add', ksh21)
    check(code == 0 and "can't add /usr/local/bin/ksh2 to /etc/shells" in out,
          'no /etc/shells: installs, and says so', out)
    pkg('delete', '-y', 'ksh2')
    os.remove(passwd)

    # a message to whoever installs a package: last, once, and not for an upgrade
    said = [('message', 'To start it, set chat=YES.'), ('message', 'It is off now.')]
    chat = {'usr/local/chat': b'chat\n'}
    build('chat', '1', chat, extra=said)
    build('zchat', '1', {'usr/local/zchat': b'z\n'}, extra=[('message', 'Hello.')])
    index()
    tail = '\nMessage from chat-1:\nTo start it, set chat=YES.\nIt is off now.\n'
    code, out = pkg('install', '-y', 'chat', 'zchat')
    check(code == 0 and out.endswith('Installing zchat-1...\n' + tail +
                                     '\nMessage from zchat-1:\nHello.\n'),
          'the messages come after all that is installed', out)
    code, out = pkg('info', 'chat')
    check(out.endswith('\nMessage        :\nTo start it, set chat=YES.\nIt is off now.\n'),
          '...and info shows one again', out)
    build('chat', '2', chat, extra=said)
    index()
    code, out = pkg('upgrade', '-y')
    check(code == 0 and 'Upgrading chat from 1 to 2' in out and 'Message' not in out,
          'an upgrade shows none', out)
    pkg('delete', '-y', 'chat', 'zchat')
    code, out = pkg('add', os.path.join(REPO, 'All', 'chat-1.pkg'))
    check(code == 0 and out == 'Installing chat-1...\n' + tail, 'add shows it too', out)
    pkg('delete', '-y', 'chat')
    os.unlink(os.path.join(REPO, 'All', 'chat-1.pkg'))
    os.unlink(os.path.join(REPO, 'All', 'chat-2.pkg'))
    os.unlink(os.path.join(REPO, 'All', 'zchat-1.pkg'))
    index()

    # the network misbehaving
    conf('server %s' % (base + '/damaged/'), 'key %s' % pub)
    code, out = pkg('install', '-y', 'hello')
    check(code == 1 and "does not match the package list" in out and not temporaries(),
          'damaged download refused', out)
    conf('server %s' % (base + '/redirect/'), 'key %s' % pub)
    code, out = pkg('install', '-y', 'hello')
    check(code == 0 and 'update completed' in out and 'Installing hello-1.1' in out,
          'update and install through a redirect', out)
    pkg('delete', '-y', 'hello')
    conf('server %s' % (base + '/https/'), 'key %s' % pub)
    code, out = pkg('update')
    check(code == 1 and "HTTPS, which pkg can't use" in out, 'redirect to HTTPS refused', out)
    conf('server %s' % (base + '/chunked/'), 'key %s' % pub)
    code, out = pkg('install', '-y', 'hello')
    check(code == 0 and 'update completed' in out and 'Installing hello-1.1' in out,
          'update and install with chunked replies', out)
    conf('server http://0x7F.0x00.0x00.0x01:%d/plain/' % port, 'key %s' % pub)
    code, out = pkg('update')
    check(code == 0, 'an address in hex', out)
    conf('server http://localhost:1/', 'key %s' % pub)
    code, out = pkg('update')
    check(code == 1 and "can't connect" in out, 'server not there', out)
    conf('server http://no-such-host.invalid/', 'key %s' % pub)
    code, out = pkg('update')
    check(code == 1 and ('no host' in out or "can't look up" in out), 'no such host', out)
    conf('server https://example.com/', 'key %s' % pub)
    code, out = pkg('update')
    check(code == 1 and "can't use HTTPS" in out, 'https:// refused', out)

    # a repository in a directory of this system's
    here = os.path.join(WORK, 'here')
    shutil.copytree(REPO, here)
    conf('server file://%s' % here, 'key %s' % pub)
    code, out = pkg('update')
    check(code == 0 and 'main repository update completed' in out, 'update from file:///', out)
    code, out = pkg('update')
    check(code == 0 and 'main repository is up to date.\n' in out, '...when nothing has changed',
          out)
    code, out = pkg('install', '-fy', 'hello')
    check(code == 0 and 'Reinstalling hello-1.1' in out and 'to be downloaded' not in out and
          '\nfrom file://%s/All/hello-1.1.pkg\n' % here in record('hello'),
          '...installs a package, with nothing to download', out + record('hello'))
    check(os.path.exists(os.path.join(here, 'All', 'hello-1.1.pkg')) and not temporaries() and
          not os.listdir(os.path.join(DB, 'download')),
          '...from where it is, and leaves it there', os.listdir(os.path.join(DB, 'download')))
    pkg('delete', '-y', 'hello')
    with open(os.path.join(here, 'All', 'hello-1.1.pkg'), 'r+b') as f:
        f.seek(100)
        f.write(b'\0\0\0\0')
    code, out = pkg('install', '-Uy', 'hello')
    check(code == 1 and 'does not match the package list' in out and
          'The file is damaged' in out and not record('hello'), '...but not a damaged one', out)
    os.unlink(os.path.join(here, 'All', 'hello-1.1.pkg'))
    code, out = pkg('install', '-Uy', 'hello')
    check(code == 1 and "can't read %s/All/hello-1.1.pkg" % here in out and
          not record('hello'), '...nor one that is not there', out)
    with open(os.path.join(here, 'index'), 'a') as f:
        f.write('# changed\n')
    code, out = pkg('update')
    check(code == 1 and 'is not signed by a trusted key' in out, '...nor a changed list', out)
    os.unlink(os.path.join(here, 'index.sig'))
    code, out = pkg('update')
    check(code == 1 and 'is not signed by a trusted key' in out, '...nor one with no signature',
          out)
    shutil.rmtree(here)
    code, out = pkg('update')
    check(code == 1 and "can't read %s/index" % here in out and
          'using the old package list from main' in out, 'no such directory', out)
    conf('server file://localhost/', 'key %s' % pub)
    code, out = pkg('update')
    check(code == 1 and 'not an http:// or file:/// address' in out,
          'a file: address with a host refused', out)
    conf('server %s' % url, 'key %s' % pub)
    code, out = pkg('install', '-y', 'hello')
    check(code == 0 and record('hello'), 'the server again after a file:/// repository', out)
    conf('server %s' % url, 'key %s' % pub)
    pkg('update')

    # the lock
    lock = os.path.join(DB, 'lock')
    with open(lock, 'w') as f:
        f.write('%d\n' % os.getpid())
    code, out = pkg('delete', '-y', 'hello')
    check(code == 1 and 'another pkg is running' in out, 'lock held', out)
    with open(lock, 'w') as f:
        f.write('999999\n')
    code, out = pkg('delete', '-y', 'hello')
    check(code == 0 and not os.path.exists(lock), 'stale lock', out)

    # several repositories
    pub2 = tool(os.path.join(TOOLS, 'pkg-repo.py'), 'keygen', KEY2).strip()
    build('hello', '2.0', {'usr/local/bin/hello': (b'#!/bin/sh\necho hello from extra\n',
                                                   0o755)}, repo=REPO2)
    build('only', '1.0', {'usr/local/bin/only': b'only\n'}, repo=REPO2)
    index(REPO2, KEY2)
    second = base + '/second/'
    conf('server %s' % url, 'key %s' % pub, 'repo extra %s %s' % (second, pub2))
    code, out = pkg('update')
    check(code == 0 and 'main repository is up to date.\n' in out and
          'Updating extra repository catalogue...\n'
          'extra repository update completed. 2 packages processed.\n' in out,
          'update gets every repository', out)
    code, out = pkg('search', 'hello')
    check(out == '%-20s Prints a greeting\n%-20s A test package\n' % ('hello-1.1',
                                                                     'hello-2.0'),
          "search shows each repository's", out)
    code, out = pkg('install', '-y', 'hello')
    check(code == 0 and '\thello: 1.1 [main]\n' in out and 'Installing hello-1.1' in out,
          'the first repository with a package has it, not the highest version', out)
    code, out = pkg('upgrade', '-y')
    check(code == 0 and 'up to date' in out, "upgrade doesn't take another repository's",
          out)
    code, out = pkg('install', '-y', 'only')
    check(code == 0 and '\tonly: 1.0 [extra]\n' in out, 'install from the one with it', out)
    code, out = pkg('install', '-y', '-r', 'extra', 'hello')
    check(code == 0 and '\thello: 1.1 -> 2.0 [extra]\n' in out and
          'from extra' in open(hello).read(), 'install -r', out)
    code, out = pkg('info', 'hello')
    check('Repository     : extra\n' in out, 'info names the repository', out)
    build('hello', '3.0', {'usr/local/bin/hello': (b'#!/bin/sh\necho hello 3\n', 0o755)})
    index()
    code, out = pkg('upgrade', '-y')
    check(code == 0 and 'up to date' in out,
          'upgrade stays with the repository a package came from', out)
    code, out = pkg('install', '-yUrmain', 'hello')
    check(code == 0 and 'Upgrading hello from 2.0 to 3.0' in out, '...until told', out)
    code, out = pkg('install', '-yU', '-r', 'extra', 'hello')
    check(code == 0 and 'Installed packages to be DOWNGRADED:\n\thello: 3.0 -> 2.0' in out
          and 'Downgrading hello from 3.0 to 2.0' in out, 'downgrade', out)
    pkg('delete', '-y', 'hello')
    pkg('add', hello10)
    code, out = pkg('upgrade', '-yU')
    check(code == 0 and 'Upgrading hello from 1.0 to 3.0' in out,
          'one installed from a file follows the first repository that has it', out)
    pkg('delete', '-y', 'hello')
    code, out = pkg('install', '-yU', '-r', 'nowhere', 'hello')
    check(code == 1 and "nowhere: no such repository" in out, 'install -r nowhere',
          out)
    code, out = pkg('install', '-yU', '-r', 'extra', 'odd')
    check(code == 1 and "No packages available to install matching 'odd'" in out,
          "install -r of one that isn't there", out)
    code, out = pkg('search', '-r', 'extra', '.')
    check(code == 0 and 'only-1.0' in out and 'odd' not in out, 'search -r', out)

    # whose keys sign what
    conf('server %s' % second, 'key %s' % pub, 'repo extra %s %s' % (second, pub2))
    code, out = pkg('update')
    check(code == 1 and "is not signed by a trusted key.\n" in out and
          'using the old package list from main' in out,
          "main doesn't trust another repository's key", out)
    code, out = pkg('search', 'hello')
    check('hello-3.0' in out, '...and keeps its old list', out)
    conf('server %s' % url, 'key %s' % pub, 'repo extra %s %s' % (url, pub2))
    code, out = pkg('update')
    check(code == 1 and "is not signed by a trusted key for extra" in out,
          "a repo doesn't trust main's key", out)
    conf('server %s' % url, 'repo extra %s %s' % (second, pub2))
    code, out = pkg('update', '-f')
    check(code == 1 and "is not signed by a trusted key.\n" in out,
          "a repo's key doesn't sign main's list", out)
    conf('server %s' % url, 'key %s' % pub, 'repo loose %s unsigned' % (base + '/unsigned/'))
    code, out = pkg('update')
    check(code == 0 and "the package list from loose is not signed" in out and
          "main is not" not in out, 'a repo taken unsigned', out)
    conf('server %s' % url, 'key %s' % pub, 'repo loose %s' % (base + '/unsigned/'))
    code, out = pkg('update')
    check(code == 1 and 'trusted key for loose' in out, "...and refused once it isn't", out)

    # repositories coming and going
    conf('server %s' % url, 'key %s' % pub, 'repo extra %s %s' % (second, pub2))
    pkg('update')
    pkg('install', '-yU', '-r', 'extra', 'hello')
    lists = os.path.join(DB, 'lists')
    check(sorted(os.listdir(lists)) == ['extra', 'main'], 'a list per repository',
          os.listdir(lists))
    conf('server %s' % url, 'key %s' % pub, 'repo extra http://localhost:1/ %s' % pub2)
    code, out = pkg('update')
    check(code == 1 and "can't connect" in out and
          'using the old package list from extra' in out, 'a repository down', out)
    code, out = pkg('search', '-r', 'extra', 'hello')
    check(code == 0 and 'hello-2.0' in out, '...keeps its list', out)
    conf('server %s' % url, 'key %s' % pub)
    code, out = pkg('update')
    check(code == 0 and 'extra' not in out and os.listdir(lists) == ['main'],
          'a repository taken out of pkg.conf is dropped', out)
    code, out = pkg('upgrade', '-yU')
    check('hello came from extra, and pkg has no package list from there' in out and
          'up to date' not in out, "...and what came from it isn't upgraded from elsewhere",
          out)
    code, out = pkg('upgrade', '-yU', 'hello')
    check(code == 1 and 'came from extra' in out, '...even when named', out)
    code, out = pkg('version')
    check(re.search(r'^hello-2\.0 +\?$', out, re.M), 'version marks it ?', out)
    pkg('delete', '-y', 'hello', 'only')

    # pkg.conf mistakes
    conf('server %s' % url, 'key %s' % pub, 'repo main %s %s' % (second, pub2),
         'repo extra %s %s' % (second, pub2), 'repo extra %s %s' % (url, pub),
         'repo bad %s 1234' % second, 'frob')
    code, out = pkg('update')
    check('repo main: bad name' in out and
          'two repo lines for extra' in out and "bad key `1234' for repo bad" in out
          and "`frob' not understood" in out and 'extra repository update completed' in out,
          'pkg.conf lines that are no good', out)
    conf('server %s' % url, 'key %s' % pub)
    pkg('update')

    # the command line
    for args, expect in ((['instal', 'hello'], "instal: no such command"),
                         (['-x', 'info'], "-x: no such option"),
                         (['-r'], '-r needs a directory'),
                         (['-r', '/no/such/dir', 'info'], "not a directory"),
                         (['search', 'a', 'b'], 'usage: pkg search [-c] [-r repo] [word]\n'),
                         (['which', 'a', 'b'], 'usage: pkg which /path | command\n'),
                         (['info', '-x'], 'pkg info has no -x option'),
                         (['install', '-r'], "-r needs a repository's name"),
                         (['info', '-F'], 'usage: pkg info'),
                         (['info', '-e'], 'usage: pkg info'),
                         (['update', 'x'], 'usage: pkg update [-f]\n'),
                         (['help', 'nope'], "nope: no such command"),
                         (['which', 'usr/local/bin/hello'], 'must start with /'),
                         (['which', '/usr/local/bin/../bin/hello'], 'no . or ..')):
        code, out = pkg(*args, root=args[0] != '-r')
        check(code == 2 and expect in out and len(out.splitlines()) <= 2,
              'mistake: pkg %s' % ' '.join(args), out)
    code, out, err = pkg(split=True)
    check(code == 2 and out == '' and err.startswith('usage: pkg'), 'pkg alone', err)
    for args in (['help'], ['-h'], ['--help']):
        code, out, err = pkg(*args, split=True)
        check(code == 0 and out.startswith('usage: pkg') and '  which     which' in out and
              err == '', 'pkg %s' % ' '.join(args), out + err)
    code, out = pkg('help', 'install')
    check(code == 0 and out.startswith('usage: pkg install [-fnUxy] [-r repo] package ...\n\n'
                                       'Install packages from the repositories.\n') and
          "-U       don't update" in out, 'pkg help install', out)
    code, out = pkg('-v')
    check(code == 0 and re.match(r'\d+\.\d+(p\d+)?\n$', out), 'pkg -v', out)
    code, out = pkg('delete', '-y', '--', '-x')
    check(code == 1 and "-x: not installed" in out, '-- ends the options', out)

    # format 2: hard links, owners, config files and kernels, and records of any size
    check(package_members(hello10)[0].startswith('format 1\n'),
          'a package with none of them is format 1', package_members(hello10)[0])
    a = os.path.join(ROOT, 'usr', 'local', 'bin', 'a')
    b = os.path.join(ROOT, 'usr', 'local', 'bin', 'b')
    c = os.path.join(ROOT, 'usr', 'local', 'bin', 'c')
    links1 = build('links', '1', {'usr/local/bin/a': (b'one\n', 0o755),
                                  'usr/local/bin/b': ('hard', 'usr/local/bin/a')}, repo=local)
    meta, members = package_members(links1)
    check(meta.startswith('format 2\n') and members['usr/local/bin/b'].islnk() and
          members['usr/local/bin/b'].linkname == 'usr/local/bin/a',
          'a file with two names is one file and a link, in format 2', meta)
    code, out = pkg('add', links1)
    check(code == 0 and os.path.samefile(a, b) and
          'h\tusr/local/bin/b\tusr/local/bin/a\n' in record('links'),
          'add makes the link', out + record('links'))
    code, out = pkg('check', 'links')
    check(code == 0 and out == '', 'check passes the link', out)
    os.unlink(b)
    shutil.copy(a, b)
    code, out = pkg('check', 'links')
    check(code == 1 and 'links-1: no longer linked to its other name: /usr/local/bin/b' in out,
          'check finds the link broken', out)
    links2 = build('links', '2', {'usr/local/bin/a': (b'two\n', 0o755),
                                  'usr/local/bin/c': ('hard', 'usr/local/bin/a')}, repo=local)
    code, out = pkg('add', links2)
    check(code == 0 and not os.path.exists(b) and os.path.samefile(a, c) and
          open(c).read() == 'two\n' and pkg('check', 'links')[0] == 0,
          'upgrade moves the link and drops the old one', out)
    code, out = pkg('delete', '-y', 'links')
    check(code == 0 and not os.path.exists(a) and not os.path.exists(c), 'delete takes both',
          out)

    # In a directory the install makes, files and links go straight to their places,
    # also after another directory has been made in it.
    nd = os.path.join(ROOT, 'usr', 'local', 'nd')
    made = {'usr/local/nd/a': (b'one\n', 0o755),
            'usr/local/nd/b': ('hard', 'usr/local/nd/a'),
            'usr/local/nd/sub/s': b'sub\n',
            'usr/local/nd/y': ('link', 'a'),
            'usr/local/nd/z': ('hard', 'usr/local/nd/a')}
    newdir1 = build('newdir', '1', made, repo=local)
    code, out = pkg('add', newdir1)
    check(code == 0 and os.path.samefile(os.path.join(nd, 'a'), os.path.join(nd, 'b')) and
          os.path.samefile(os.path.join(nd, 'a'), os.path.join(nd, 'z')) and
          os.readlink(os.path.join(nd, 'y')) == 'a' and
          open(os.path.join(nd, 'sub', 's')).read() == 'sub\n' and
          pkg('check', 'newdir')[0] == 0 and not temporaries(),
          'files and links in a directory the install makes', out + str(temporaries()))
    code, out = pkg('delete', '-y', 'newdir')
    check(code == 0 and not os.path.exists(nd), '...and delete takes them and it', out)
    # A package that fails after them leaves nothing.
    build('inway', '1', {'usr/local/zz/f': b'mine\n'}, repo=local)
    code, out = pkg('add', os.path.join(local, 'All', 'inway-1.pkg'))
    before = files_under(ROOT)
    newbad1 = build('newbad', '1', dict(made, **{'usr/local/zz/f': b'theirs\n'}), repo=local)
    code, bad = pkg('add', newbad1)
    check(code == 1 and 'already exists, from package inway' in bad and
          files_under(ROOT) == before and not record('newbad'),
          'one that fails after them leaves nothing',
          bad + str(set(files_under(ROOT)) ^ set(before)))
    code, out = pkg('delete', '-y', 'inway')
    check(code == 0, '...and the package in its way goes', out)

    src = os.path.join(WORK, 'owned')
    with open(src, 'wb') as f:
        f.write(b'game\n')
    owned = pkg_build.write([('name', 'owned'), ('version', '1'), ('comment', 'x')], [],
                            [pkg_build.Member('usr', 'd', 0o755),
                             pkg_build.Member('usr/games', 'd', 0o755),
                             pkg_build.Member('usr/games/g', 'f', 0o2755, 3, 7, src=src,
                                              uname='bin', gname='games')], local)
    meta, members = package_members(owned)
    g = members['usr/games/g']
    check(meta.startswith('format 1\n') and (g.uid, g.gid, g.mode) == (3, 7, 0o2755),
          'a member keeps its owner, group and mode', (meta, g.uid, g.gid, oct(g.mode)))
    code, out = pkg('add', owned)
    check(code == 0 and 'f\tusr/games/g\t2755\t3\t7\t5\t' in record('owned') and
          pkg('check', 'owned')[0] == 0, '...and the record has them', out + record('owned'))
    pkg('delete', '-y', 'owned')

    many = {'usr/local/share/many/%04d-%s' % (i, 'x' * 40): b'%d\n' % i for i in range(700)}
    big1 = build('many', '1', many, repo=local)
    code, out = pkg('add', big1)
    size = os.path.getsize(os.path.join(DB, 'installed', 'many'))
    check(code == 0 and size > 40000 and pkg('check', 'many')[0] == 0 and
          pkg('info', '-l', 'many')[1].count('\n') == 701,
          'a record of more than 32000 bytes', '%d bytes\n%s' % (size, out))
    del many['usr/local/share/many/0000-' + 'x' * 40]
    big2 = build('many', '2', many, repo=local)
    code, out = pkg('add', big2)
    check(code == 0 and 'Upgrading many from 1 to 2' in out and pkg('check', 'many')[0] == 0
          and len(os.listdir(os.path.join(ROOT, 'usr', 'local', 'share', 'many'))) == 699,
          '...is read back for an upgrade', out)
    pkg('delete', '-y', 'many')

    cfgfile = os.path.join(ROOT, 'etc', 'cfg.conf')
    pkgnew = cfgfile + '.pkgnew'

    def cfg(version, text):
        return build('cfg', version, {'etc/cfg.conf': text.encode()}, repo=local,
                     extra=[('config', '/etc/cfg.conf')])

    def write(text):
        with open(cfgfile, 'w') as f:
            f.write(text)

    def text():
        return open(cfgfile).read() if os.path.exists(cfgfile) else None

    c1, c2, c3, c4, c5 = (cfg('1', 'one\n'), cfg('2', 'two\n'), cfg('3', 'two\n'),
                          cfg('4', 'four\n'), cfg('5', 'five\n'))
    check(package_members(c1)[0].startswith('format 2\n'), 'a config file makes format 2',
          package_members(c1)[0])
    code, out = pkg('add', c1)
    check(code == 0 and text() == 'one\n', 'a config file is installed', out)
    code, out = pkg('add', c2)
    check(code == 0 and text() == 'two\n' and not os.path.exists(pkgnew),
          'one not changed here is upgraded', out)
    write('mine\n')
    code, out = pkg('check', 'cfg')
    check(code == 0 and out == '', 'check leaves a changed config file be', out)
    code, out = pkg('add', c3)
    check(code == 0 and text() == 'mine\n' and not os.path.exists(pkgnew) and
          'changed' not in out, 'one changed here stays, if the package\'s is the same', out)
    code, out = pkg('add', c4)
    check(code == 0 and text() == 'mine\n' and open(pkgnew).read() == 'four\n' and
          'Kept /etc/cfg.conf, which has been changed; the new one is '
          '/etc/cfg.conf.pkgnew\n' in out, '...and if not, the new one is FILE.pkgnew', out)
    os.unlink(pkgnew)
    write('five\n')
    code, out = pkg('add', c5)
    check(code == 0 and text() == 'five\n' and not os.path.exists(pkgnew),
          'one changed here to the new one stays', out)
    write('mine again\n')
    code, out = pkg('delete', '-y', 'cfg')
    check(code == 0 and text() == 'mine again\n' and
          'Kept /etc/cfg.conf, which has been changed\n' in out,
          'delete leaves a changed config file', out)
    code, out = pkg('add', c1)
    check(code == 0 and text() == 'mine again\n' and open(pkgnew).read() == 'one\n',
          'one there before the package goes beside it', out)
    os.unlink(pkgnew)
    code, out = pkg('delete', '-y', 'cfg')
    write('one\n')
    code, out = pkg('add', c1)
    check(code == 0 and not os.path.exists(pkgnew) and pkg('delete', '-y', 'cfg')[0] == 0
          and text() is None, '...unless it\'s the same, and then it\'s the package\'s', out)
    try:
        build('cfglink', '1', {'etc/x': b'x', 'etc/y': ('hard', 'etc/x')}, repo=local,
              extra=[('config', '/etc/x')])
        out = 'built'
    except subprocess.CalledProcessError as e:
        out = e.stderr
    check("a config file can't have another name" in out,
          'pkg-build refuses a config file with two names', out)

    unix = os.path.join(ROOT, 'unix')
    k1 = build('kern', '1', {'unix': (b'kernel one\n', 0o744)}, repo=local,
               extra=[('kernel', '/unix')])
    k2 = build('kern', '2', {'unix': (b'kernel two\n', 0o744)}, repo=local,
               extra=[('kernel', '/unix')])
    code, out = pkg('add', k1)
    check(code == 0 and open(unix).read() == 'kernel one\n' and
          not os.path.exists(unix + '.old') and 'kernel' not in out,
          'a first kernel is just installed', out)
    code, out = pkg('add', k2)
    check(code == 0 and open(unix).read() == 'kernel two\n' and
          open(unix + '.old').read() == 'kernel one\n' and
          "Type `reboot' to start the new kernel, /unix.  The old one is /unix.old.\n"
          in out and pkg('check', 'kern')[0] == 0,
          'a new kernel keeps the one before as /unix.old', out)
    pkg('delete', '-y', 'kern')
    os.unlink(unix + '.old')

    # install -x: the names are patterns
    code, out = pkg('install', '-n', '-x', '^hel', '^OD')
    check(code == 0 and '\thello: ' in out and '\todd: ' in out and 'clash' not in out,
          'install -x takes every package a pattern matches', out)
    code, out = pkg('install', '-n', '-x', '^hel', 'nothing.*here')
    check(code == 1 and "matching 'nothing.*here'" in out and 'hello' not in out,
          '...and refuses a pattern that matches none', out)

    # pkg upgrades itself first. With -r, the pkg that is running is not the
    # one it upgraded, so the running pkg carries on with the rest itself.
    new_pkg = {'usr/local/pkg': (b'#!/bin/sh\necho the new pkg ran\n', 0o755)}
    build('pkg', '1.0', new_pkg, comment='Installs packages')
    index()
    pkg('install', '-y', 'pkg')
    pkg('add', hello10)
    code, out = pkg('delete', '-y', 'pkg')
    check(code == 1 and 'pkg delete -f pkg' in out, "delete won't take pkg", out)
    build('pkg', '1.1', new_pkg, comment='Installs packages')
    index()
    code, out = pkg('upgrade', '-y')
    check(code == 0 and 'New version of pkg detected; it needs to be installed first.\n' in out
          and 'Upgrading pkg from 1.0 to 1.1' in out and 'hello' not in out.split(
              'Upgrading pkg')[0] and
          out.index('Upgrading pkg') < out.index('Upgrading hello from 1.0 to 3.0'),
          'upgrade does pkg first', out)
    build('pkg', '1.2', new_pkg, comment='Installs packages')
    build('hello', '3.1', {'usr/local/bin/hello': (b'#!/bin/sh\necho hello 3\n', 0o755)})
    index()
    code, out = pkg('upgrade', '-y', 'hello', 'pkg')
    check(code == 0 and out.index('Upgrading pkg from 1.1 to 1.2') <
          out.index('Upgrading hello from 3.0 to 3.1'), '...even when it is named last', out)
    code, out = pkg('delete', '-yf', 'pkg', 'hello')
    check(code == 0 and 'Deinstalling pkg-1.2' in out, 'delete -f takes pkg', out)

    # The system's packages, base- and src-, go together, and files move between them
    def system(name, version, files, more=()):
        return build(name, version, files, extra=[('origin', 'system/' + name)] + list(more))
    system('base-a', '1', {'bin/a': (b'a 1\n', 0o755), 'bin/moves': (b'moves\n', 0o755),
                           'etc/a.conf': b'a\n'}, [('config', '/etc/a.conf')])
    system('base-b', '1', {'bin/b': (b'b 1\n', 0o755)})
    system('base-c', '1', {'bin/c': (b'c 1\n', 0o755)})
    system('src-a', '1', {'usr/src/a.c': b'a 1\n'})
    system('src-b', '1', {'usr/src/b.c': b'b 1\n'})
    # and its packages that can be left out, as cc and games are, beside one that is
    # not the system's
    system('cc', '1', {'bin/cc': (b'cc 1\n', 0o755)})
    system('games', '1', {'usr/games/g': (b'g 1\n', 0o755)})
    build('other', '1', {'bin/other': (b'other 1\n', 0o755)})
    index()
    code, out = pkg('install', '-y', 'base-a', 'src-a')
    check(code == 0 and all(record(n) for n in ('base-a', 'base-b', 'base-c', 'src-a')) and
          not record('src-b') and "The packages of the system are upgraded together" in out,
          'installing one of the system\'s packages installs the rest, but no sources', out)
    check(not record('cc') and not record('games'),
          '...and none of the packages that can be left out', out)
    check(record('pkg') and out.index('Installing pkg-') < out.index('Installing base-'),
          '...and pkg, first', out)
    code, out = pkg('install', '-y', 'cc', 'other')
    check(code == 0 and record('cc') and record('other') and
          'upgraded together' not in out, 'cc and another package install alone', out)
    code, out = pkg('search')
    check(code == 0 and 'hello-' in out and 'base-' not in out and 'src-' not in out,
          'search without a word leaves out the system\'s packages', out)
    conf_a = os.path.join(ROOT, 'etc/a.conf')
    with open(conf_a, 'w') as f:
        f.write('mine\n')
    system('base-a', '2', {'bin/a': (b'a 2\n', 0o755)})
    system('base-b', '2', {'bin/b': (b'b 2\n', 0o755), 'bin/moves': (b'moves\n', 0o755),
                           'etc/a.conf': b'a\n'}, [('config', '/etc/a.conf')])
    system('base-d', '1', {'bin/d': (b'd 1\n', 0o755)})
    system('src-a', '2', {'usr/src/a.c': b'a 2\n'})
    system('cc', '2', {'bin/cc': (b'cc 2\n', 0o755)})
    system('games', '2', {'usr/games/g': (b'g 2\n', 0o755)})
    build('other', '2', {'bin/other': (b'other 2\n', 0o755)})
    os.unlink(os.path.join(REPO, 'All', 'base-c-1.pkg'))
    index()
    code, out = pkg('upgrade', '-y', 'base-b')
    check(code == 0 and 'Upgrading cc from 1 to 2' in out and not record('games') and
          'version 1' in record('other'),
          'upgrading one upgrades the system\'s other packages that are installed, such '
          'as cc, and no package that is not the system\'s', out)
    check(code == 0 and 'Upgrading base-a from 1 to 2' in out and 'Installing base-d-1' in out
          and 'Upgrading src-a from 1 to 2' in out and not record('src-b') and
          out.index('Installing base-d-1') < out.index('Deinstalling base-c-1') and
          not os.path.exists(os.path.join(ROOT, 'bin/c')),
          'upgrading one upgrades the rest, adds the new and removes the dropped, last', out)
    check("base-b took over 2 of base-a's files" in out and 'bin/moves' in record('base-b')
          and 'bin/moves' not in record('base-a') and 'etc/a.conf' in record('base-b') and
          open(os.path.join(ROOT, 'bin/moves')).read() == 'moves\n' and
          open(conf_a).read() == 'mine\n' and not os.path.exists(conf_a + '.pkgnew') and
          pkg('check', 'base-a', 'base-b')[0] == 0,
          'files move between them, a config file kept as it was changed', out)
    code, out = pkg('delete', '-y', 'cc', 'other')
    check(code == 0 and not record('cc') and not record('other'), 'cc and the other go', out)
    for f in ('cc-1', 'cc-2', 'games-1', 'games-2', 'other-1', 'other-2'):
        os.unlink(os.path.join(REPO, 'All', f + '.pkg'))
    index()

    # Publishing: a package that pkg-base.py no longer makes has to be dropped from the
    # list before a new base- package goes in
    spec = importlib.util.spec_from_file_location('pkg_publish',
                                                  os.path.join(TOOLS, 'pkg-publish.py'))
    pkg_publish = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pkg_publish)
    pkg_publish.SITE = os.path.join(WORK, 'site')

    def publish(*args):
        said = io.StringIO()
        sys.argv = ['pkg-publish.py', '-t', '-n'] + list(args)
        try:
            with contextlib.redirect_stdout(said):
                pkg_publish.main()
        except SystemExit as e:
            return str(e.code)
        return said.getvalue()
    where = [KEY, 's3://bucket', url]
    listed = [l.split('\t')[0] for l in open(os.path.join(REPO, 'index')) if '\t' in l]
    gone = sorted(n for n in listed if n.startswith(('base-', 'src-')))
    kernel = os.path.join(WORK, 'kernel')
    build('base-kernel', '1', {'unix': b'a kernel\n'}, repo=kernel)
    kernel = os.path.join(kernel, 'All', 'base-kernel-1.pkg')
    out = publish(*where, kernel)
    check('no longer makes: %s. ' % ', '.join(gone) in out and
          out.endswith(' '.join('-d ' + n for n in gone)),
          'pkg-publish names the packages to drop from the list', out)
    opt = os.path.join(WORK, 'opt')
    build('cc', '9', {'bin/cc': (b'a compiler\n', 0o755)}, repo=opt)
    out = publish(*where, os.path.join(opt, 'All', 'cc-9.pkg'))
    check('no longer makes: %s. ' % ', '.join(gone) in out,
          '...also when the new package is one of the system\'s that can be left out', out)
    out = publish('-d', 'nope', *where, kernel)
    check('-d nope: the list has no package of that name' in out,
          '...and refuses to drop one that is not in it', out)
    out = publish(*(a for n in gone for a in ('-d', n)), *where, kernel)
    now = [l.split('\t')[0] for l in open(os.path.join(WORK, 'site', 'index')) if '\t' in l]
    check('would add base-kernel 1 and drop %s from the list' % ', '.join(gone) in out and
          sorted(now) == sorted((set(listed) - set(gone)) | {'base-kernel'}),
          '-d drops them, and keeps the rest', (out, now))
    out = publish('-d', 'hello', *where)
    now = [l.split('\t')[0] for l in open(os.path.join(WORK, 'site', 'index')) if '\t' in l]
    check('would drop hello from the list' in out and 'hello' not in now and
          len(set(now)) == len(set(listed)) - 1, '-d works with no package to add', (out, now))

    code, out = pkg('delete', '-y', 'base-a')
    check(code == 1 and "base-a is part of the system; type `pkg delete -f base-a' to remove it"
          in out and record('base-a'), "delete won't take one of the system's packages", out)
    pkg('add', hello10)
    taker = system('base-x', '1', {'usr/local/bin/hello': b'mine\n'})
    code, out = pkg('add', os.path.join(REPO, 'All', taker))
    check(code == 1 and 'already exists, from package hello' in out and not record('base-x'),
          "nor take a file over from a package that isn't the system's", out)
    os.unlink(os.path.join(REPO, 'All', taker))

    # An upgrade of the system removes nothing until every package of it is installed.
    # Here base-b 3 takes bin/roam and etc/roam.conf from base-a, and bin/d from base-d,
    # which the server drops.  base-a 4 also drops bin/gone, which no package takes.
    # base-b 3 does not arrive the first time.
    in_root = lambda rel: os.path.exists(os.path.join(ROOT, rel))
    system('base-a', '3', {'bin/a': (b'a 3\n', 0o755), 'bin/roam': (b'roam\n', 0o755),
                           'bin/gone': (b'gone\n', 0o755), 'etc/roam.conf': b'roam\n'},
           [('config', '/etc/roam.conf')])
    index()
    code, out = pkg('upgrade', '-y')
    check(code == 0 and in_root('bin/roam') and in_root('bin/gone'), 'base-a 3 installs', out)
    roam_conf = os.path.join(ROOT, 'etc/roam.conf')
    with open(roam_conf, 'w') as f:
        f.write('mine\n')
    system('base-a', '4', {'bin/a': (b'a 4\n', 0o755)})
    system('base-b', '3', {'bin/b': (b'b 3\n', 0o755), 'bin/moves': (b'moves\n', 0o755),
                           'etc/a.conf': b'a\n', 'bin/roam': (b'roam\n', 0o755),
                           'etc/roam.conf': b'roam\n', 'bin/d': (b'd 1\n', 0o755)},
           [('config', '/etc/a.conf'), ('config', '/etc/roam.conf')])
    os.unlink(os.path.join(REPO, 'All', 'base-d-1.pkg'))
    index()
    MISSING.add('base-b-3.pkg')
    code, out = pkg('upgrade', '-y')
    check(code == 1 and 'Upgrading base-a from 3 to 4' in out and 'version 4' in
          record('base-a') and 'version 2' in record('base-b'),
          'an upgrade of the system in which one package does not arrive', out)
    check(in_root('bin/roam') and open(roam_conf).read() == 'mine\n',
          '...keeps a file the package that did not arrive was to take over', out)
    check(in_root('bin/d') and record('base-d') and 'Deinstalling base-d' not in out,
          '...and does not remove the package the server dropped', out)
    checked = pkg('check', 'base-a', 'base-b', 'base-d')
    check("pkg: the upgrade of the system is not finished, so nothing of the system has "
          "been removed.\nType `pkg upgrade' to finish it.\n" in out and
          checked[0] == 0,
          '...and says so, with every file still as its record has it', (checked, out))
    # an upgrade of a source package before that one is finished removes none of it
    system('src-a', '2.1', {'usr/src/a.c': b'a 2\n'})
    index()
    code, out = pkg('upgrade', '-y', 'src-a')
    check(code == 0 and 'version 2.1' in record('src-a') and in_root('bin/roam') and
          in_root('bin/gone') and 'base-a\tbin/roam' in open(os.path.join(DB, 'dropped')).read(),
          '...and an upgrade of a source package alone leaves all of that', out)
    MISSING.clear()
    code, out = pkg('upgrade', '-y')
    check(code == 0 and 'Upgrading base-b from 2 to 3' in out and 'Deinstalling base-d-1' in
          out and not record('base-d') and in_root('bin/d') and 'bin/d' in record('base-b'),
          'the next upgrade finishes it', out)
    check(in_root('bin/roam') and 'bin/roam' in record('base-b') and 'bin/roam' not in
          record('base-a') and open(roam_conf).read() == 'mine\n' and
          not os.path.exists(roam_conf + '.pkgnew') and 'etc/roam.conf' in record('base-b'),
          '...the files go to the package that takes them, a changed config file as it was',
          (out, record('base-a')))
    check(not in_root('bin/gone') and 'bin/gone' not in record('base-a') and
          not os.path.exists(os.path.join(DB, 'dropped')) and
          pkg('check', 'base-a', 'base-b')[0] == 0,
          '...and the file no package took is removed', (out, record('base-a')))
    # the same when everything arrives: base-a is upgraded first, and a file it gives
    # up is there all the while, and goes to base-b with the system's changes to it
    system('base-a', '5', {'bin/a': (b'a 5\n', 0o755), 'etc/back.conf': b'back\n'},
           [('config', '/etc/back.conf')])
    index()
    code, out = pkg('upgrade', '-y')
    back_conf = os.path.join(ROOT, 'etc/back.conf')
    with open(back_conf, 'w') as f:
        f.write('mine\n')
    system('base-a', '6', {'bin/a': (b'a 6\n', 0o755)})
    system('base-b', '4', {'bin/b': (b'b 4\n', 0o755), 'bin/moves': (b'moves\n', 0o755),
                           'etc/a.conf': b'a\n', 'bin/roam': (b'roam\n', 0o755),
                           'etc/roam.conf': b'roam\n', 'bin/d': (b'd 1\n', 0o755),
                           'etc/back.conf': b'back\n'},
           [('config', '/etc/a.conf'), ('config', '/etc/roam.conf'),
            ('config', '/etc/back.conf')])
    index()
    code, out = pkg('upgrade', '-y')
    check(code == 0 and out.index('Upgrading base-a from 5 to 6') <
          out.index('Upgrading base-b from 3 to 4') and open(back_conf).read() == 'mine\n'
          and not os.path.exists(back_conf + '.pkgnew') and 'etc/back.conf' in
          record('base-b') and 'etc/back.conf' not in record('base-a') and
          not os.path.exists(os.path.join(DB, 'dropped')),
          'a changed config file moves to a package upgraded later, with no .pkgnew', out)

    # An upgrade that stops once every installed base- package is up to date is not
    # finished either.  Here the system gets a new package, base-e, which does not
    # arrive the first time, and the server drops base-f.
    system('base-a', '7', {'bin/a': (b'a 7\n', 0o755)})
    system('base-f', '1', {'bin/f': (b'f 1\n', 0o755)})
    index()
    code, out = pkg('upgrade', '-y')
    check(code == 0 and record('base-f'), 'base-f installs with base-a 7', out)
    system('base-a', '8', {'bin/a': (b'a 8\n', 0o755)})
    system('base-e', '1', {'bin/e': (b'e 1\n', 0o755)})
    os.unlink(os.path.join(REPO, 'All', 'base-f-1.pkg'))
    index()
    MISSING.add('base-e-1.pkg')
    code, out = pkg('upgrade', '-y')
    check(code == 1 and 'version 8' in record('base-a') and not record('base-e') and
          record('base-f') and "Type `pkg upgrade' to finish it.\n" in out,
          'an upgrade of the system in which a new package of it does not arrive', out)
    MISSING.clear()
    code, out = pkg('upgrade', '-y')
    check(code == 0 and 'Installing base-e-1' in out and 'Deinstalling base-f-1' in out and
          record('base-e') and not record('base-f') and in_root('bin/e') and
          not in_root('bin/f'),
          '...is finished by the next upgrade, though no installed package is out of date',
          out)
    code, out = pkg('upgrade', '-y')
    check(code == 0 and 'Your packages are up to date.' in out and 'base-' not in out,
          '...after which there is nothing to do', out)
    code, out = pkg('upgrade', '-y', 'hello')
    check(code == 0 and 'base-' not in out, '...and an upgrade of a named package that '
          'is not the system\'s leaves the system alone', out)
    code, out = pkg('delete', '-yf', 'base-e')
    check(code == 0 and not record('base-e'), 'delete -f takes base-e', out)

    # The same for the source packages when none of the base- packages has an upgrade:
    # usr/src/a.c moves from src-a to src-b, and src-b 2 does not arrive the first time.
    MISSING.add('src-b-1.pkg')
    code, out = pkg('install', '-y', 'src-b')
    check(code == 1 and not record('src-b') and 'not finished' not in out,
          'a source package that fails to install, with nothing kept, is no unfinished '
          'upgrade', out)
    MISSING.clear()
    code, out = pkg('install', '-y', 'src-b')
    check(code == 0 and record('src-b'), 'src-b installs', out)
    system('src-a', '3', {'usr/src/a3.c': b'a 3\n'})
    system('src-b', '2', {'usr/src/b.c': b'b 2\n', 'usr/src/a.c': b'a 2\n'})
    index()
    MISSING.add('src-b-2.pkg')
    code, out = pkg('upgrade', '-y')
    check(code == 1 and 'version 3' in record('src-a') and 'version 1' in record('src-b')
          and in_root('usr/src/a.c') and 'nothing of the system has been removed' in out and
          pkg('check', 'src-a', 'src-b')[0] == 0,
          'an upgrade of source packages alone keeps a file the one that did not arrive '
          'was to take over', out)
    MISSING.clear()
    code, out = pkg('upgrade', '-y')
    check(code == 0 and in_root('usr/src/a.c') and 'usr/src/a.c' in record('src-b') and
          'usr/src/a.c' not in record('src-a') and
          not os.path.exists(os.path.join(DB, 'dropped')) and
          pkg('check', 'src-a', 'src-b')[0] == 0,
          '...and the next upgrade gives the file to the package that takes it',
          (out, record('src-a')))

    code, out = pkg('delete', '-yf', 'base-a', 'base-b', 'src-a', 'src-b', 'hello')
    check(code == 0 and 'Deinstalling base-a-8' in out, 'delete -f takes them', out)

    # A package can name the packages it needs.  needy needs lib-a, lib-b and extra-c,
    # on two lines, and lib-b needs deep.
    def needing(name, version, *needs):
        return os.path.join(REPO, 'All', build(
            name, version, {'needs/%s' % name: b'%s\n' % version.encode()},
            extra=[('needs', n) for n in needs]))
    needing('lib-a', '1')
    needing('deep', '1')
    needing('extra-c', '1')
    needing('lib-b', '1', 'deep')
    needy = needing('needy', '1', 'lib-a lib-b', 'extra-c')
    index()
    listed = {l.split('\t')[0]: l.rstrip('\n').split('\t')
              for l in open(os.path.join(REPO, 'index')) if '\t' in l}
    check(listed['needy'][7:] == ['lib-a lib-b extra-c'] and len(listed['lib-a']) == 7 and
          'format 3\n' in package_members(needy)[0] and 'format 1\n' in
          package_members(os.path.join(REPO, 'All', 'lib-a-1.pkg'))[0],
          'a package that needs others is format 3, and the list names what it needs',
          listed['needy'])
    code, out = pkg('install', '-y', 'needy')
    check(code == 0 and 'needy needs lib-a, so lib-a is installed too.' in out and
          'lib-b needs deep, so deep is installed too.' in out and
          'Number of packages to be installed: 5' in out and
          all(record(n) for n in ('needy', 'lib-a', 'lib-b', 'deep', 'extra-c')),
          'installing a package installs the packages it needs, and theirs', out)
    check(out.index('Installing deep-1') < out.index('Installing lib-b-1') <
          out.index('Installing needy-1') and out.index('Installing lib-a-1') <
          out.index('Installing needy-1'), '...each before the package that needs it', out)
    code, out = pkg('info', 'needy')
    code2, out2 = pkg('info', 'lib-a')
    check(code == 0 and re.search(r'Needs +: lib-a lib-b\n +: extra-c\n', out) and
          re.search(r'Needed by +: needy\n', out2) and 'Needed by' not in out,
          'info shows what a package needs, and which packages need it', (out, out2))
    code, out = pkg('delete', '-y', 'lib-a')
    check(code == 1 and "pkg: needy needs lib-a; delete needy too, or type `pkg delete -f "
          "lib-a' to remove lib-a anyway\n" in out and record('lib-a'),
          'delete refuses a package that an installed package needs', out)
    code, out = pkg('delete', '-y', 'lib-a', 'needy')
    check(code == 0 and out.index('Deinstalling needy-1') < out.index('Deinstalling lib-a-1')
          and not record('lib-a') and not record('needy'),
          '...but takes both, the one that needs the other first', out)
    code, out = pkg('install', '-y', 'needy')
    check(code == 0 and 'Number of packages to be installed: 2' in out and record('lib-a'),
          'only the needed packages that are not installed are added', out)
    code, out = pkg('delete', '-yf', 'deep')
    checked = pkg('check', 'lib-b')
    check(code == 0 and not record('deep') and checked[0] == 1 and checked[1] ==
          'lib-b-1: needs deep, which is not installed\n'
          "To install what is missing, type `pkg install deep'.\n",
          'delete -f takes a needed package, and check then says it is missing, and '
          'how to install it', (out, checked))
    needing('lib-b', '2', 'deep')
    index()
    code, out = pkg('upgrade', '-y')
    check(code == 0 and 'lib-b needs deep, so deep is installed too.' in out and
          out.index('Installing deep-1') < out.index('Upgrading lib-b from 1 to 2') and
          record('deep') and pkg('check', 'lib-b')[0] == 0,
          'an upgrade installs a needed package that is missing', out)
    orphan = needing('orphan', '1', 'nowhere')
    index()
    code, out = pkg('install', '-y', 'orphan')
    check(code == 1 and 'pkg: orphan needs nowhere, which no repository has\n' in out and
          'Installing' not in out and not record('orphan'),
          'install refuses a package that needs one no repository has', out)
    code, out = pkg('add', orphan)
    check(code == 1 and 'it needs nowhere, which is not installed' in out and
          not record('orphan'), 'add refuses a package file that needs one not installed', out)
    code, out = pkg('add', '-f', orphan)
    check(code == 0 and record('orphan'), '...and add -f installs it anyway', out)
    # packages that need each other cannot be installed, and pkg does not go round
    needing('ring-a', '1', 'ring-b')
    needing('ring-b', '1', 'ring-a')
    index()
    code, out = pkg('install', '-y', 'ring-a')
    check(code == 1 and 'ring-a needs ring-b, so ring-b is installed too.' in out and
          'it needs ring-a, which is not installed' in out and not record('ring-a') and
          not record('ring-b'), 'packages that need each other are refused', out)
    bad = os.path.join(WORK, 'src', 'badneeds')
    make_tree(bad, [('name', 'badneeds'), ('version', '1'), ('comment', 'c'),
                    ('needs', 'Not/A/Name')], {'f': b'f\n'})
    r = subprocess.run([sys.executable, os.path.join(TOOLS, 'pkg-build.py'), bad, WORK],
                       capture_output=True, text=True)
    check(r.returncode != 0 and 'needs Not/A/Name: should be names of packages' in r.stderr,
          'pkg-build refuses a needs line that does not name packages', r.stderr)
    code, out = pkg('delete', '-yf', 'needy', 'lib-a', 'lib-b', 'deep', 'extra-c', 'orphan')
    check(code == 0 and not record('needy'), 'and they delete', out)

    # A package can need a version of another, or a later one.  wants needs lib-v 1.1.
    needing('lib-v', '1')
    index()
    pkg('install', '-y', 'lib-v')
    wants = needing('wants', '1', 'lib-v>=1.1')
    index()
    text = open(os.path.join(REPO, 'index')).read()
    lines = text.splitlines()
    at = next(i for i, l in enumerate(lines) if l.startswith('wants\t'))
    check('format 4\n' in package_members(wants)[0] and
          'needs lib-v>=1.1\n' in package_members(wants)[0] and
          lines[at].split('\t')[7:] == ['lib-v'] and lines[at + 1] == '#needs lib-v>=1.1',
          'a package that needs a version is format 4, and the list says which on a line '
          'of its own', lines[at:at + 2])
    # pkg 1.0 refuses the whole list, and can't even upgrade itself, for one line that has
    # anything but names in the eighth field
    check(all(re.match(r'[a-z0-9][a-z0-9+._ -]*$', l.split('\t')[7]) for l in lines
              if l[:1] != '#' and l.count('\t') > 6),
          '...so that pkg 1.0 can read the list', text)
    spec = importlib.util.spec_from_file_location('pkg_publish',
                                                  os.path.join(TOOLS, 'pkg-publish.py'))
    publish = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(publish)
    have = {e[0]: e[5] for e in publish.entries(text.encode())[1]}
    check(have['wants'] == '\n'.join(lines[at:at + 2]) and '\n' not in have['lib-v'],
          'pkg-publish keeps that line with the package\'s', have['wants'])
    code, out = pkg('install', '-y', 'wants')
    check(code == 1 and 'pkg: wants needs lib-v 1.1 or later, which no repository has\n' in out
          and not record('wants'), 'install refuses it if no repository has the version', out)
    code, out = pkg('add', wants)
    check(code == 1 and 'it needs lib-v 1.1 or later, and 1 is installed' in out and
          not record('wants'), 'add refuses it while an older version is installed', out)
    code, out = pkg('add', '-f', wants)
    checked = pkg('check', 'wants')
    check(code == 0 and checked[0] == 1 and
          'wants-1: needs lib-v 1.1 or later, and 1 is installed\n' in checked[1] and
          "`pkg install lib-v'" in checked[1],
          '...add -f installs it, and check then says what is wrong', (out, checked))
    pkg('delete', '-y', 'wants')
    needing('lib-v', '1.2')
    index()
    code, out = pkg('install', '-y', 'wants')
    check(code == 0 and 'wants needs lib-v 1.1 or later, so lib-v is upgraded too.' in out and
          out.index('Upgrading lib-v from 1 to 1.2') < out.index('Installing wants-1') and
          pkg('check', 'wants')[0] == 0, 'install upgrades a needed package that is too old, '
          'first', out)
    needing('lib-v', '1.3')
    needing('also', '1', 'lib-v>=1.2')
    index()
    code, out = pkg('install', '-y', 'also')
    check(code == 0 and record('also') and 'version 1.2\n' in record('lib-v'),
          '...and leaves one that is new enough, though there is a newer one', out)
    code, out = pkg('info', 'also')
    code2, out2 = pkg('info', 'lib-v')
    check(re.search(r'Needs +: lib-v>=1\.2\n', out) and
          re.search(r'Needed by +: also wants\n', out2), 'info shows the version', (out, out2))
    code, out = pkg('delete', '-y', 'lib-v')
    check(code == 1 and record('lib-v'), 'delete refuses the needed package', out)
    pkg('delete', '-y', 'wants', 'also', 'lib-v')
    code, out = pkg('install', '-y', 'wants')
    check(code == 0 and 'wants needs lib-v 1.1 or later, so lib-v is installed too.' in out and
          'version 1.3\n' in record('lib-v'), 'install installs one that is missing', out)
    needing('strict', '1', 'lib-v>=2')
    index()
    code, out = pkg('install', '-y', 'strict', 'lib-v')
    check(code == 1 and 'strict needs lib-v 2 or later, which no repository has' in out,
          'install refuses a version that is too old, though it is named', out)
    # what a later pkg may write there must not cost this one the list
    with open(os.path.join(REPO, 'index')) as f:
        later = f.read().replace('#needs lib-v>=2', '#needs lib-v<>2 | other')
    publish.pkg_repo.write(REPO, publish.pkg_repo.newest(
        [e[5] for e in publish.entries(later.encode())[1]]), KEY, date + 1)
    code, out = pkg('update')
    code2, out2 = pkg('search', 'strict')
    check(code == 0 and code2 == 0 and 'strict-1' in out2,
          'a #needs line that pkg can\'t read is no reason to refuse the list', (out, out2))
    for i, need in enumerate(('lib-v>1', 'lib-v>=', 'lib-v>=1 >=2')):
        bad = os.path.join(WORK, 'src', 'badversion%d' % i)
        make_tree(bad, [('name', 'badversion'), ('version', '1'), ('comment', 'c'),
                        ('needs', need)], {'f': b'f\n'})
        r = subprocess.run([sys.executable, os.path.join(TOOLS, 'pkg-build.py'), bad, WORK],
                           capture_output=True, text=True)
        check(r.returncode != 0 and 'each alone or as NAME>=VERSION' in r.stderr,
              'pkg-build refuses needs %s' % need, r.stderr)
    # The system's packages are upgraded together, also when a package that can be left
    # out needs a later version of one: a daemon that /etc/rc has to know, say
    system('base-a', '20', {'bin/a': (b'a 20\n', 0o755)})
    system('base-b', '20', {'bin/b': (b'b 20\n', 0o755)})
    index()
    pkg('install', '-y', 'base-a')
    system('base-a', '21', {'bin/a': (b'a 21\n', 0o755)})
    system('base-b', '21', {'bin/b': (b'b 21\n', 0o755)})
    system('daemon', '1', {'bin/daemon': (b'd 1\n', 0o755)}, [('needs', 'base-a>=21')])
    index()
    code, out = pkg('install', '-y', 'daemon')
    check(code == 0 and 'daemon needs base-a 21 or later, so base-a is upgraded too.' in out and
          'version 21\n' in record('base-a') and 'version 21\n' in record('base-b') and
          out.index('Upgrading base-a from 20 to 21') < out.index('Installing daemon-1'),
          'a package that needs a later base- package upgrades the system', out)
    pkg('delete', '-yf', 'daemon', 'base-a', 'base-b', 'wants', 'lib-v')
    check(not record('daemon') and not record('base-a') and not record('wants'),
          'and all of them delete')
    for name in ('daemon-1', 'strict-1', 'base-a-20', 'base-a-21', 'base-b-20', 'base-b-21'):
        os.unlink(os.path.join(REPO, 'All', name + '.pkg'))
    index()

    # After a delete, pkg names the packages that the deleted ones needed and that no
    # installed package needs now.  top needs mid and shared, and second needs shared.
    needing('mid', '1')
    needing('shared', '1')
    needing('top', '1', 'mid shared')
    needing('second', '1', 'shared')
    index()
    code, out = pkg('install', '-y', 'top', 'second')
    check(code == 0 and all(record(n) for n in ('top', 'second', 'mid', 'shared')),
          'top and second install with what they need', out)
    code, out = pkg('delete', '-n', 'top')
    check(code == 0 and 'Nothing installed needs' not in out,
          'delete -n, which deletes nothing, names no package to remove', out)
    code, out = pkg('delete', '-y', 'top')
    check(code == 0 and out.endswith(
        "Nothing installed needs mid now.  To remove it, type `pkg delete mid'.\n"),
        'after a delete, pkg names the package nothing needs now, and not one that '
        'another package still needs', out)
    code, out = pkg('install', '-y', 'top')
    code, out = pkg('delete', '-y', 'top', 'second')
    check(code == 0 and out.endswith(
        "Nothing installed needs mid or shared now.  To remove them, type\n"
        "`pkg delete mid shared'.\n"), '...or the packages, when there are several', out)
    code, out = pkg('delete', '-y', 'mid', 'shared')
    check(code == 0 and 'Nothing installed needs' not in out and not record('mid'),
          '...and nothing when the deleted packages needed none', out)
    for f in ('mid-1', 'shared-1', 'top-1', 'second-1'):
        os.unlink(os.path.join(REPO, 'All', f + '.pkg'))

    # info of a package that is not installed says what a repository has of it
    build('absent', '1.5', {'absent/file': b'x' * 3000}, comment='Is not installed')
    index()
    code, out = pkg('update')
    code, out = pkg('info', 'absent', 'nope')
    check(code == 1 and re.fullmatch(
        r'absent-1\.5: Is not installed\n'
        r'The main repository has it \(\d+ B to download, 3 KiB installed\)\.\n'
        r"To install it, type `pkg install absent'\.\n"
        r'pkg: absent: not installed\n'
        r'pkg: nope: not installed\n', out),
        'info of a package that is not installed says what the repository has, and '
        'how to install it', out)
    code, out = pkg('info', '-e', 'absent')
    check(code == 1 and out == '', '...and info -e still says nothing', out)
    os.unlink(os.path.join(REPO, 'All', 'absent-1.5.pkg'))

    # The plan says so when an upgrade is about to replace a kernel that is not the one
    # the package installed, such as one built on the machine.
    notpkg = ('/unix is not the kernel that kern installed.\n'
              'It will be replaced, and kept as /unix.old.\n')
    build('kern', '1', {'unix': (b'kernel one\n', 0o744)}, extra=[('kernel', '/unix')])
    index()
    code, out = pkg('install', '-y', 'kern')
    build('kern', '2', {'unix': (b'kernel two\n', 0o744)}, extra=[('kernel', '/unix')])
    index()
    code, out = pkg('upgrade', '-n', 'kern')
    check(code == 0 and '\tkern: 1 -> 2' in out and 'not the kernel' not in out,
          'the plan of an upgrade says nothing of a kernel that is the package\'s', out)
    with open(unix, 'w') as f:
        f.write('my own kernel\n')
    code, out = pkg('upgrade', '-y', 'kern')
    check(code == 0 and notpkg in out and out.index(notpkg) < out.index('Upgrading kern') and
          open(unix).read() == 'kernel two\n' and
          open(unix + '.old').read() == 'my own kernel\n',
          '...and says so of a kernel that is not, before it replaces it', out)
    code, out = pkg('delete', '-y', 'kern')
    os.unlink(unix + '.old')
    for f in ('kern-1', 'kern-2'):
        os.unlink(os.path.join(REPO, 'All', f + '.pkg'))

    # The lines that say a changed config file was kept are said again at the end of
    # a run that installs several packages, where they have not scrolled away.
    def kept(name):
        return ('Kept /etc/%s.conf, which has been changed; the new one is '
                '/etc/%s.conf.pkgnew\n' % (name, name))
    for name in ('keep-a', 'keep-b'):
        build(name, '1', {'etc/%s.conf' % name: b'one\n'},
              extra=[('config', '/etc/%s.conf' % name)])
    index()
    code, out = pkg('install', '-y', 'keep-a', 'keep-b')
    for name in ('keep-a', 'keep-b'):
        with open(os.path.join(ROOT, 'etc/%s.conf' % name), 'w') as f:
            f.write('mine\n')
        build(name, '2', {'etc/%s.conf' % name: b'two\n'},
              extra=[('config', '/etc/%s.conf' % name)])
    index()
    code, out = pkg('upgrade', '-y', 'keep-a', 'keep-b')
    check(code == 0 and out.count(kept('keep-a')) == 2 and out.count(kept('keep-b')) == 2
          and out.endswith('\n' + kept('keep-a') + kept('keep-b')),
          'an upgrade of several packages says again at its end which changed config '
          'files it kept', out)
    build('keep-a', '3', {'etc/keep-a.conf': b'three\n'},
          extra=[('config', '/etc/keep-a.conf')])
    index()
    code, out = pkg('upgrade', '-y', 'keep-a')
    check(code == 0 and out.count(kept('keep-a')) == 1,
          '...and an upgrade of one package says it once', out)
    code, out = pkg('delete', '-y', 'keep-a', 'keep-b')
    for f in ('keep-a-1', 'keep-a-2', 'keep-a-3', 'keep-b-1', 'keep-b-2'):
        os.unlink(os.path.join(REPO, 'All', f + '.pkg'))
    for name in ('keep-a', 'keep-b'):
        for f in ('etc/%s.conf' % name, 'etc/%s.conf.pkgnew' % name):
            if os.path.exists(os.path.join(ROOT, f)):
                os.unlink(os.path.join(ROOT, f))
    index()

    # Stopping pkg part of the way through an install.  The package has a file for a
    # directory that is there (etc), which pkg writes under a temporary name, and files
    # for a directory the install makes (stopdir), which pkg writes straight to their
    # places.  Its last file is in zuser.
    noise = random.Random(1)
    stop = os.path.join(REPO, 'All', build('stop', '1.0', {
        'etc/stop.one': noise.randbytes(50000), 'stopdir/two': noise.randbytes(50000),
        'stopdir/zlast': noise.randbytes(400000), 'zuser/file': b'the package\'s\n'}))
    two = os.path.join(ROOT, 'stopdir/two')
    part_way = lambda: (os.path.exists(os.path.join(ROOT, 'stopdir/zlast')) and
                        os.path.getsize(two) == 50000)
    left = lambda: [f for f in files_under(ROOT) if '.pkg-' in f or 'stop' in f or
                    f.startswith('zuser') or f.endswith(('/lock', '/installing'))]
    r = stopped_add(stop, signal.SIGINT, part_way)
    check(r[0] and r[1] == -signal.SIGINT and not left() and 'interrupted' in r[2],
          'pkg interrupted during an install undoes it, and leaves nothing', (r, left()))
    # Killed, as by a reset, pkg can undo nothing.  The next pkg says so, and installing
    # the package again replaces what the killed one left, but not a file that was there
    # before it.
    os.mkdir(os.path.join(ROOT, 'zuser'))
    with open(os.path.join(ROOT, 'zuser/file'), 'w') as f:
        f.write('the user\'s\n')
    time.sleep(1.1)         # the file's time is before the install's, in whole seconds
    r = stopped_add(stop, signal.SIGKILL, part_way)
    check(r[0] and any('.pkg-' in f for f in left()) and os.path.exists(two) and
          not record('stop'), 'pkg killed during an install leaves files', (r, left()))
    os.makedirs(os.path.join(DB, 'download'), exist_ok=True)
    with open(os.path.join(DB, 'download', 'old-1.pkg.part'), 'w') as f:
        f.write('part of a download\n')
    code, out = pkg('add', stop)
    check(code == 1 and 'pkg: an install of stop-1.0 was stopped part of the way, and may '
          'have left files.\nInstalling stop again removes them.\n' in out,
          'the next pkg says an install was stopped', out)
    check('/zuser/file already exists, and is not from a package' in out and
          open(os.path.join(ROOT, 'zuser/file')).read() == 'the user\'s\n',
          '...and still refuses a file that was there before', out)
    check(not temporaries(), '...and removes the download and temporaries left',
          temporaries())
    os.unlink(os.path.join(ROOT, 'zuser/file'))
    code, out = pkg('add', stop)
    check(code == 0 and 'Installing stop-1.0' in out and 'stopped' not in out and
          'stopdir/zlast' in record('stop') and os.path.getsize(os.path.join(
              ROOT, 'stopdir/zlast')) == 400000 and pkg('check', 'stop')[0] == 0 and
          not temporaries() and not os.path.exists(os.path.join(DB, 'stopped')),
          'installing the package again replaces what the killed pkg left', out)
    check('\nd\tstopdir' in record('stop'),
          '...and the package has the directory the killed pkg made', record('stop'))
    # At the question, pkg has nothing to undo, and an interrupt ends it at once.
    p = subprocess.Popen([PKG, '-r', ROOT, 'delete', 'stop'], stdin=subprocess.PIPE,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         preexec_fn=default_sigint)
    asked = b''
    while not asked.endswith(b'[y/N]: '):
        c = os.read(p.stdout.fileno(), 1)
        if not c:
            break
        asked += c
    p.send_signal(signal.SIGINT)
    try:
        p.communicate(timeout=20)
    except subprocess.TimeoutExpired:   # the signal did not end it
        p.kill()
        p.communicate()
    check(asked.endswith(b'[y/N]: ') and p.returncode == -signal.SIGINT and record('stop')
          and not os.path.exists(os.path.join(DB, 'lock')),
          'an interrupt at the question ends pkg, and removes its lock', (asked, left()))
    code, out = pkg('delete', '-y', 'stop')
    check(code == 0 and not record('stop') and not in_root('stopdir'),
          'and it deletes, with the directory the killed pkg made', (out, left()))
    shutil.rmtree(os.path.join(ROOT, 'stopdir'), ignore_errors=True)
    shutil.rmtree(os.path.join(ROOT, 'zuser'), ignore_errors=True)

    publishing(base)

    check(not temporaries(), 'no temporaries left', temporaries())
    server.shutdown()
    print('host.py: %d passed, %d failed' % (passed, failed))
    if not failed:
        shutil.rmtree(WORK)
    else:
        print('host.py: left %s' % WORK)
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
