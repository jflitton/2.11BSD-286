#!/usr/bin/env python3
"""The system's own files as packages, which pkg installs, upgrades and
checks as it does any other (docs/pkg-internals.md, "The system's packages").

  pkg-base.py packages [--src] [--all] PROTO VERSION OUTDIR [PREVIOUS]
  pkg-base.py records PACKAGES DIR
  pkg-base.py previous DIR [VERSION]

PROTO is a root's proto, as tools/build/proto.py writes it
(obj/nbuild/root.proto): each file's type, path, mode, owner and group,
and where its contents are.  packages cuts PROTO into the packages
that PACKAGES below lists, by RULES, and writes each to OUTDIR as
NAME-VERSION.pkg.  Each package is a part of the system, such as
base-mail or games: the base- ones are the system itself, which pkg
upgrades together, and the others can be left out.  NEEDS says which
of the others a package needs: pkg installs those with it.  Left out of every
package are the devices, which MAKEDEV makes; pkg's
own records, in /var/db/pkg, and pkg's own package, which is a package
of its own (tools/pkg-self.py); and /lost+found, the file system's.  A
file with several names is in the package of the name it has in PROTO
first.  CONFIG says which files are the system's to change: pkg leaves
them as they are once they have been changed (docs/pkg-internals.md).

With --src, PROTO is the sources' proto, as tools/srcmk.py writes it,
whose paths are under /usr/src, and the packages are SRC_PACKAGES: each
package's sources, as src- and its name (src-mail for base-mail, src-games
for games), by SRC_RULES.  pkg install base installs the system without
the sources, and without the packages that can be left out.

With PREVIOUS, a directory of these packages made before (the ones on the
server), a package whose files are the same as in its newest version in
PREVIOUS is copied from PREVIOUS, keeping that version, and only the other
packages are VERSION.  The same means the same paths, kinds, modes,
owners, groups, links and contents, and the same +PKG but for its version:
not the same times, which differ from build to build.  In a package made
again, a file that is the same as in the version before keeps that
version's time, and a file that is not has the time now.  So make, on the
system, finds a source file that a patch changed newer than what it built
from the one before.

With --all, every package is VERSION, whether its files changed or not
(docs/release.md, "Giving every package the release's version").  The
files' times are as above.  A package that is VERSION in PREVIOUS already
and has the same files is copied from there, so that a release can be made
again after its packages were published.

previous fetches into DIR the newest version of each of these packages
on pkg's own server, main, checked against the server's list, which
must be signed by a key pkg has built in
(usr/src/local/pkg/defaults.h), and of pkg's own package.  With VERSION,
packages of that VERSION in the server's testing directory come before the
server's own: an earlier run made them for the same release, and a package
that has been in testing can't be replaced.  That DIR is PREVIOUS for a release or a fix (docs/release.md).

records writes into DIR the record pkg keeps of each package in the
directory PACKAGES, as pkg would if it had installed the package from
the main server (tools/pkg-self.py does the same for pkg): an image that
has these in /var/db/pkg/installed has the packages installed, and pkg
upgrade brings them up to date.  The records list no directories, as
pkg-self.py's do not: pkg removes only directories it made.
"""
import fnmatch
import functools
import gzip
import hashlib
import importlib.util
import os
import re
import shutil
import sys
import tarfile
import time
import zlib

TOOLS = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(TOOLS)


def load(name, file):
    spec = importlib.util.spec_from_file_location(name, os.path.join(TOOLS, file))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


pkg_build = load('pkg_build', 'pkg-build.py')
pkg_self = load('pkg_self', 'pkg-self.py')
pkg_publish = load('pkg_publish', 'pkg-publish.py')
debcmp = pkg_publish.pkg_repo.debcmp

