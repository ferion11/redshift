#!/bin/sh
# Print the section of a version in NEWS.md. Fails if there is none. Wrapped
# lines are joined because GitHub shows every line break of release notes.
#
#   notes.sh VERSION
set -eu

version=${1:?usage: notes.sh VERSION}
repo=$(cd "$(dirname "$0")/../.." && pwd)

notes=$(awk -v heading="v$version (" '
	function flush() { if (item != "") print item; item = "" }
	index($0, heading) == 1 { inside = 1; next }
	inside && /^(v[0-9]|Unreleased)/ { exit }
	!inside || /^-+$/ || /^$/ { next }
	/^ / { sub(/^ +/, ""); item = item " " $0; next }
	{ flush(); item = $0 }
	END { flush() }
' "$repo/NEWS.md")
if [ -z "$notes" ]; then
	echo "error: no section for v$version in NEWS.md" >&2
	exit 1
fi
printf '%s\n' "$notes"
