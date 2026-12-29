#!/usr/bin/env bash
# Publishes the packages in DIR as the GitHub release of the tag being built, with checksums and
# the release notes, then the update feed from FEED, if it is there. Needs gh, and GH_TOKEN with
# write access to the repository's contents.
#   packaging/ci/publish.sh DIR [FEED]
set -euo pipefail

dir=${1:?usage: publish.sh DIR [FEED]}
feed=${2:-}
root=$(cd "$(dirname "$0")/../.." && pwd)
tag=${CIRCLE_TAG:?publish.sh only runs on a tag build}
: "${GH_TOKEN:?add GH_TOKEN to the CircleCI context blood-island-release}"
version=$(bash "$root/packaging/ci/version.sh")

notes=$(mktemp)
trap 'rm -f "$notes"' EXIT
sed "s/@VERSION@/$version/g" "$root/packaging/release-notes.md" >"$notes"
(cd "$dir" && sha256sum -- * >SHA256SUMS.txt)

# The release may exist already (a rerun, or one started on the GitHub website): complete it.
if gh release view "$tag" >/dev/null 2>&1; then
    gh release upload "$tag" "$dir"/* --clobber
    gh release edit "$tag" --notes-file "$notes" --prerelease --draft=false
else
    gh release create "$tag" "$dir"/* --title "Blood Island $version" --notes-file "$notes" \
        --prerelease --verify-tag
fi

# Installed apps read the feed at one address, so it has a release of its own.
if [ -n "$feed" ] && [ -f "$feed/appcast.xml" ]; then
    gh release view updates >/dev/null 2>&1 ||
        gh release create updates --title "Update feed" \
            --notes "The feed installed apps read to find updates." --prerelease --latest=false
    gh release upload updates "$feed/appcast.xml" --clobber
fi
