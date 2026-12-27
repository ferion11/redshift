#!/usr/bin/env bash
# Build redshift and redshift-gtk from the current commit and package them as
# an x86_64 AppImage. Used by .github/workflows/appimage-build.yml and can be
# run locally in the same way. Requires a Debian or Ubuntu system with the
# dependencies listed in the workflow.
#
# Nothing is written to the source tree. The AppImage is placed in
# $REDSHIFT_OUT/dist (default: /tmp/redshift-appimage/dist).
#
# Environment:
#   REDSHIFT_OUT        Directory for all output
#   REDSHIFT_VERSION    Version in the file name (default: git-g<commit>)
#   UPDATE_INFORMATION  AppImage update information. If set, a .zsync file is
#                       created as well.
set -euo pipefail

repo=$(cd "$(dirname "$0")/../.." && pwd)
out=${REDSHIFT_OUT:-/tmp/redshift-appimage}
version=${REDSHIFT_VERSION:-git-g$(git -C "$repo" rev-parse --short=7 HEAD)}
tools=$out/tools
src=$out/src
appdir=$out/AppDir
dist=$out/dist

# Pinned versions of the tools. The checksums must be updated with the URLs.
linuxdeploy_url=https://github.com/linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage
linuxdeploy_sha=c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d
gtk_plugin_url=https://raw.githubusercontent.com/linuxdeploy/linuxdeploy-plugin-gtk/87d45fbe85bfcb31d885c4c66baba34b26443997/linuxdeploy-plugin-gtk.sh
gtk_plugin_sha=2e5ca25dd35816e963f37f4e98479c928eea841dc75aed1314cb6cccee136207

# Download a tool unless it is already there: fetch URL SHA256
fetch() {
	local file
	file=$tools/$(basename "$1")
	if ! echo "$2  $file" | sha256sum --check --status 2>/dev/null; then
		curl -fsSL --retry 3 -o "$file" "$1"
		echo "$2  $file" | sha256sum --check --quiet
	fi
	chmod +x "$file"
}

mkdir -p "$tools"
fetch "$linuxdeploy_url" "$linuxdeploy_sha"
fetch "$gtk_plugin_url" "$gtk_plugin_sha"

# Build a clean copy of the commit.
rm -rf "$src" "$appdir" "$dist"
mkdir -p "$src" "$dist"
git -C "$repo" archive HEAD | tar -x -C "$src"
cd "$src"
./bootstrap
./configure --prefix=/usr --enable-drm --enable-randr --enable-vidmode \
	--enable-wayland \
	--enable-geoclue2 --enable-gui --enable-appindicator \
	--with-systemduserunitdir=no
make -j"$(nproc)"
make install-strip DESTDIR="$appdir"

# Bundle GTK and the other libraries.
export APPIMAGE_EXTRACT_AND_RUN=1	# FUSE is not needed
export DEPLOY_GTK_VERSION=3
export PATH="$tools:$PATH"
cd "$dist"
linuxdeploy-x86_64.AppImage --appdir "$appdir" --plugin gtk \
	--desktop-file "$appdir/usr/share/applications/redshift-gtk.desktop" \
	--icon-file "$appdir/usr/share/icons/hicolor/scalable/apps/redshift.svg"

# Only used by language bindings.
rm -rf "$appdir/usr/lib/girepository-1.0"

export LDAI_OUTPUT=redshift-$version-x86_64.AppImage
export LDAI_NO_APPSTREAM=1
if [ -n "${UPDATE_INFORMATION:-}" ]; then
	export LDAI_UPDATE_INFORMATION=$UPDATE_INFORMATION
fi
linuxdeploy-x86_64.AppImage --appdir "$appdir" --output appimage

ls -l "$dist"