# The packages, by what they are.  The base- ones are the system: pkg
# upgrades them together and won't delete one without -f.  The others are
# made by the same build, but are each installed and deleted by
# themselves, and nothing in base- needs them (docs/pkg-internals.md).
PACKAGES = [
    ('base-kernel', 'The kernel, the programs that load it, and memtest'),
    ('base-runtime', 'init, sh, login, mount, ls and the rest of the core commands, '
     'and /etc'),
    ('base-ufs', 'File systems, disks and tapes: fsck, newfs, disklabel, dump, '
     'restor and quotas'),
    ('base-csh', 'The C shells: csh and tcsh'),
    ('base-vi', 'The editor vi, with ex'),
    ('base-zoneinfo', 'The time zones, with zic and zdump'),
    ('base-net', 'The network: ifconfig, route, dhclient, ping, netstat, inetd, finger, '
     'talk, nslookup'),
    ('base-telnet', 'telnet, and its server'),
    ('base-ftp', 'ftp and tftp, and their servers'),
    ('base-mail', 'sendmail, Mail and the rest of the mail system'),
    ('base-cron', 'cron, which runs commands at set times, crontab and at'),
    ('base-syslog', 'syslogd, the system\'s log'),
    ('base-man', 'The manual, and man'),
    ('base-utilities', 'sort, find, more, make, tip, top, window and the rest of the '
     'commands'),
    ('base-gzip', 'gzip and gunzip, with which pkg unpacks packages'),
    ('base-sudo', 'sudo, which runs a command as root or as another user'),
    ('cc', 'The C compiler, as, ld, adb, lex, yacc, lint, and the manual\'s sections 2 '
     'and 3'),
    ('include', 'The headers, in /usr/include'),
    ('clibs', 'The libraries, for each memory model'),
    ('text', 'nroff, troff, tbl, eqn and their macros'),
    ('dict', 'The list of words /usr/dict/words, and look, which searches it'),
    ('rcmds', 'rlogin, rsh, rcp, rdist, rwho and ruptime, and their servers'),
    ('lp', 'The printer spooler: lpr, lpd, lpq, lprm and lpc'),
    ('acct', 'Accounting: accton, sa, ac and lastcomm'),
    ('tn3270', 'tn3270, which logs in to IBM mainframes, and mset'),
    ('vmstape', 'ansitape, vmsprep and vmsbackup, for ANSI and VMS tapes'),
    ('games', 'The games'),
    ('fortune', 'fortune, and its sayings'),
    ('learn', 'learn, and its lessons on the shell, the editors, eqn and C'),
    ('fortran', 'Fortran 77: f77, ratfor, efl, struct and their libraries'),
    ('pascal', 'Pascal: pi, px, pix and pxp'),
    ('plot', 'plot and its filters and libraries for each device, graph and spline'),
    ('named', 'named, the name server'),
    ('ntp', 'ntpd, which sets the clock from other machines'),
    ('nfs', 'mount_nfs, which mounts directories of NFS servers'),
    ('uucp', 'UUCP: uucp, uux, uucico and the rest'),
    ('writing', 'spell, style, diction, and refer with its bibliographies'),
    ('jove', 'jove, an editor like Emacs'),
    ('kermit', 'kermit, file transfer over a serial line'),
    ('news', 'rn, the news reader, and NNTP'),
    ('rcs', 'RCS, the revision control system'),
    ('less', 'less, the pager'),
    ('ve', 've, a screen editor in the manner of vim'),
    ('mtools', 'mtools, for DOS diskettes'),
    ('zmodem', 'rb and sb, XMODEM and YMODEM file transfer, and crc'),
    ('afio', 'afio, an archiver'),
    ('cxref', 'cxref, a C cross-reference'),
    ('qterm', 'qterm, which asks a terminal its type'),
    ('ddd', 'ddd, a double-speed dd'),
    ('bench', 'bench, the system\'s benchmarks'),
    ('welcome', 'welcome, a banner for logging in'),
    ('wget', 'wget, which fetches files over HTTP and FTP'),
    ('tinyirc', 'tinyirc, an IRC client'),
    ('uweb', 'uweb, a web server'),
    ('unfsd', 'unfsd, an NFS server'),
]


# What pkg says when one of the packages is first installed: how to start
# what it holds, since nothing in a package starts by being installed, or
# for learn, which packages some of its lessons want
MESSAGES = {
    'rcmds': [
        'To let other machines use rlogin, rsh and rcp to this one, remove the # from',
        'the login and shell lines in /etc/inetd.conf.  To start rwhod when the system',
        'starts, set rwhod=YES in /etc/rc.conf.'],
    'lp': ['To start lpd when the system starts, set lpd=YES in /etc/rc.conf.'],
    'acct': [
        'To start accounting when the system starts, set accounting=YES in',
        '/etc/rc.conf.'],
    'named': [
        'To start named when the system starts, write /etc/named.boot (named(8)) and',
        'set named=YES in /etc/rc.conf.'],
    'ntp': [
        'To start ntpd when the system starts, name the machines to take the time from',
        'in /etc/ntp.conf and set ntpd=YES in /etc/rc.conf.'],
    'uweb': [
        'To start uweb when the system starts, add the line uweb=YES to /etc/rc.conf.',
        'Its pages are in /var/www/docs.'],
    'unfsd': [
        'To start unfsd when the system starts, name the directories to share in',
        '/etc/exports (man exports) and add the line unfsd=YES to /etc/rc.conf.'],
    'learn': [
        'The lessons on C need the C compiler: pkg install cc.  The lessons on eqn and',
        'macros need nroff: pkg install text.'],
}

# The packages a package needs, which pkg installs with it and won't delete
# while it is installed.  A base- package needs none.  The base- packages are
# always all there, so one is named here only with the version that a package
# has to have.  Only the lessons of learn named in its message need more, so
# learn has no line here.
NEEDS = {
    'cc': ['include', 'clibs'],         # cc reads the headers, ld the libraries
    'fortran': ['cc'],                  # f77 runs cc, c1, c2, as and ld
    'writing': ['text'],                # refer is for nroff, and reads its eign
    'games': ['dict'],                  # hangman, boggle and words read the words
    'uweb': ['base-runtime>=1.1p3'],    # its /etc/rc runs /usr/local/etc/rc.d
    'unfsd': ['base-runtime>=1.1p3'],
    'nfs': ['base-kernel>=1.3p1', 'base-runtime>=1.3p1'],   # /dev/nfs, and mount
    'src-nfs': ['src-runtime'],         # mount's mntopts.h
    # The C library's system calls are made from the kernel's table of
    # them, sys/sys/init_sysent.c (docs/building-on-the-286.md).
    'src-clibs': ['src-kernel'],
}


