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
if [ -n "${CIRCLE_TAG:-}" ] && [ "$CIRCLE_TAG" != "v$version" ]; then
    echo "tag $CIRCLE_TAG does not match the version $version in app/package.blood" >&2
    exit 1
fi
echo "$version"
