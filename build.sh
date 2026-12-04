#!/usr/bin/env bash
# Configure, build and test OpenA4 on Linux (GCC/Clang + Ninja + vcpkg), one command. See docs/building.md.
#   ./build.sh [all|configure|build|test|clean] [preset]   (default: all linux-gcc-debug)
set -euo pipefail
action="${1:-all}"
preset="${2:-linux-gcc-debug}"
repo="$(cd "$(dirname "$0")" && pwd)"
local_dir="$repo/local"
vcpkg="$local_dir/tools/vcpkg"

case "$action" in all|configure|build|test|clean) ;; *) echo "unknown action: $action" >&2; exit 2 ;; esac
cd "$repo"

if [[ "$action" == clean ]]; then rm -rf "$local_dir/build/$preset"; echo "removed local/build/$preset"; exit 0; fi

for tool in cmake ninja git; do
    command -v "$tool" >/dev/null || { echo "missing tool: $tool (see docs/building.md)" >&2; exit 1; }
done

# vcpkg and all its caches live inside the repository (project rule: nothing outside the repo folder).
[[ -d "$vcpkg/.git" ]] || git clone -q https://github.com/microsoft/vcpkg "$vcpkg"
[[ -x "$vcpkg/vcpkg" ]] || "$vcpkg/bootstrap-vcpkg.sh" -disableMetrics
export VCPKG_ROOT="$vcpkg"
export VCPKG_DOWNLOADS="$local_dir/cache/vcpkg-downloads"
export VCPKG_DEFAULT_BINARY_CACHE="$local_dir/cache/vcpkg-binary-linux"
export VCPKG_DISABLE_METRICS=1
mkdir -p "$VCPKG_DOWNLOADS" "$VCPKG_DEFAULT_BINARY_CACHE"

if [[ "$action" == all || "$action" == configure ]]; then cmake --preset "$preset"; fi
if [[ "$action" == all || "$action" == build ]]; then cmake --build --preset "$preset"; fi
if [[ "$action" == all || "$action" == test ]]; then ctest --preset "$preset"; fi
echo "done: $action ($preset)"
