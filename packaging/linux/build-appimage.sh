#!/usr/bin/env bash
# Builds the OpenA4 AppImage (ADR 0018) from a configured and built release build folder:
#   packaging/linux/build-appimage.sh [build-dir] [out-dir]   (default: local/build/linux-gcc-release local/package/linux)
# 1. cmake --install into <out>/AppDir/usr (programs, licences, notices; never game data)
# 2. the version from "openA4 --version" (the CMake project version), desktop entry, icon, AppRun
# 3. appimagetool with a pinned type-2 runtime -> <out>/OpenA4-<version>-x86_64.AppImage
# The tools are downloaded once into local/tools/appimage and checked against pinned SHA-256 hashes. Nothing is
# published (docs/building.md "Release packages"). VERBOSE=1 prints the steps.
set -euo pipefail
[[ -n "${VERBOSE:-}" ]] && set -x

repo="$(cd "$(dirname "$0")/../.." && pwd)"
build="${1:-$repo/local/build/linux-gcc-release}"
out="${2:-$repo/local/package/linux}"
# Tools are shared with the main working tree (git worktrees), like build.sh does it
if [[ -n "${OPENA4_LOCAL_DIR:-}" ]]; then
    local_dir="$OPENA4_LOCAL_DIR"
elif common="$(git -C "$repo" rev-parse --path-format=absolute --git-common-dir 2>/dev/null)"; then
    local_dir="$(dirname "$common")/local"
else
    local_dir="$repo/local"
fi
tools="$local_dir/tools/appimage"

# Pinned tool versions (update both URL and hash together)
appimagetool_url="https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage"
appimagetool_sha256="ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0"
runtime_url="https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64"
runtime_sha256="2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d"

die() { echo "build-appimage: $*" >&2; exit 1; }

fetch() {  # fetch <url> <sha256> <file>
    local url="$1" sha="$2" file="$3"
    if [[ ! -f "$file" ]] || ! echo "$sha  $file" | sha256sum -c --status; then
        echo "downloading $url"
        mkdir -p "$(dirname "$file")"
        curl -fsSL --retry 3 -o "$file.part" "$url" || die "download failed: $url"
        echo "$sha  $file.part" | sha256sum -c --status || die "SHA-256 mismatch for $url (expected $sha)"
        mv "$file.part" "$file"
    fi
}

[[ "$(uname -m)" == x86_64 ]] || die "only x86_64 is packaged (ADR 0005)"
[[ -f "$build/CMakeCache.txt" ]] || die "no configured build in $build (configure and build linux-gcc-release first)"
command -v cmake >/dev/null || die "cmake not found"
command -v python3 >/dev/null || die "python3 not found (needed for packaging/icon/make_icons.py)"

fetch "$appimagetool_url" "$appimagetool_sha256" "$tools/appimagetool-1.9.1-x86_64.AppImage"
fetch "$runtime_url" "$runtime_sha256" "$tools/runtime-20251108-x86_64"
chmod +x "$tools/appimagetool-1.9.1-x86_64.AppImage"

appdir="$out/AppDir"
rm -rf "$appdir"
mkdir -p "$out"
cmake --install "$build" --prefix "$appdir/usr"
[[ -x "$appdir/usr/bin/openA4" ]] || die "the install step did not produce usr/bin/openA4"
ls "$appdir/usr/share/doc/OpenA4/licenses/"*.txt >/dev/null 2>&1 || die "the install step copied no third-party licence texts"

version_line="$("$appdir/usr/bin/openA4" --version)"
[[ "$version_line" =~ ^OpenA4\ ([0-9]+\.[0-9]+\.[0-9]+)$ ]] || die "unexpected output of openA4 --version: '$version_line'"
version="${BASH_REMATCH[1]}"
echo "OpenA4 $version"

install -Dm644 "$repo/packaging/linux/openA4.desktop" "$appdir/usr/share/applications/openA4.desktop"
python3 -I "$repo/packaging/icon/make_icons.py" --png "$appdir/usr/share/icons/hicolor/256x256/apps/openA4.png"
ln -sf usr/share/applications/openA4.desktop "$appdir/openA4.desktop"
ln -sf usr/share/icons/hicolor/256x256/apps/openA4.png "$appdir/openA4.png"
ln -sf openA4.png "$appdir/.DirIcon"
install -Dm755 "$repo/packaging/linux/AppRun" "$appdir/AppRun"

target="$out/OpenA4-$version-x86_64.AppImage"
rm -f "$target"
# APPIMAGE_EXTRACT_AND_RUN: appimagetool is itself an AppImage; CI runners have no FUSE
APPIMAGE_EXTRACT_AND_RUN=1 ARCH=x86_64 VERSION="$version" \
    "$tools/appimagetool-1.9.1-x86_64.AppImage" --no-appstream --runtime-file "$tools/runtime-20251108-x86_64" \
    "$appdir" "$target"
[[ -f "$target" ]] || die "appimagetool did not write $target"
echo "AppImage: $target ($(du -h "$target" | cut -f1))"
