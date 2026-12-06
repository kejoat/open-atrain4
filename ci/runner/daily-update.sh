#!/usr/bin/env bash
# Morning maintenance of the runner VM (started by opena4-daily-update.timer, as root; see ci/runner/README.md):
#   1. drain: no new runner registrations; idle runners are stopped at once, busy ones after their job
#      (at most OPENA4_DRAIN_MINUTES, default 60; then they are stopped anyway and GitHub marks the job failed)
#   2. apt-get update + full-upgrade (all Ubuntu updates, non-interactive, keeps changed config files)
#   3. docker image prune + old build cache
#   4. reboot: the runners and the firewall are enabled units and come back by themselves
# A failed step is logged and the script goes on: the reboot always happens, so the runners always come back.
#   sudo /opt/open-atrain4/ci/runner/daily-update.sh             full run (reboots!)
#   sudo /opt/open-atrain4/ci/runner/daily-update.sh --no-reboot everything except the reboot (runners restarted)
set -uo pipefail

drain_file=/run/opena4-runner-drain
drain_minutes="${OPENA4_DRAIN_MINUTES:-60}"
reboot=1
[[ "${1:-}" == --no-reboot ]] && reboot=0

log() { echo "daily-update: $*"; }

active_runners() { systemctl list-units --type=service --state=active --plain --no-legend 'opena4-runner@*' | awk '{print $1}'; }

# A runner is busy while its container runs the job process (Runner.Worker); idle runners only run Runner.Listener.
# (docker top needs the pid column in -eo, otherwise it fails.)
busy() {
    local instance="${1#opena4-runner@}"; instance="${instance%.service}"
    docker top "opena4-runner-$instance" -eo pid,args 2>/dev/null | grep -q 'Runner\.Worker'
}

started_units="$(active_runners)"
touch "$drain_file"
log "draining runners (up to $drain_minutes minutes for running jobs)"
deadline=$(( $(date +%s) + drain_minutes * 60 ))
while true; do
    units="$(active_runners)"
    [[ -z "$units" ]] && break
    for unit in $units; do
        if ! busy "$unit"; then
            log "stopping $unit (idle)"
            systemctl stop "$unit" || log "could not stop $unit"
        fi
    done
    if (( $(date +%s) >= deadline )); then
        units="$(active_runners)"
        [[ -n "$units" ]] && { log "drain time is up, stopping busy runners: $(echo $units)"; systemctl stop $units; }
        break
    fi
    sleep 15
done
log "runners stopped"

export DEBIAN_FRONTEND=noninteractive NEEDRESTART_MODE=l
apt_opts=(-y -q -o DPkg::Lock::Timeout=900 -o Dpkg::Options::=--force-confdef -o Dpkg::Options::=--force-confold)
log "apt-get update"
apt-get "${apt_opts[@]}" update || log "apt-get update failed"
log "apt-get full-upgrade"
apt-get "${apt_opts[@]}" full-upgrade || log "apt-get full-upgrade failed"
apt-get "${apt_opts[@]}" autoremove --purge || log "apt-get autoremove failed"
apt-get -q clean

log "docker cleanup"
docker image prune -f || log "docker image prune failed"
docker builder prune -f --filter until=168h || log "docker builder prune failed"

if (( reboot )); then
    log "rebooting"
    sync
    systemctl --no-block reboot
else
    rm -f "$drain_file"
    log "--no-reboot: starting the runners again"
    [[ -n "$started_units" ]] && systemctl start $started_units
fi
