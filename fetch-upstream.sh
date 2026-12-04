#!/bin/sh
# Slate OS is built on Project Cascadia (GPL-2.0), the Linux port for Apple's
# A5 that it boots through.  This repository holds Slate OS's own files and
# the Cascadia files it changed; everything else of Cascadia is fetched here,
# at the commit named in UPSTREAM, into the places the build expects.
#
#   ./fetch-upstream.sh        fetch, and add every file this repository lacks
#
# No file tracked by this repository is overwritten.  The files added are
# listed in .git/info/exclude, so `git status` stays clean.  Run it again
# after UPSTREAM changes.
set -eu
cd "$(dirname "$0")"
[ -d .git ] || { echo "fetch-upstream: run it in a git clone of Slate OS" >&2; exit 1; }
URL="${CASCADIA_URL:-$(sed -n 's/^url=//p' UPSTREAM)}"
PIN="$(sed -n 's/^commit=//p' UPSTREAM)"
[ -n "$URL" ] && [ -n "$PIN" ] || { echo "fetch-upstream: UPSTREAM names no url or commit" >&2; exit 1; }

T="$(mktemp -d)"
trap 'rm -rf "${T:?}"' EXIT
echo "==> Project Cascadia $PIN"
echo "    from $URL"
git init -q "$T/src"
if ! git -C "$T/src" fetch -q --depth 1 "$URL" "$PIN" 2>/dev/null; then
    echo "    (no fetch by commit there: fetching its branches instead)"
    git -C "$T/src" fetch -q "$URL" '+refs/heads/*:refs/remotes/up/*'
fi
git -C "$T/src" cat-file -e "$PIN^{commit}" 2>/dev/null ||
    { echo "fetch-upstream: commit $PIN is not in $URL any more -- see README.md, 'Getting the source'" >&2; exit 1; }

mkdir "$T/tree"
git -C "$T/src" archive --format=tar "$PIN" | tar -x -C "$T/tree"
(cd "$T/tree" && find . \( -type f -o -type l \) | sed 's#^\./##' | LC_ALL=C sort) > "$T/upstream"
git ls-files | LC_ALL=C sort > "$T/ours"
LC_ALL=C comm -23 "$T/upstream" "$T/ours" > "$T/add"

n=0
while IFS= read -r f; do
    mkdir -p "$(dirname "$f")"
    cp -P -p "$T/tree/$f" "$f"
    n=$((n + 1))
done < "$T/add"

# keep them out of git's sight
EX=.git/info/exclude
mkdir -p .git/info
touch "$EX"
sed '/^# >>> Project Cascadia (fetch-upstream.sh)$/,/^# <<< Project Cascadia$/d' "$EX" > "$T/exclude"
{
    cat "$T/exclude"
    echo "# >>> Project Cascadia (fetch-upstream.sh)"
    sed -e 's/[][*?!# \\]/\\&/g' -e 's#^#/#' "$T/add"
    echo "# <<< Project Cascadia"
} > "$EX"

echo "==> $n files of Project Cascadia added; $(wc -l < "$T/ours") files are this repository's own"
# a .gitignore of Cascadia's own can un-ignore one of its files again
git status --porcelain -uall | sed -n 's/^?? //p' | LC_ALL=C sort > "$T/seen"
LC_ALL=C comm -12 "$T/seen" "$T/add" > "$T/shown"
if [ -s "$T/shown" ]; then
    echo "    still shown by git status (Cascadia's, not to be added here):"
    sed 's/^/      /' "$T/shown"
fi
echo "    next: BUILD_INSTRUCTIONS.md"