def needs(name):
    """the names of the packages that the package NAME needs"""
    return [n.partition('>=')[0] for n in NEEDS.get(name, [])]


def base(name):
    return name.startswith('base-')


def files(d, *names):
    return [d + '/' + n for n in names]


# Which package each path of the root is in: the first rule with a pattern
# of fnmatch's for it, a pattern taking what is under a directory too.  The
# manual's pages are placed after the rest (MAN_RULES).  Every path of the
# root but those left out must be in a package: cut() names any path
# that is not.
RULES = [
    ('base-kernel', ['unix', 'boot', 'memtest', 'mdec']),
    ('base-csh', ['bin/csh', 'bin/tcsh', 'etc/csh.cshrc', 'etc/tcsh6.00strgs']),
    # but not cpp, which calendar runs, strip, which install -s runs, or make
    # and m4: they are base-utilities'
    ('cc', files('bin', 'adb', 'ar', 'as', 'cc', 'ld', 'nm', 'size') +
     files('lib', 'c0', 'c1', 'c2', 'c2l') +
     files('usr/bin', 'cb', 'lex', 'lint', 'lorder', 'mkdep', 'mkerrlst', 'prof',
           'ranlib', 'yacc') +
     files('usr/ucb', 'ctags', 'error', 'gcore', 'indent', 'mkstr', 'strings',
           'unifdef', 'xstr') +
     ['usr/libdata', 'usr/share/adb', 'usr/share/misc/yaccpar']),
    ('include', ['usr/include']),
    ('base-mail', files('bin', 'mail', 'rmail') +
     files('etc', 'aliases*', 'Mail.rc', 'sendmail.*') +
     files('usr/ucb', 'biff', 'fmt', 'from', 'Mail', 'msgs', 'sendbug', 'vacation') +
     files('usr/libexec', 'bugfiler', 'comsat', 'popper', 'unixtomh') +
     files('usr/share/misc', 'bugformat', 'sendmail.*', 'Mail.*') +
     ['usr/bin/mailq', 'usr/bin/newaliases', 'usr/sbin/sendmail', 'usr/msgs',
      'usr/spool/mqueue', 'usr/spool/secretmail',
      'var/log/sendmail.st']),
    ('base-net', ['bin/ping'] +
     files('sbin', 'dhclient', 'ifconfig', 'netsetup', 'route', 'routed', 'slattach',
           'testnet') +
     files('etc', 'hosts.allow', 'hosts.deny', 'inetd.conf*') +
     files('usr/bin', 'nslookup', 'nsquery', 'nstest') +
     files('usr/ucb', 'f', 'finger', 'netstat', 'safe_finger', 'talk', 'tcpdchk',
           'tcpdmatch', 'try-from', 'whois') +
     files('usr/sbin', 'arp', 'idecrypt', 'identconn', 'inetd', 'itest', 'nc', 'ntp',
           'timed', 'timedc', 'traceroute', 'trpt', 'trsp') +
     files('usr/libexec', 'fingerd', 'identd', 'ntalkd', 'tcpd') +
     ['usr/share/misc/nslookup.help']),
    ('rcmds', ['bin/rcp'] +
     files('usr/ucb', 'rdist', 'rlogin', 'rsh', 'ruptime', 'rwho') +
     files('usr/libexec', 'rexecd', 'rlogind', 'rshd') +
     ['usr/sbin/rwhod', 'usr/spool/rwho']),
    ('base-ufs', ['bin/disklabel', 'bin/mt'] +
     files('sbin', 'badsect', 'clri', 'dcheck', 'dump', 'dumpdir', 'fdisk', 'fsck',
           'icheck', 'mkfs', 'ncheck', 'newfs', 'partition', 'quotacheck', 'rdump',
           'restor') +
     files('usr/ucb', 'quota', 'tcopy') +
     files('usr/sbin', 'edquota', 'flformat', 'quot', 'quotaoff', 'quotaon',
           'repquota', 'rmt')),
    ('acct', ['etc/acctd.cf', 'usr/ucb/lastcomm', 'usr/libexec/acctd'] +
     files('usr/sbin', 'ac', 'accton', 'sa')),
    ('base-cron', ['etc/crontab', 'usr/sbin/cron'] +
     files('usr/bin', 'at', 'atq', 'atrm', 'crontab') +
     ['usr/libexec/atrun', 'usr/spool/at']),
    ('base-ftp', ['etc/ftpusers', 'usr/ucb/ftp', 'usr/ucb/tftp', 'usr/libexec/ftpd',
                  'usr/libexec/tftpd']),
    ('lp', ['etc/printcap'] + files('usr/bin', 'lpq', 'lpr', 'lprm') +
     files('usr/sbin', 'lpc', 'lpd', 'lptest', 'pac') + ['usr/libexec/lpr',
                                                         'usr/spool/lpd']),
    ('base-syslog', ['etc/syslog.conf', 'usr/sbin/syslogd']),
    ('base-telnet', ['usr/ucb/telnet', 'usr/libexec/telnetd']),
    ('tn3270', ['usr/ucb/mset', 'usr/ucb/tn3270', 'usr/share/misc/map3270']),
    ('base-vi', ['usr/bin/ex', 'usr/sbin/expreserve', 'usr/sbin/exrecover',
                 'usr/share/misc/exstrings', 'usr/preserve']),
    ('base-zoneinfo', ['usr/sbin/zdump', 'usr/sbin/zic', 'usr/share/zoneinfo']),
    ('base-man', ['usr/ucb/apropos', 'usr/ucb/man', 'usr/sbin/makewhatis', 'usr/man',
                  'usr/new/man', 'usr/local/man']),
    ('base-runtime', ['usr/ucb/reset', 'usr/ucb/tset', 'usr/local/adduser'] +
     files('usr/libexec', 'diffh', 'getty', 'makekey') +
     files('usr/sbin', 'chown', 'chroot', 'dev_mkdb', 'update', 'vipw') +
     ['usr/share/misc/termcap', 'usr/share/tabset']),
    ('fortran', files('usr/bin', 'efl', 'f77', 'ratfor', 'struct') +
     files('usr/lib', 'libF77.a', 'libI66.a', 'libI77.a', 'libU77.a') +
     ['usr/libexec/f77pass1', 'usr/libexec/struct', 'usr/share/efl',
      'usr/share/misc/f77_strings']),
    ('pascal', files('usr/ucb', 'pi', 'pix', 'px', 'pxp') +
     ['usr/libexec/gather', 'usr/share/pascal']),
    # but not libplot.a, which prof is linked with
    ('plot', files('usr/bin', '*plot', 'graph', 'plottoa', 'spline', 't300', 't300s',
                   't4013', 't450', 'tek', 'tk') +
     [f for d in ('usr/lib', 'usr/lib/m', 'usr/lib/l') for f in files(
         d, 'lib300.a', 'lib300s.a', 'lib4013.a', 'lib4014.a', 'lib450.a', 'libf77plot.a',
         'libplot?*.a', 'libvt0.a')]),
    ('named', ['usr/sbin/named']),
    ('ntp', ['etc/ntp.conf', 'usr/sbin/ntpd', 'usr/sbin/ntpdc']),
    ('nfs', ['sbin/mount_nfs']),
    ('uucp', ['etc/uucp'] + files('usr/bin', 'ruusend', 'uucp', 'uulog', 'uuname',
                                  'uupoll', 'uuq', 'uusnap', 'uux') +
     files('usr/sbin', 'uucico', 'uuclean') + files('usr/libexec', 'uucpd', 'uuxqt') +
     ['usr/spool/uucp/*', 'usr/spool/uucppublic']),
    ('writing', files('usr/bin', 'addbib', 'diction', 'explain', 'indxbib', 'lookbib',
                      'refer', 'roffbib', 'sortbib', 'spell', 'spellin', 'spellout',
                      'style') +
     files('usr/libexec', 'diction', 'refer', 'spell') +
     files('usr/dict', 'hlist*', 'hstop', 'papers') +
     files('usr/share/misc', 'dict.d', 'explain.d')),
    # but not col, colcrt, deroff or ul, which are base-utilities'
    ('text', files('usr/bin', 'checkeq', 'eqn', 'neqn', 'nroff', 'ptx', 'tbl', 'tc',
                   'troff') +
     files('usr/ucb', 'checknr', 'soelim', 'vgrind') +
     files('usr/share', 'font', 'fontinfo', 'me', 'ms', 'term', 'tmac') +
     files('usr/share/misc', 'eign', 'vgrindefs', 'vlpmacs') +
     ['usr/libexec/vfontedpr', 'usr/pub']),
    # what writing has not taken of /usr/dict
    ('dict', ['usr/bin/look', 'usr/dict']),
    ('learn', ['usr/bin/learn', 'usr/share/learn', 'var/log/learn']),
    ('fortune', ['usr/games/fortune', 'usr/games/lib/fortunes.dat']),
    ('games', ['usr/games']),
    ('jove', ['usr/new/jove', 'usr/new/teachjove', 'usr/new/lib/jove']),
    ('kermit', ['usr/new/kermit', 'usr/new/lib/kermit*']),
    ('news', files('usr/new', 'newsetup', 'newsgroups', 'Pnews', 'rn', 'Rnmail', 'rrn') +
     files('usr/new/lib', 'news', 'nntpd', 'rn')),
    ('rcs', files('usr/new', 'ci', 'co', 'ident', 'merge', 'rcs', 'rcsdiff', 'rcsmerge',
                  'rlog', 'sccstorcs')),
    ('vmstape', files('usr/new', 'ansitape', 'vmsbackup', 'vmsprep')),
    # tip locks a serial line with a file in /usr/spool/uucp, as uucp does
    ('base-utilities', ['usr/new/la', 'etc/phones', 'etc/remote', 'usr/spool/uucp',
                        'var/db/find.codes', 'bin/make', 'bin/strip', 'lib/cpp']),
] + [(name, ['usr/local/' + name, 'usr/local/lib/' + name + '*']) for name in (
    'afio', 'bench', 'cxref', 'ddd', 'less', 'qterm', 'tinyirc', 've',
    'welcome')] + [
    ('base-gzip', ['usr/local/gzip', 'usr/local/gunzip']),
    ('mtools', files('usr/local', 'mattrib', 'mcd', 'mcopy', 'mdel', 'mdir', 'mformat',
                     'mkmanifest', 'mlabel', 'mmd', 'mrd', 'mread', 'mren', 'mtype',
                     'mwrite')),
    ('zmodem', ['usr/local/crc', 'usr/local/rb', 'usr/local/sb']),
    ('wget', ['usr/local/wget', 'usr/local/lib/wget', 'etc/wgetrc']),
    ('uweb', ['usr/local/uweb', 'usr/local/etc/rc.d/uweb.sh', 'var/www']),
    ('unfsd', ['usr/local/unfsd', 'usr/local/portmap',
               'usr/local/etc/rc.d/unfsd.sh', 'usr/local/lib/unfsd']),
    ('base-sudo', files('usr/local', 'sudo', 'sudoedit', 'visudo') +
     ['etc/sudoers', 'etc/sudoers.d']),
    # what the directories hold otherwise
    ('clibs', ['lib', 'usr/lib']),
    ('base-utilities', ['usr/bin', 'usr/ucb', 'usr/sbin', 'usr/libexec',
                        'usr/share/misc/lib.b', 'usr/share/misc/more.help',
                        'usr/share/misc/units']),
    ('base-runtime', ['bin', 'sbin', 'etc', 'dev', 'tmp', 'mnt', 'home', 'root',
                      '.profile', 'sys', 'var', 'usr/adm', 'usr/spool', 'usr/tmp',
                      'usr/src', 'usr/skel']),
]

