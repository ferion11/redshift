#!/usr/bin/env bash
# Check that an AppImage of redshift starts and exits cleanly, and that it uses
# the redshift program that it contains. Needs a display and a D-Bus session:
#
#   xvfb-run -a dbus-run-session -- smoke-test.sh FILE.AppImage
#
# The dummy method is used so the screen is not adjusted.
set -euo pipefail

appimage=$(realpath "$1")
dir=$(mktemp -d)
gtk_pid=
cleanup() {
	if [ -n "$gtk_pid" ]; then kill -KILL "$gtk_pid" 2>/dev/null || true; fi
	rm -rf "$dir"
}
trap cleanup EXIT

cd "$dir"
"$appimage" --appimage-extract >/dev/null
root=$dir/squashfs-root

"$root/usr/bin/redshift" -V
"$root/usr/bin/redshift" -m list

"$root/AppRun" -m dummy -l 12:-34 &
gtk_pid=$!

# Wait for redshift to be started by redshift-gtk.
child=
for _ in $(seq 100); do
	child=$(pgrep -P "$gtk_pid" -x redshift || true)
	if [ -n "$child" ]; then break; fi
	sleep 0.2
done
if [ -z "$child" ]; then
	echo "error: redshift-gtk did not start redshift" >&2
	exit 1
fi

program=$(readlink "/proc/$child/exe")
echo "Running: $program"
if [ "$program" != "$root/usr/bin/redshift" ]; then
	echo "error: not the redshift program of the AppImage" >&2
	exit 1
fi

# It must still be running after the interface was created.
sleep 3
kill -TERM "$gtk_pid"
status=0
wait "$gtk_pid" || status=$?
gtk_pid=
if [ "$status" -ne 0 ]; then
	echo "error: redshift-gtk exited with status $status" >&2
	exit 1
fi
echo "OK"
