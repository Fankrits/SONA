#!/usr/bin/env bash
# Releases a new version from main: writes the number into both version files, commits, tags
# v<version> and pushes. The tag makes CircleCI publish it.
#   bash packaging/ci/release.sh 0.2.3
set -euo pipefail

new=${1:-}
[[ $new =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "usage: release.sh <major.minor.patch>" >&2; exit 2; }
cd "$(dirname "$0")/../.."

[ "$(git branch --show-current)" = main ] || { echo "switch to main first" >&2; exit 1; }
[ -z "$(git status --porcelain)" ] || { echo "commit or stash your changes first" >&2; exit 1; }
git pull --ff-only --tags
old=$(bash packaging/ci/version.sh)
if [ "$new" = "$old" ] || [ "$(printf '%s\n%s\n' "$old" "$new" | sort -V | tail -n 1)" != "$new" ]; then
    echo "$new is not newer than $old" >&2
    exit 1
fi
if git rev-parse -q --verify "refs/tags/v$new" >/dev/null; then
    echo "the tag v$new already exists" >&2
    exit 1
fi

# -i.bak works with both the BSD sed of macOS and GNU sed
sed -i.bak "s/^\( *version: *\"\)$old\"/\1$new\"/" app/package.blood
sed -i.bak "s/^\(pub const VERSION: str = \"\)$old\"/\1$new\"/" app/version.blood
rm app/package.blood.bak app/version.blood.bak
CIRCLE_TAG="v$new" bash packaging/ci/version.sh >/dev/null

git commit -q -m "chore: release $new" app/package.blood app/version.blood
git tag "v$new"
git push --atomic origin main "v$new"