# A manual page goes in the package of the program it is named after,
# unless one of these rules places it; a page named after no program goes
# in base-man, or, for /usr/new's and /usr/local's pages, where these
# rules say.
MAN = re.compile(r'usr/(new/|local/)?man/cat(\w+)/(.+)\.0$')
PROGRAM = re.compile(r'(bin|sbin|usr/(bin|ucb|sbin|libexec|games|new|local))/[^/]+$')
MAN_RULES = [
    ('cc', ['usr/man/cat2', 'usr/man/cat3']),
    ('fortran', ['usr/man/cat3f']),
]
MAN_AFTER = [
    ('games', ['usr/man/cat6']),
    ('rcs', files('usr/new/man', 'cat1/rcsintro.0', 'cat5/rcsfile.0')),
    ('news', files('usr/new/man', 'cat1/getactive.0', 'cat1/nntpxmit.0', 'cat8')),
    ('mtools', ['usr/local/man/cat1/mtools.0']),
    ('lp', ['usr/man/cat5/printcap.0']),
    ('tn3270', ['usr/man/cat5/map3270.0']),
    ('base-sudo', ['usr/local/man/cat5/sudoers.0']),
    ('unfsd', ['usr/local/man/cat5/exports.0']),
    ('base-man', ['usr/man']),
]

