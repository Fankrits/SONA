#!/usr/bin/env bash
# Prints the app's version, the `version` in app/package.blood. On a tag build it also checks
# that the tag is v<version>, so a release can never carry the wrong number.
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
version=$(sed -n 's/^ *version: *"\([0-9][^"]*\)".*/\1/p' "$root/app/package.blood" | head -n 1)
if [ -z "$version" ]; then
    echo "no version in app/package.blood" >&2
    exit 1
fi
if [ "${GITHUB_REF_TYPE:-}" = tag ] && [ "$GITHUB_REF_NAME" != "v$version" ]; then
    echo "tag $GITHUB_REF_NAME does not match the version $version in app/package.blood" >&2
    exit 1
fi
echo "$version"
