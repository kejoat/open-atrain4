#!/usr/bin/env bash
# Configure, build and test OpenA4 on Linux (GCC/Clang + Ninja + vcpkg), one command. See docs/building.md.
#   ./build.sh [all|configure|build|test|clean] [preset] [build-dir]   (default: all linux-gcc-debug)
set -euo pipefail
action="${1:-all}"
preset="${2:-linux-gcc-debug}"
repo="$(cd "$(dirname "$0")" && pwd)"
# Tools/caches are shared: in a linked git worktree use the main tree's local/ (no junctions); OPENA4_LOCAL_DIR overrides.
if [[ -n "${OPENA4_LOCAL_DIR:-}" ]]; then
    local_dir="$OPENA4_LOCAL_DIR"
elif common="$(git -C "$repo" rev-parse --path-format=absolute --git-common-dir 2>/dev/null)"; then
    local_dir="$(dirname "$common")/local"
else
    local_dir="$repo/local"
fi
dir_default="$repo/local/build/$preset"   # build output stays per worktree
[[ -n "${VERBOSE:-}" ]] && echo "tools/cache dir: $local_dir" >&2
vcpkg="$local_dir/tools/vcpkg"
dir="${3:-$dir_default}"   # own build folder allows parallel builds

case "$action" in all|configure|build|test|clean) ;; *) echo "unknown action: $action" >&2; exit 2 ;; esac
cd "$repo"

if [[ "$action" == clean ]]; then rm -rf "$dir"; echo "removed $dir"; exit 0; fi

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

if [[ "$action" == all || "$action" == configure ]]; then cmake --preset "$preset" -B "$dir"; fi
if [[ "$action" == all || "$action" == build ]]; then cmake --build "$dir"; fi
if [[ "$action" == all || "$action" == test ]]; then ctest --test-dir "$dir" --output-on-failure --no-tests=error; fi
echo "done: $action ($preset)"