# The sources, under /usr/src: each package's in src- and its name, as the
# rules for the root.  pkg's are src-pkg.  include has none: the headers
# are kept in /usr/include itself, or in the kernel's sources.  The words of
# dict have none either, so src-dict is look's alone.
SRC_PACKAGES = [('src-' + name.replace('base-', ''), 'The sources of ' + name)
                for name, comment in PACKAGES if name != 'include'] + \
    [('src-pkg', 'The sources of pkg')]
SRC_RULES = [(pkg, ['usr/src/' + p for p in patterns]) for pkg, patterns in [
    ('src-cc', files('bin', 'adb', 'ar', 'as', 'ld', 'nm', 'cc.c', 'size.c') +
     files('lib', 'c2', 'ccom', 'Makefile') +
     files('ucb', 'ctags.c', 'error', 'gcore.c', 'indent', 'mkstr', 'strings.c',
           'strcompact.c', 'symcompact.c', 'symdump.c', 'symorder.c', 'unifdef.c',
           'xstr.c') +
     files('usr.bin', 'cb.c', 'lex', 'lint.sh', 'lorder.sh', 'mkdep.sh',
           'mkerrlst', 'prof', 'ranlib', 'yacc') + ['share/adb']),
    ('src-dict', ['usr.bin/look.c']),
    ('src-csh', ['bin/csh', 'bin/tcsh']),
    ('src-mail', files('bin', 'mail.c', 'rmail.c') +
     files('ucb', 'biff.c', 'from.c', 'Mail', 'msgs', 'sendbug', 'vacation.c') +
     files('libexec', 'comsat', 'popper') + ['usr.sbin/sendmail', 'share/misc/Mail.*']),
    ('src-net', ['bin/ping'] + files('sbin', 'dhclient', 'ifconfig', 'netsetup', 'route',
                                     'routed', 'slattach', 'testnet') +
     files('ucb', 'finger', 'netstat', 'talk', 'whois.c') +
     files('libexec', 'fingerd', 'identd', 'talkd', 'tcpd') +
     files('usr.sbin', 'arp', 'inetd', 'mkhosts', 'nc', 'named/tools', 'timed',
           'traceroute', 'trpt', 'trsp')),
    ('src-rcmds', ['bin/rcp.c'] +
     files('ucb', 'rdist', 'rlogin', 'rsh.c', 'ruptime.c', 'rwho.c') +
     files('libexec', 'rexecd', 'rlogind', 'rshd') + ['usr.sbin/rwhod']),
    ('src-ufs', files('bin', 'disklabel', 'mt.c') +
     files('sbin', 'badsect', 'clri', 'dcheck', 'dump', 'fdisk', 'fsck', 'icheck',
           'mkfs', 'ncheck', 'newfs', 'partition', 'quotacheck', 'restor') +
     files('ucb', 'quota.c', 'tcopy.c') +
     files('usr.sbin', 'edquota', 'flformat', 'quot', 'quotaon', 'repquota', 'rmt')),
    ('src-acct', ['libexec/acctd', 'ucb/lastcomm.c'] +
     files('usr.sbin', 'ac', 'accton', 'sa')),
    ('src-cron', ['usr.sbin/cron', 'usr.bin/at']),
    ('src-ftp', ['libexec/ftpd', 'libexec/tftpd', 'ucb/ftp', 'ucb/tftp']),
    ('src-lp', ['usr.sbin/lpr']),
    ('src-syslog', ['usr.sbin/syslogd']),
    ('src-telnet', ['libexec/telnetd', 'ucb/telnet.c']),
    ('src-tn3270', ['ucb/tn3270']),
    ('src-vmstape', ['new/ansi', 'new/vmsbackup']),
    ('src-vi', ['ucb/ex']),
    ('src-zoneinfo', ['share/zoneinfo']),
    ('src-man', ['man', 'ucb/man', 'usr.sbin/makewhatis']),
    ('src-runtime', ['local/adduser', 'ucb/tset'] +
     files('libexec', 'getty', 'makekey') +
     files('usr.sbin', 'chown', 'chroot', 'dev_mkdb', 'update', 'vipw') +
     ['share/termcap']),
    ('src-fortran', files('usr.bin', 'efl', 'f77', 'ratfor', 'struct') +
     files('usr.lib', 'libF77', 'libI77', 'libU77')),
    ('src-pascal', ['ucb/pascal']),
    ('src-plot', ['usr.bin/graph', 'usr.bin/plot', 'usr.bin/spline.c', 'usr.bin/tk.c']),
    ('src-named', ['usr.sbin/named']),
    ('src-ntp', ['usr.sbin/ntp']),
    ('src-nfs', ['sbin/mount_nfs']),
    ('src-uucp', ['usr.bin/uucp']),
    ('src-writing', ['usr.bin/diction', 'usr.bin/refer', 'usr.bin/spell']),
    ('src-text', files('usr.bin', 'checkeq.c', 'eqn', 'neqn', 'ptx.c', 'roff', 'tbl',
                       'tc.c') +
     files('ucb', 'checknr.c', 'soelim.c', 'vgrind') +
     files('share', 'font', 'fontinfo', 'me', 'ms', 'tmac') +
     files('share/misc', 'eign', 'vlpmacs')),
    ('src-learn', ['usr.bin/learn', 'share/learn']),
    ('src-fortune', ['games/fortune']),
    ('src-games', ['games']),
    ('src-jove', ['new/jove']),
    ('src-kermit', ['new/kermit*']),
    ('src-news', ['new/nntp', 'new/rn']),
    ('src-rcs', ['new/rcs']),
    ('src-pkg', ['local/pkg']),
] + [('src-' + name, ['local/' + name]) for name in (
    'afio', 'bench', 'cxref', 'ddd', 'gzip', 'less', 'mtools', 'qterm', 'sudo',
    'tinyirc', 'unfsd', 'uweb', 've', 'welcome', 'wget', 'zmodem')] + [
    # crt is the C library's, but the kernel and the boot programs are built
    # from its long arithmetic too, and src-kernel must build alone.
    ('src-kernel', ['sys', 'lib/libc/i286/crt']),
    ('src-clibs', ['lib/libc', 'usr.lib']),
    ('src-utilities', ['ucb', 'usr.bin', 'usr.sbin', 'libexec', 'new', 'bin/make',
                       'bin/strip.c', 'lib/cpp', 'share/misc/lib.b', 'share/misc/units']),
    ('src-runtime', ['Makefile', 'GNUmakefile', 'bin', 'sbin', 'etc', 'share', 'local']),
]]

