#!/usr/bin/env bash
# Configure, build and test OpenA4 on Linux (GCC/Clang + Ninja + vcpkg), one command. See docs/building.md.
#   ./build.sh [all|configure|build|test|clean] [preset] [build-dir]   (default: all linux-gcc-debug)
#   OPENA4_CHANGED=1 ./build.sh   # only the tests the changes since origin/main can affect
set -euo pipefail

# Keep the machine usable while several agents build: low CPU/IO priority and capped parallelism (not in CI).
# Default jobs = max(2, cores / 4); OPENA4_JOBS overrides. CI (env CI set) keeps full speed.
if [[ -z "${CI:-}" ]]; then
    jobs="${OPENA4_JOBS:-}"
    if ! [[ "$jobs" =~ ^[1-9][0-9]*$ ]]; then jobs=$(( $(nproc) / 4 )); (( jobs < 2 )) && jobs=2; fi
    export CMAKE_BUILD_PARALLEL_LEVEL="$jobs" CTEST_PARALLEL_LEVEL="$jobs" VCPKG_MAX_CONCURRENCY="$jobs"
    if [[ -z "${OPENA4_NICED:-}" ]]; then
        export OPENA4_NICED=1
        if command -v ionice >/dev/null; then exec nice -n 10 ionice -c 3 "$0" "$@"; else exec nice -n 10 "$0" "$@"; fi
    fi
elif [[ -z "${CTEST_PARALLEL_LEVEL:-}" ]]; then
    # CI: the runner is ours alone, so the tests use every core (the suite is parallel-safe, #44)
    if command -v nproc >/dev/null; then CTEST_PARALLEL_LEVEL="$(nproc)"; else CTEST_PARALLEL_LEVEL="$(sysctl -n hw.ncpu)"; fi
    export CTEST_PARALLEL_LEVEL
fi
action="${1:-all}"
preset="${2:-linux-gcc-debug}"
repo="$(cd "$(dirname "$0")" && pwd)"
# Tools/caches are shared: in a linked git worktree use the main tree's local/ (no junctions); OPENA4_LOCAL_DIR overrides.
if [[ -n "${OPENA4_LOCAL_DIR:-}" ]]; then
    local_dir="$OPENA4_LOCAL_DIR"
elif common="$(git -C "$repo" rev-parse --path-format=absolute --git-common-dir 2>/dev/null)"; then
    local_dir="$(dirname "$common")/local"
elif [[ -f "$repo/.git" ]] && command -v wslpath >/dev/null; then
    # WSL in a worktree made by Windows git: .git says "gitdir: C:/<repo>/.git/worktrees/<name>", which Linux git
    # cannot read; map it to /mnt/c/<repo> instead of cloning a second vcpkg into the worktree.
    gitdir="$(sed -n 's/^gitdir: //p' "$repo/.git" | tr -d '\r')"
    local_dir="$(dirname "$(dirname "$(dirname "$(wslpath -u "$gitdir")")")")/local"
else
    local_dir="$repo/local"
fi
dir_default="$repo/local/build/$preset"   # build output stays per worktree
[[ -n "${VERBOSE:-}" ]] && echo "tools/cache dir: $local_dir" >&2

# Process tag (= worktree / build dir name): env OPENA4_AGENT, else the build dir, else the worktree folder.
# A PID file local/run/<tag>/<pid>.json lets the local process tool attribute (and clean up) this build's process tree.
if [[ -n "${OPENA4_AGENT:-}" ]]; then tag="$OPENA4_AGENT"
elif [[ -n "${3:-}" ]]; then tag="$(basename "${3%/}")"
elif [[ "$(basename "$(dirname "$repo")")" == wt ]]; then tag="$(basename "$repo")"
else tag=main; fi
export OPENA4_AGENT="$tag"
json_esc() { local v="${1//\\/\\\\}"; printf '%s' "${v//\"/\\\"}"; }
if mkdir -p "$local_dir/run/$tag" 2>/dev/null; then
    pidfile="$local_dir/run/$tag/$$.json"
    printf '{"pid": %s, "tag": "%s", "kind": "build.sh", "os": "wsl", "cmd": "%s", "started": "%s", "parent_pid": %s, "worktree": "%s"}\n' \
        "$$" "$(json_esc "$tag")" "$(json_esc "$0 $*")" "$(date -Iseconds)" "$PPID" "$(json_esc "$repo")" > "$pidfile" || pidfile=
    [[ -n "$pidfile" ]] && trap 'rm -f "$pidfile"' EXIT
else
    echo "warning: cannot create $local_dir/run/$tag (no PID file)" >&2
fi
vcpkg="$local_dir/tools/vcpkg"
dir="${3:-$dir_default}"   # own build folder allows parallel builds

