#!/usr/bin/env bash
# Builds the runner image (Dockerfile next to this script) with the newest GitHub Actions runner release, checked
# against the SHA-256 that GitHub publishes for the release asset.
#   sudo ./build-image.sh               build now
#   sudo ./build-image.sh --if-outdated build only when the runner release changed or the image is older than 7 days
#                                       (run-loop.sh calls this once a day; a rebuild also picks up Ubuntu updates)
# Environment: OPENA4_IMAGE (default opena4-runner:latest), VERBOSE=1 for a trace.
set -euo pipefail
[[ -n "${VERBOSE:-}" ]] && set -x

here="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"
image="${OPENA4_IMAGE:-opena4-runner:latest}"
max_age_days=7

die() { echo "build-image: $*" >&2; exit 1; }
for tool in docker curl jq; do command -v "$tool" >/dev/null || die "missing tool: $tool (see ci/runner/README.md)"; done

release="$(curl -fsSL --retry 3 -H 'Accept: application/vnd.github+json' \
    https://api.github.com/repos/actions/runner/releases/latest)" || die "cannot read the latest runner release"
version="$(jq -r '.tag_name' <<<"$release")"; version="${version#v}"
asset="actions-runner-linux-x64-${version}.tar.gz"
digest="$(jq -r --arg n "$asset" '.assets[] | select(.name == $n) | .digest // empty' <<<"$release")"
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || die "unexpected runner version '$version'"
[[ "$digest" =~ ^sha256:[0-9a-f]{64}$ ]] || die "no SHA-256 digest for $asset in the release data"

if [[ "${1:-}" == --if-outdated ]]; then
    current="$(docker image inspect -f '{{ index .Config.Labels "org.opena4.runner-version" }}' "$image" 2>/dev/null || true)"
    created="$(docker image inspect -f '{{ .Created }}' "$image" 2>/dev/null || true)"
    age_days=999
    [[ -n "$created" ]] && age_days=$(( ($(date +%s) - $(date -d "$created" +%s)) / 86400 ))
    if [[ "$current" == "$version" && "$age_days" -lt "$max_age_days" ]]; then
        echo "image $image is current (runner $version, $age_days days old)"
        exit 0
    fi
    echo "rebuilding $image (runner '${current:-none}' -> $version, image age $age_days days)"
fi

docker build --pull \
    --build-arg "RUNNER_VERSION=$version" \
    --build-arg "RUNNER_SHA256=${digest#sha256:}" \
    -t "$image" "$here"
docker image prune -f >/dev/null   # drop the replaced image layers
echo "built $image with runner $version"