# Left out of every package
LEFT_OUT = ['lost+found', 'var/db/pkg'] + [f for f in pkg_self.FILES]

# The files that are the system's to change: its settings, logs and
# scores.  In /etc, every file but a program.
CONFIG = ['etc', '.profile', 'root', 'var', 'usr/adm', 'usr/spool', 'usr/msgs',
          'usr/preserve', 'usr/man/whatis', 'usr/new/man/whatis',
          'usr/local/man/whatis'] + ['usr/games/lib/' + f for f in (
              'battlestar.log', 'cfscores', 'robots_roll', 'rogue.scores', 'saillog',
              'snakerawscores', 'atc/ATC_scores', 'hackdir/perm', 'hackdir/record',
              'phantasia/characs', 'phantasia/enemy', 'phantasia/gold',
              'phantasia/lastdead', 'phantasia/mess', 'phantasia/motd', 'phantasia/void')]

MAGIC = b'\x86\x02'     # a program (docs/executable-format.md)


def die(msg):
    sys.exit('pkg-base: %s' % msg)


def under(path, patterns):
    return any(fnmatch.fnmatchcase(path, p) or path.startswith(p + '/') for p in patterns)


def names(path, field):
    """number -> name, from master.passwd or group"""
    out = {}
    for line in open(path):
        w = line.split(':')
        if len(w) > field and w[field].isdigit():
            out.setdefault(int(w[field]), w[0])
    return out


