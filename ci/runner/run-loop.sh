#!/usr/bin/env bash
# Runs ephemeral GitHub Actions runners for OpenA4, one after another (started by opena4-runner@<n>.service, as root):
#   1. read the fine-grained PAT from /etc/opena4-runner/token (root-only file, never in the repo or the container)
#   2. ask GitHub for a just-in-time (JIT) runner configuration: valid for exactly one job
#   3. docker run --rm the runner image with it; the container takes one job and exits
#   4. remove the registration if it is still there (container crashed before a job), repeat
# At start it also removes offline registrations of this instance (name prefix <host>-<instance>-) that a power loss,
# a killed VM or a crash left behind, so Settings > Actions > Runners does not fill up with dead entries.
# The PAT never enters the container: the job only sees its one-time JIT configuration.
#   run-loop.sh <instance>    (instance number: own container name and own cache volumes per instance)
# Settings (environment, or /etc/opena4-runner/runner.conf via the systemd unit):
#   OPENA4_REPO      owner/repo                              default kejoat/open-atrain4
#   OPENA4_LABELS    comma-separated runner labels           default self-hosted,linux,x64,opena4
#   OPENA4_IMAGE     image built by build-image.sh           default opena4-runner:latest
#   OPENA4_MEMORY    memory limit per container              default 14g (two instances on a 32 GB VM)
#   OPENA4_JOBS      parallel compile jobs per container     default 10
#   OPENA4_TOKEN_FILE                                        default /etc/opena4-runner/token
# Drain: while /run/opena4-runner-drain exists, no new runner is registered (daily-update.sh sets it before the
# morning update so a running job can finish; /run is emptied by the reboot).
set -euo pipefail

instance="${1:-1}"
[[ "$instance" =~ ^[0-9]+$ ]] || { echo "run-loop: instance must be a number, got '$instance'" >&2; exit 2; }
repo="${OPENA4_REPO:-kejoat/open-atrain4}"
labels="${OPENA4_LABELS:-self-hosted,linux,x64,opena4}"
image="${OPENA4_IMAGE:-opena4-runner:latest}"
memory="${OPENA4_MEMORY:-14g}"
jobs="${OPENA4_JOBS:-10}"
token_file="${OPENA4_TOKEN_FILE:-/etc/opena4-runner/token}"
drain_file=/run/opena4-runner-drain
state_dir="${STATE_DIRECTORY:-/var/lib/opena4-runner}"
here="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"
container="opena4-runner-$instance"

log() { echo "[runner $instance] $*" >&2; }

# The PAT is read fresh for every registration (so a new token works without a restart) and only kept in this
# shell's memory: it goes to curl through a file descriptor, never on a command line or into the environment.
read_token() {
    [[ -f "$token_file" ]] || { log "token file $token_file is missing (see ci/runner/README.md, step 'Token')"; return 1; }
    local mode owner
    mode="$(stat -c '%a' "$token_file")"; owner="$(stat -c '%U' "$token_file")"
    if [[ "$owner" != root || ! "$mode" =~ ^[46]00$ ]]; then
        log "refusing $token_file: it must belong to root with mode 600 (is $owner, $mode)"; return 1
    fi
    token="$(tr -d '[:space:]' < "$token_file")"
    [[ -n "$token" ]] || { log "token file $token_file is empty"; return 1; }
}

# api <METHOD> <path> [json]: prints the body, then the HTTP status on the last line
api() {
    local data=()
    [[ $# -ge 3 ]] && data=(--data "$3")
    curl -sS --retry 3 --max-time 60 -w '\n%{http_code}' -X "$1" \
        -H 'Accept: application/vnd.github+json' -H 'X-GitHub-Api-Version: 2022-11-28' \
        -H @<(printf 'Authorization: Bearer %s\n' "$token") \
        "${data[@]}" "https://api.github.com$2"
}

runner_id=""
delete_runner() {
    [[ -n "$runner_id" ]] || return 0
    local out status
    out="$(api DELETE "/repos/$repo/actions/runners/$runner_id" 2>&1)" || true
    status="${out##*$'\n'}"
    case "$status" in
        204) log "removed leftover registration $runner_id" ;;
        404) ;;   # normal: GitHub removes a JIT runner itself after its job
        *) log "could not remove registration $runner_id (HTTP $status); remove it in Settings > Actions > Runners" ;;
    esac
    runner_id=""
}

