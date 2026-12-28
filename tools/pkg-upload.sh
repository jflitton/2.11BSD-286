#!/bin/sh
# Put a signed package list and its packages on a server whose files are in an S3 bucket.
#
#     sh tools/pkg-upload.sh [-l] SITE s3://BUCKET[/DIR] http://SERVER[/DIR]/ [PATH...]
#
# SITE is a directory tools/pkg-repo.py has listed and signed (docs/release.md). Its files go
# into the bucket (under DIR, if given), and each is fetched back from the server's URL to check
# it: the URL pkg uses, wherever it serves the bucket from over plain HTTP.
#
# With PATHs, as pkg-publish.py gives them, only those packages of the list are put up, and the
# list's others are taken to be on the server already: the signed list SITE's was made from
# names them. Each PATH must be in SITE and in the list. Without PATHs, every package the list
# names is looked for in the bucket, and those that aren't there are put up. With -l, only the
# list is put up: pkg-publish.py gives -l when the new list only drops lines from the old.
#
# A package never changes once it's up (a new build needs a new version, so a new name;
# pkg-upload.sh refuses to put a different file where one is), so packages go up to be cached
# for a year. index and index.sig go up with no-cache, so a cache in front of the bucket asks it
# for them every time: pkg reads them as a pair, and two files cached separately could be from
# different publishes.
#
# The order makes sure a pkg never reads a list naming a package it can't fetch: the packages,
# each fetched back through the server and compared, then index.sig and index. Only in the moment
# between those two can a pkg get a list and signatures that don't match; that pkg says the
# list isn't signed, and works when run again. Nothing is deleted: a pkg that read an older list
# still fetches what it names.
#
# Packages are read and put up eight at a time: each takes the AWS CLI a second or two, most of
# it spent starting.
#
# Needs the AWS CLI, signed in as someone who may read, list and write the bucket.

set -e
LONG="public, max-age=31536000, immutable"
die() { echo "pkg-upload: $*" >&2; exit 1; }
LISTONLY=
[ "$1" = -l ] && { LISTONLY=1; shift; }
[ $# -ge 3 ] || { echo "usage: pkg-upload.sh [-l] SITE s3://BUCKET[/DIR] http://SERVER[/DIR]/ [PATH...]" >&2; exit 2; }
SITE=${1%/} DEST=${2%/} URL=${3%/}/
shift 3
[ -z "$LISTONLY" ] || [ $# -eq 0 ] || die "-l puts up only the list: no PATHs"
case $DEST in s3://?*) ;; *) die "$2: not s3://BUCKET[/DIR]" ;; esac
case $URL in http://?*) ;; *) die "$3: not an http:// URL (pkg can't use HTTPS)" ;; esac
DEST=${DEST#s3://} BUCKET=${DEST%%/*} PREFIX=
[ "$DEST" = "$BUCKET" ] || PREFIX=${DEST#*/}/
export AWS_PAGER=
[ -f "$SITE/index" ] || die "$SITE/index isn't there: list the packages with tools/pkg-repo.py index"
[ -s "$SITE/index.sig" ] || die "$SITE/index isn't signed: give tools/pkg-repo.py index the key"
case $(head -1 "$SITE/index") in
"pkg-index 1"|"pkg-index 2") ;;
*) die "$SITE/index isn't a package list" ;;
esac
PATHS=$(tail -n +3 "$SITE/index" | grep -v '^#' | cut -f6) || true
if [ -n "$LISTONLY" ]; then
    CHECK=
elif [ $# -gt 0 ]; then
    for p; do
        echo "$PATHS" | grep -qxF "$p" || die "$p isn't in $SITE/index"
    done
    CHECK="$*"
else
    CHECK=$PATHS
fi
for p in $CHECK; do
    case $p in
        *[!A-Za-z0-9._~+/-]*) die "$p: pkg asks for a path as it is, so it can't need %-escaping" ;;
    esac
    [ -f "$SITE/$p" ] || die "$SITE/$p is in the list but isn't there"
done

# each COMMAND PATH...: run the shell command COMMAND for each PATH, as $1, eight at a time.
# Fails if any of them did.
each() {
    c=$1
    shift
    [ $# -eq 0 ] || printf '%s\n' "$@" | xargs -n 1 -P 8 sh -c "$c" pkg-upload
}
export BUCKET PREFIX SITE URL LONG

# An expired sign-in or a failed connection says nothing about what's in the bucket, so it
# must stop the script here, and not make every package look new.
NEW= OLD=
if [ -n "$CHECK" ]; then
    HAVE=$(aws s3api list-objects-v2 --bucket "$BUCKET" --prefix "$PREFIX" \
        --query 'Contents[].[Key]' --output text) || die "can't tell what is in s3://$DEST"
    for p in $CHECK; do
        if echo "$HAVE" | grep -qxF "$PREFIX$p"; then OLD="$OLD $p"; else NEW="$NEW $p"; fi
    done
fi
each 'aws s3 cp "s3://$BUCKET/$PREFIX$1" - --only-show-errors | cmp -s - "$SITE/$1" || {
        echo "pkg-upload: $PREFIX$1 is in the bucket already, and different" >&2; exit 1; }' $OLD ||
    die "a new build needs a new version"
each 'aws s3 cp "$SITE/$1" "s3://$BUCKET/$PREFIX$1" --only-show-errors \
        --cache-control "$LONG" --content-type application/octet-stream' $NEW ||
    die "not every package went up; the list is left as it was"
# (a new path: no cache has it, so this reads what went up)
each 'curl -sf "$URL$1" | cmp -s - "$SITE/$1" || {
        echo "pkg-upload: $URL$1 does not come back as sent" >&2; exit 1; }' $NEW ||
    die "the list is left as it was"
for f in index.sig index; do
    aws s3 cp "$SITE/$f" "s3://$BUCKET/$PREFIX$f" --only-show-errors \
        --cache-control no-cache --content-type text/plain
done
for f in index index.sig; do
    curl -sf "$URL$f" | cmp -s - "$SITE/$f" || die "$URL$f doesn't come back as sent"
done
set -- $PATHS
echo "pkg-upload: $URL lists $# package(s), $(echo $NEW | wc -w | tr -d ' ') new"