def read_proto(proto, prefix=''):
    """PROTO's entries, as Members, in its order, each path under prefix"""
    users = names(os.path.join(TOP, 'usr', 'src', 'etc', 'master.passwd'), 2)
    groups = names(os.path.join(TOP, 'usr', 'src', 'etc', 'group'), 2)
    out = []
    for n, line in enumerate(open(proto), 1):
        w = line.split()
        if not w:
            continue
        if len(w) < 3 or w[0] not in 'fdlhbc' or not w[1].startswith('/'):
            die('%s line %d isn\'t understood' % (proto, n))
        kind, rel = w[0], prefix + w[1].lstrip('/')
        if kind in 'bc':
            continue
        if kind in 'lh':
            target = prefix + w[2].lstrip('/') if kind == 'h' else w[2]
            out.append(pkg_build.Member(rel, kind, 0o777 if kind == 'l' else 0,
                                        target=target))
            continue
        mode, _, owner = w[2].partition(':')
        uid, _, gid = owner.partition('.') if owner else ('0', '', '0')
        m = pkg_build.Member(rel, kind, int(mode, 8), int(uid), int(gid),
                             uname=users.get(int(uid), uid), gname=groups.get(int(gid), gid))
        if kind == 'f':
            if len(w) < 4:
                die('%s line %d has no file' % (proto, n))
            m.src = w[3]
            m.mtime = int(os.path.getmtime(m.src))
        out.append(m)
    return out


def is_config(m):
    if m.kind != 'f' or not under(m.rel, CONFIG):
        return False
    if m.rel.startswith('etc/'):
        with open(m.src, 'rb') as f:
            return f.read(2) != MAGIC
    return True


def rule(path, rules):
    return next((name for name, patterns in rules if under(path, patterns)), None)


def cut(members, src=False):
    """{package name: its members}, every package's, the root's or with src the
    sources'"""
    names = [n for n, c in (SRC_PACKAGES if src else PACKAGES)]
    rules = SRC_RULES if src else RULES
    home = {}           # each path's package
    program = {}        # the package of each program, by its name
    pages, links, stray = [], [], []
    for m in members:
        if under(m.rel, LEFT_OUT):
            continue
        if m.kind == 'h':
            links.append(m)
        elif not src and MAN.match(m.rel):
            pages.append(m)
        else:
            name = rule(m.rel, rules)
            if name is None:
                stray.append(m.rel)
                continue
            home[m.rel] = name
            if PROGRAM.match(m.rel):
                program.setdefault(m.rel.rsplit('/', 1)[1], name)
    for m in links:
        if m.target in home and PROGRAM.match(m.rel):
            program.setdefault(m.rel.rsplit('/', 1)[1], home[m.target])
    for m in pages:
        name = rule(m.rel, MAN_RULES) or program.get(MAN.match(m.rel).group(3)) or \
            rule(m.rel, MAN_AFTER)
        if name is None:
            stray.append(m.rel)
            continue
        home[m.rel] = name
    out = {name: [] for name in names}
    for m in members:
        if under(m.rel, LEFT_OUT) or m.rel in stray:
            continue
        if m.kind == 'h':
            if m.target not in home:
                die('/%s: a link to /%s, which is left out' % (m.rel, m.target))
            home[m.rel] = home[m.target]
        out[home[m.rel]].append(m)
    for name in out:
        out[name] = with_parents(out[name], members)
    # a directory in no package is still there if it's above what one has
    have = {m.rel for ms in out.values() for m in ms}
    stray = [p for p in stray if p not in have]
    if stray:
        die('in no package: ' + ', '.join('/' + p for p in stray))
    return out


def with_parents(members, every):
    """members, each with the directories above it that the root has, in
    order: a package makes the directories it needs as the root has them"""
    dirs = {m.rel: m for m in every if m.kind == 'd'}
    have = {m.rel for m in members}
    out = []
    for m in sorted(members, key=lambda m: m.rel.split('/')):
        parts = m.rel.split('/')
        for i in range(1, len(parts)):
            d = '/'.join(parts[:i])
            if d not in have:
                if d not in dirs:
                    die('/%s: the root has no directory /%s' % (m.rel, d))
                out.append(dirs[d])
                have.add(d)
        out.append(m)
    # a link after its file, whatever their names
    files = [m for m in out if m.kind != 'h']
    return files + [m for m in out if m.kind == 'h']


def meta_lines(name, comment, version, members):
    lines = [('name', name), ('version', version), ('comment', comment),
             ('origin', 'system/' + name)]
    if name in NEEDS:
        lines.append(('needs', ' '.join(NEEDS[name])))
    lines += [('message', line) for line in MESSAGES.get(name, [])]
    lines += [('config', '/' + m.rel) for m in members if is_config(m)]
    if name == 'base-kernel':
        lines.append(('kernel', '/unix'))
    return lines


def contents(path):
    """What a package holds, but for times and its version: to compare two"""
    out = []
    with gzip.open(path) as z, tarfile.open(fileobj=z, mode='r|') as tar:
        for m in tar:
            data = tar.extractfile(m).read() if m.isfile() else b''
            if m.name == '+PKG':
                data = re.sub(rb'(?m)^version .*\n', b'', data)
            out.append((m.name, m.type, m.mode, m.uid, m.gid, m.linkname,
                        hashlib.sha256(data).hexdigest()))
    return out