case "$action" in all|configure|build|test|clean) ;; *) echo "unknown action: $action" >&2; exit 2 ;; esac
cd "$repo"
[[ "$dir" == /* ]] || dir="$repo/$dir"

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

# vcpkg's buildtrees/packages are shared by all triplets and are not locked across build folders (nor between WSL and
# Windows on /mnt/c): two builds of the same port at once wipe each other's extracted sources (BUILD_FAILED while
# extracting). Each build folder therefore gets its own; finished ports still come from the shared binary cache.
vcpkg_opts="--x-buildtrees-root=$dir/vcpkg-buildtrees;--x-packages-root=$dir/vcpkg-packages"

# Shared compiler cache (ccache) for all worktrees and build folders, stored in local/cache/ccache-<os> of the main tree.
# Prints the CMAKE_CXX_COMPILER_LAUNCHER list (ccache with its settings as KEY=VALUE arguments, so a plain
# `cmake --build` uses them too); prints nothing and returns 1 to leave the cache variable alone (CI or an explicit
# CMAKE_CXX_COMPILER_LAUNCHER environment variable, e.g. sccache); prints nothing to switch it off (OPENA4_CCACHE=0).
ccache_version=4.14.3
ccache_sha256=e4583fd653b794a480b9915358679a75cdd7a7010dd865eaf4cbdc61e665a3f0  # linux-x86_64-musl-static.tar.gz
compiler_launcher() {
    [[ -z "${CI:-}" && -z "${CMAKE_CXX_COMPILER_LAUNCHER:-}" ]] || return 1
    [[ "${OPENA4_CCACHE:-}" != 0 ]] || return 0
    local exe os
    os="$(uname -s | tr '[:upper:]' '[:lower:]')"
    exe="$(command -v ccache || true)"
    if [[ -z "$exe" && "$os" == linux && "$(uname -m)" == x86_64 ]]; then
        local name="ccache-$ccache_version-linux-x86_64-musl-static"
        exe="$local_dir/tools/$name/ccache"
        if [[ ! -x "$exe" ]]; then
            echo "downloading $name (shared compiler cache)" >&2
            local tmp="$local_dir/downloads/$name-$$"
            mkdir -p "$tmp"
            if curl -fsSL -o "$tmp/$name.tar.gz" \
                    "https://github.com/ccache/ccache/releases/download/v$ccache_version/$name.tar.gz" \
                && echo "$ccache_sha256  $tmp/$name.tar.gz" | sha256sum -c --quiet - \
                && tar -xzf "$tmp/$name.tar.gz" -C "$tmp"; then
                [[ -x "$exe" ]] || mv "$tmp/$name" "$local_dir/tools/"
            fi
            rm -rf "$tmp"
        fi
    fi
    if [[ ! -x "$exe" ]]; then echo "building without the compiler cache (no ccache)" >&2; return 0; fi
    # base_dir: ccache hands paths below it to the compiler relative to the build folder, so worktrees whose build
    # folders sit at the same place inside them (default local/build/<preset>, or a relative build-dir argument) share
    # entries. Only for a build folder inside this tree: then the relative paths still start at the repository root (log
    # lines strip the leading ../ steps). A build folder elsewhere keeps absolute paths and hits only its own entries.
    local settings="cache_dir=$local_dir/cache/ccache-$os;max_size=20G;hash_dir=false"
    [[ "$dir" != "$repo"/* ]] || settings="$settings;base_dir=$repo"
    echo "$exe;$settings"
}

if [[ "$action" == all || "$action" == configure ]]; then
    launcher_arg=()
    if launcher="$(compiler_launcher)"; then
        if [[ -n "$launcher" ]]; then launcher_arg=("-DCMAKE_CXX_COMPILER_LAUNCHER=$launcher")
        else launcher_arg=(-UCMAKE_CXX_COMPILER_LAUNCHER); fi
    fi
    [[ -n "${VERBOSE:-}" ]] && echo "compiler launcher: ${launcher_arg[*]:-(unchanged)}" >&2
    preload=()
    # WSL on a Windows drive: Windows (e.g. Defender's on-access scan) briefly holds files vcpkg has just written, so
    # its renames of extracted sources / installed packages fail at random with "Permission denied" (BUILD_FAILED).
    # A small LD_PRELOAD shim retries those renames (scripts/wsl/rename-retry.c), for the configure step only.
    if [[ "$dir" == /mnt/* ]] && grep -qi microsoft /proc/version 2>/dev/null; then
        mkdir -p "$dir"
        cc -O2 -shared -fPIC -o "$dir/rename-retry.so" "$repo/scripts/wsl/rename-retry.c" -ldl
        preload=(env "LD_PRELOAD=$dir/rename-retry.so")
    fi
    ${preload[@]+"${preload[@]}"} cmake --preset "$preset" -B "$dir" "-DVCPKG_INSTALL_OPTIONS=$vcpkg_opts" \
        ${launcher_arg[@]+"${launcher_arg[@]}"}
fi
if [[ "$action" == all || "$action" == build ]]; then cmake --build "$dir"; fi
if [[ "$action" == all || "$action" == test ]]; then
    # Extra ctest arguments, e.g. the test order check of docs/building.md:
    #   OPENA4_TEST_SHUFFLE=1 OPENA4_CTEST_ARGS="--schedule-random --repeat until-fail:20 -R shuffled" ./build.sh test
    read -r -a ctest_extra <<< "${OPENA4_CTEST_ARGS:-}"
    run=1
    # OPENA4_CHANGED=1: only the tests the changes since the merge base with OPENA4_BASE (default origin/main) can
    # affect (scripts/ci/affected_tests.py): everything when a change cannot be mapped to a module, none for docs only.
    if [[ -n "${OPENA4_CHANGED:-}" ]]; then
        rc=0
        python3 -I "$repo/scripts/ci/affected_tests.py" --source-dir "$repo" --build-dir "$dir" \
            --ctest "$(command -v ctest)" --base "${OPENA4_BASE:-origin/main}" --out "$dir/affected-tests.txt" || rc=$?
        case "$rc" in
            0) ctest_extra+=(-I "$dir/affected-tests.txt") ;;
            10) ;;
            11) run=0 ;;
            *) echo "scripts/ci/affected_tests.py failed with exit code $rc" >&2; exit 1 ;;
        esac
    fi
    if (( run )); then
        ctest --test-dir "$dir" --output-on-failure --no-tests=error ${ctest_extra[@]+"${ctest_extra[@]}"}
    fi
fi
echo "done: $action ($preset)"
