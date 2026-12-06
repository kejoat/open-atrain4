#!/usr/bin/env bash
# Container entrypoint (runs as the unprivileged user "runner"): refresh the cached vcpkg checkout, then start the
# runner with the one-time JIT configuration that run-loop.sh passed in OPENA4_JITCONFIG. The runner takes one job
# and exits; the container is then removed (docker run --rm).
set -euo pipefail

log() { echo "opena4-runner: $*" >&2; }

cfg="${OPENA4_JITCONFIG:-}"
unset OPENA4_JITCONFIG   # the job steps must not inherit it
[[ -n "$cfg" ]] || { log "OPENA4_JITCONFIG is empty (start the container with run-loop.sh)"; exit 2; }

# vcpkg lives in the persistent volume (saves the clone per job). A fresh clone on a hosted runner is always the
# newest vcpkg, so do the same here: without the newest commits a newer builtin-baseline in vcpkg.json would not be
# found. A failed refresh is not fatal; build.sh reports a real problem itself.
vcpkg="${OPENA4_LOCAL_DIR:?}/tools/vcpkg"
if [[ -d "$vcpkg/.git" ]]; then
    if git -C "$vcpkg" fetch -q origin master && git -C "$vcpkg" reset -q --hard FETCH_HEAD \
            && git -C "$vcpkg" clean -qfd; then
        meta="$vcpkg/scripts/vcpkg-tool-metadata.txt"
        # A new vcpkg tool version needs a new bootstrap; build.sh bootstraps when the binary is missing.
        if ! cmp -s "$meta" "$vcpkg/.opena4-bootstrapped"; then
            log "vcpkg tool version changed, bootstrapping"
            rm -f "$vcpkg/vcpkg"
            if "$vcpkg/bootstrap-vcpkg.sh" -disableMetrics >/dev/null; then cp "$meta" "$vcpkg/.opena4-bootstrapped"; fi
        fi
        log "vcpkg at $(git -C "$vcpkg" rev-parse --short HEAD)"
    else
        log "warning: could not refresh $vcpkg, removing it so build.sh clones a fresh one"
        rm -rf "$vcpkg"
    fi
fi

cd /home/runner/actions-runner
exec ./run.sh --jitconfig "$cfg"
