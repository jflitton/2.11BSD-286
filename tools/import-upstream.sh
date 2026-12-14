#!/bin/sh
# Rebuild the import commits of the `upstream` branch from the install tape.
#
# usage: tools/import-upstream.sh [BRANCH]      (default: upstream-check)
#
# Needs reference/upstream/PL500/PL500.tap.bz2 (tools/fetch-reference.py
# PL500).  Splits the tape under reference/upstream/PL500/tape and commits
# to BRANCH, which must not exist yet, without touching the working tree.
# There are three commits: first the source trees, then, on top of them,
# the parts of /usr that have no source in the tree, then troff's fonts.
# The three commits have the same trees as the first three commits of
# `upstream`; compare with
#     git diff --stat upstream-check~2 <first upstream commit>
#     git diff --stat upstream-check~1 <second upstream commit>
#     git diff --stat upstream-check <third upstream commit>
# See docs/upstream.md.
set -e
top=$(cd "$(dirname "$0")/.." && pwd)
branch=${1:-upstream-check}
pl=$top/reference/upstream/PL500
tape=$pl/tape

if [ ! -f "$tape/file8" ]; then
    bunzip2 -kc "$pl/PL500.tap.bz2" > "$pl/PL500.tap"
    python3 -I "$top/tools/untap.py" "$pl/PL500.tap" "$tape"
    rm "$pl/PL500.tap"
fi

msg=$(mktemp)
trap 'rm -f "$msg"' EXIT

cd "$top"
import() {
    python3 -I tools/tar2git.py --branch "$branch" --message-file "$msg" \
        --name "$(git config user.name)" --email "$(git config user.email)" \
        --symlink sys=usr/src/sys "$@" \
        usr/src="$tape/file7" \
        usr/src="$tape/file8" \
        usr/include="$tape/file6:include" |
        git -c core.ignorecase=false fast-import --quiet
}

echo "Import 2.11BSD patch level 500, unchanged" > "$msg"
import

# The parts of /usr (tape file 6) that have no source in the tree.  The
# PDP-11's programs and libraries are left out, and so is what is made
# from usr/src: the manual's formatted pages, the games' files,
# /usr/share.  From /usr/dict, spell's hashed lists, which spellin
# makes, are left out, and so is spellhist, a link to /dev/null.  So
# are refer's indexes, Ind.*, which its indxbib (or runinv) makes from
# the references next to them.  From /usr/adm, only cron's scripts are
# taken, not the logs.
usr() {
    import --parent "refs/heads/$branch^0" \
        --exclude usr/dict/hlista --exclude usr/dict/hlistb \
        --exclude usr/dict/hstop --exclude usr/dict/spellhist \
        --exclude usr/dict/papers/Ind.ia --exclude usr/dict/papers/Ind.ib \
        --exclude usr/dict/papers/Ind.ic --exclude usr/doc/run/Ind.ia \
        --exclude usr/doc/run/Ind.ib --exclude usr/doc/run/Ind.ic \
        --exclude usr/ingres/bin --exclude usr/ingres/lib \
        usr/dict="$tape/file6:dict" \
        usr/doc="$tape/file6:doc" \
        usr/ingres="$tape/file6:ingres" \
        usr/pub="$tape/file6:pub" \
        usr/adm/daily="$tape/file6:adm/daily" \
        usr/adm/weekly="$tape/file6:adm/weekly" \
        usr/adm/monthly="$tape/file6:adm/monthly" "$@"
}
echo "Import from 2.11BSD's /usr what has no source in usr/src" > "$msg"
usr

# troff's fonts, /usr/share/font: the width tables of the C/A/T
# typesetter's fonts.  usr/src/share/font has the same files and
# installs them, so main does not keep this copy.
echo "Import troff's fonts from 2.11BSD's /usr/share/font" > "$msg"
usr usr/share/font="$tape/file6:share/font"
git log --oneline -3 "$branch"