# Offline registrations named <host>-<instance>-*: leftovers of earlier runs of this instance (the loop removes its
# own registration after every job, but not when the VM lost power or the service was killed). Only this instance's
# prefix: a sibling instance's fresh registration is offline until its container connects.
remove_stale_registrations() {
    local prefix page=1 out status ids id name
    prefix="$(hostname -s)-$instance-"
    while :; do
        out="$(api GET "/repos/$repo/actions/runners?per_page=100&page=$page" 2>&1)" || true
        status="${out##*$'\n'}"; out="${out%$'\n'*}"
        if [[ "$status" != 200 ]]; then log "cannot list runners for the stale check (HTTP $status)"; return 0; fi
        ids="$(jq -r --arg p "$prefix" '.runners[] | select(.status == "offline" and (.name | startswith($p))) | "\(.id) \(.name)"' <<<"$out")"
        while read -r id name; do
            [[ -n "$id" ]] || continue
            runner_id="$id"; log "stale registration $name"; delete_runner
        done <<<"$ids"
        [[ "$(jq '.runners | length' <<<"$out")" -lt 100 ]] && return 0
        page=$((page + 1))
    done
}

docker_pid=""
on_stop() {
    log "stopping"
    docker stop -t 60 "$container" >/dev/null 2>&1 || true
    [[ -n "$docker_pid" ]] && wait "$docker_pid" 2>/dev/null || true
    delete_runner
    exit 0
}
trap on_stop TERM INT

# Once a day (and at the first start): rebuild the image when a new runner release is out or it is a week old.
# GitHub stops sending jobs to runners that are too old, so this keeps the runner current without manual work.
update_image() {
    local stamp="$state_dir/image-checked"
    if [[ -z "$(find "$stamp" -mmin -1440 2>/dev/null)" ]] || ! docker image inspect "$image" >/dev/null 2>&1; then
        # one build at a time when several instances run
        if flock -w 3600 "$state_dir/build.lock" "$here/build-image.sh" --if-outdated; then
            touch "$stamp"
        else
            log "image update failed, using the existing image"
        fi
    fi
}

mkdir -p "$state_dir"
labels_json="$(jq -cn --arg l "$labels" '$l | split(",") | map(select(length > 0))')"
failures=0
stale_checked=0
while true; do
    if [[ -e "$drain_file" ]]; then
        log "draining ($drain_file exists): no new registration"
        # sleep in the background so the stop trap runs at once
        while [[ -e "$drain_file" ]]; do sleep 30 & wait $! || true; done
    fi
    update_image
    docker image inspect "$image" >/dev/null 2>&1 || { log "image $image missing, retrying in 5 minutes"; sleep 300; continue; }
    if ! read_token; then sleep 300; continue; fi
    if [[ "$stale_checked" == 0 ]]; then remove_stale_registrations; stale_checked=1; fi

    name="$(hostname -s)-$instance-$(date +%s)"
    body="$(jq -cn --arg name "$name" --argjson labels "$labels_json" \
        '{name: $name, runner_group_id: 1, labels: $labels, work_folder: "_work"}')"
    out="$(api POST "/repos/$repo/actions/runners/generate-jitconfig" "$body" 2>&1)" || true
    status="${out##*$'\n'}"; out="${out%$'\n'*}"
    if [[ "$status" != 201 ]]; then
        failures=$((failures + 1))
        msg="$(jq -r '.message // empty' <<<"$out" 2>/dev/null || true)"
        case "$status" in
            401) log "GitHub rejected the token (HTTP 401: expired or wrong?) $msg" ;;
            403|404) log "token lacks access (HTTP $status): it needs repository $repo with 'Administration: Read and write'. $msg" ;;
            *) log "JIT registration failed (HTTP $status) $msg" ;;
        esac
        sleep $(( failures < 10 ? 30 * failures : 300 ))
        continue
    fi
    failures=0
    runner_id="$(jq -r '.runner.id' <<<"$out")"
    jit="$(jq -r '.encoded_jit_config' <<<"$out")"
    unset out
    log "registered $name (id $runner_id), waiting for a job"

    docker rm -f "$container" >/dev/null 2>&1 || true   # leftover after a crash or power loss
    # The JIT configuration goes in through the environment of this one command (not on the command line); the
    # entrypoint removes it before the runner starts. No host paths are mounted, only the two cache volumes.
    OPENA4_JITCONFIG="$jit" docker run --rm --name "$container" \
        --env OPENA4_JITCONFIG \
        --env "CMAKE_BUILD_PARALLEL_LEVEL=$jobs" --env "VCPKG_MAX_CONCURRENCY=$jobs" \
        --memory "$memory" --memory-swap "$memory" --pids-limit 16384 \
        --cap-drop ALL --security-opt no-new-privileges \
        --volume "opena4-sccache-$instance:/home/runner/cache/sccache" \
        --volume "opena4-local-$instance:/home/runner/cache/opena4-local" \
        "$image" &
    docker_pid=$!
    unset jit
    rc=0; wait "$docker_pid" || rc=$?
    docker_pid=""
    log "runner container exited ($rc)"
    delete_runner
    sleep 2
done