def newest(previous, name):
    """The newest NAME-VERSION.pkg in previous, or None"""
    found = []
    for f in os.listdir(previous) if previous else []:
        if f.startswith(name + '-') and f.endswith('.pkg') and \
                re.fullmatch(re.escape(name) + r'-[^-]+\.pkg', f):
            found.append(f)
    if not found:
        return None
    found.sort(key=functools.cmp_to_key(lambda a, b: debcmp(a[len(name) + 1:-4],
                                                  b[len(name) + 1:-4])))
    return os.path.join(previous, found[-1])


def sha(path):
    with open(path, 'rb') as f:
        return hashlib.sha256(f.read()).hexdigest()


def times(path):
    """{member: (its contents' hash, its time)} of the package at path"""
    out = {}
    with gzip.open(path) as z, tarfile.open(fileobj=z, mode='r|') as tar:
        for m in tar:
            if m.isfile() and m.name != '+PKG':
                out[m.name] = (hashlib.sha256(tar.extractfile(m).read()).hexdigest(),
                               m.mtime)
    return out


def packages(proto, version, outdir, previous=None, src=False, all=False):
    os.makedirs(outdir, exist_ok=True)
    if src:
        every = [pkg_build.Member('usr', 'd', 0o755), pkg_build.Member('usr/src', 'd', 0o755)]
        every += read_proto(proto, 'usr/src/')
    else:
        every = read_proto(proto)
    cuts = cut(every, src)
    made = []
    now = int(time.time())
    for name, comment in SRC_PACKAGES if src else PACKAGES:
        members = cuts[name]
        old = newest(previous, name)
        if old:
            was = times(old)
            for m in members:
                if m.kind == 'f':
                    h, t = was.get(m.rel, (None, None))
                    m.mtime = t if h == sha(m.src) else now
        path = pkg_build.write(meta_lines(name, comment, version, members), [], members,
                               outdir)
        kept = old and os.path.join(outdir, os.path.basename(old))
        if old and (not all or kept == path) and contents(old) == contents(path):
            os.unlink(path)
            path = kept
            shutil.copyfile(old, path)
        made.append(path)
    return made


def previous(outdir, testing=None):
    url = pkg_self.server()
    keys = [bytes.fromhex(k) for k in re.findall(
        r'"([0-9a-f]{64})"', open(os.path.join(pkg_self.SRC, 'defaults.h')).read())]
    ours = {n for n, c in PACKAGES + SRC_PACKAGES} | {'pkg'}
    best = {name: (url, e) for name, e in pkg_publish.List(url, keys).newest().items()
            if name in ours}
    if testing:
        tried = pkg_publish.List(url + pkg_publish.TESTING, keys, missing=True)
        best.update({name: (tried.url, e) for name, e in tried.newest().items()
                     if e[1] == (pkg_self.version() if name == 'pkg' else testing) and
                     name in ours})
    shutil.rmtree(outdir, ignore_errors=True)
    os.makedirs(outdir)
    for name, (where, e) in sorted(best.items()):
        with open(os.path.join(outdir, os.path.basename(e[4])), 'wb') as f:
            f.write(pkg_publish.fetch_package(where, e))
    return sorted(best)


def records(pkgdir, outdir):
    os.makedirs(outdir, exist_ok=True)
    when = int(time.time())
    for f in sorted(os.listdir(pkgdir)):
        if not f.endswith('.pkg'):
            continue
        text, name = '', None
        with gzip.open(os.path.join(pkgdir, f)) as z, \
                tarfile.open(fileobj=z, mode='r|') as tar:
            for m in tar:
                data = tar.extractfile(m).read() if m.isfile() else None
                if m.name == '+PKG':
                    name = re.search(r'(?m)^name (.*)$', data.decode('ascii')).group(1)
                    text = data.decode('ascii') + 'installed %d\nfrom %sAll/%s\n' \
                        'server main\n' % (when, pkg_self.server(), f)
                elif m.isfile():
                    text += 'f\t%s\t%o\t%d\t%d\t%d\t%08x\n' % (
                        m.name, m.mode & 0o7777, m.uid, m.gid, len(data), zlib.crc32(data))
                elif m.issym() or m.islnk():
                    text += '%s\t%s\t%s\n' % ('l' if m.issym() else 'h', m.name, m.linkname)
        with open(os.path.join(outdir, name), 'w') as out:
            out.write(text)


def main():
    a = sys.argv[1:]
    flags = {}
    while a[:1] == ['packages'] and a[1:2] in (['--src'], ['--all']):
        flags[a.pop(1)[2:]] = True
    if a[:1] == ['packages'] and len(a) in (4, 5):
        for path in packages(*a[1:], **flags):
            print(path)
    elif a[:1] == ['records'] and len(a) == 3:
        records(a[1], a[2])
    elif a[:1] == ['previous'] and len(a) in (2, 3):
        print('%d packages' % len(previous(*a[1:])))
    else:
        sys.exit('usage: ' + __doc__.strip().split('\n\n')[1].strip())


if __name__ == '__main__':
    main()
