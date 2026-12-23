#!/bin/sh
# Print the version X.Y or X.Y.Z of a release tag vX.Y or vX.Y.Z. Fails if the
# tag does not match the version in configure.ac.
#
#   version.sh TAG
set -eu

tag=${1:?usage: version.sh TAG}
repo=$(cd "$(dirname "$0")/../.." && pwd)

if ! printf '%s\n' "$tag" | grep -Eqx 'v[0-9]+\.[0-9]+(\.[0-9]+)?'; then
	echo "error: tag $tag is not vX.Y or vX.Y.Z" >&2
	exit 1
fi
version=${tag#v}
configured=$(sed -n 's/^AC_INIT(\[redshift\], \[\([^]]*\)\].*/\1/p' "$repo/configure.ac")
if [ "$version" != "$configured" ]; then
	echo "error: tag $tag does not match version $configured in configure.ac" >&2
	exit 1
fi
printf '%s\n' "$version"
