# Self-hosted CI runners (optional)

The CI workflow (`.github/workflows/ci.yml`) normally runs on GitHub's own machines. This folder is a kit for
running some jobs faster on **your own virtual machines** on the TrueNAS server:

| VM | Jobs | Kit |
|---|---|---|
| `opena4linux` (Ubuntu Server 26.04 LTS, 16 vCPU, 32 GB) | `linux` (both presets), `package-linux` | this file |
| `opena4win` (Windows Server 2025, 12 vCPU, 24 GB) | `windows` (both presets), `package-windows` | [`windows/README.md`](windows/README.md) |

Current address of `opena4linux`: `10.0.0.111` (DHCP). Reserve it in the router's DHCP table (static lease for the VM's MAC), otherwise it can change after a restart and SSH goes to another device.

Everything keeps working without the VMs: they are only used while you switch them on with a repository variable
(`USE_SELF_HOSTED` for Linux, `USE_SELF_HOSTED_WINDOWS` for Windows). Delete the variable and all jobs go back to
GitHub's machines. `guard`, `format`, `website`, `macos` and the small `changes` job always stay on GitHub: they take
under a minute there and would only wait for a free slot on your VM.

## How it stays safe

GitHub warns that self-hosted runners on a **public** repository are dangerous: anybody can open a pull request, and
its code would run on your machine. The kit is built around that:

- **Pull requests never use your VMs**, also not from forks. Only pushes to `main` and manual runs ("Run workflow")
  of this repository do, and only those need write access to the repository. This is decided in the workflow itself
  (see [docs/building.md](../../docs/building.md), "Continuous integration").
- **One job per runner** ("ephemeral", with a one-time *just-in-time* registration): after every job the runner is
  thrown away. On Linux every job runs in a fresh Docker container as a normal user (no root, no `sudo`, no folders of
  the VM mounted, only two cache volumes). On Windows every job gets a fresh runner folder and runs as a standard user.
- **The GitHub token never reaches a job.** It sits in a file that only root (Linux) / SYSTEM (Windows) can read; the
  job only gets its own one-time registration.
- **No access to your home network.** A firewall lets the VM reach the internet, but in the LAN only the router
  (10.0.0.1) and the DNS servers (10.0.0.53, 10.0.0.54). A bad job cannot reach the NAS, other VMs or your PCs.
- What is left: a job could fill the caches (compiler cache, vcpkg packages) with bad content that later jobs use.
  Only pushes from you run there, so this needs a compromised dependency. If you ever doubt it, clear the caches
  (section "Caches" below).

## Linux VM: step by step

You need: the TrueNAS web UI, about one hour, and an SSH program (Windows Terminal: `ssh` is built in).

### 1. Download Ubuntu

1. Open <https://ubuntu.com/download/server> and download **Ubuntu Server 26.04 LTS** (an `.iso` file, about 3 GB).

### 2. Create the disk (zvol) in TrueNAS

1. TrueNAS web UI → **Datasets**.
2. Click the pool **`storage`** (top line of the pool), then **Add Zvol** (top right).
3. Name: `opena4linux`, Size: `200 GiB`. Leave the rest as it is and click **Save**.

### 3. Create the VM

1. Left menu → **Virtual Machines** (not *Containers*) → **Add**.
2. **Operating System**: Guest Operating System `Linux`, Name `opena4linux`, Description `OpenA4 CI runner`,
   Boot Method `UEFI`, **Start on Boot** on, **Enable Display** on (you need it once for the installation).
   → **Next**.
3. **CPU and Memory**: Virtual CPUs `1`, Cores `16`, Threads `1`, CPU Mode **`Host Passthrough`** (the compiler
   gets all CPU features, fastest), Memory Size `32 GiB`, leave *Minimum Memory* empty. → **Next**.
4. **Disks**: choose **Use existing disk image**, Disk Type **`VirtIO`**, Zvol `storage/opena4linux`. → **Next**.
5. **Network Interface**: Adapter Type **`VirtIO`**, Attach NIC **`br0`**. → **Next**.
6. **Installation Media**: **Upload New Image File** (or pick it if you put the ISO on a dataset), choose the Ubuntu
   ISO from step 1. → **Next**.
7. **GPU**: nothing. → **Next** → **Save**.
8. Start the VM (play button) and open its **Display** (on this NAS the web display may fail: then connect with
   *Remote Viewer* (virt-viewer) to `spice://10.0.0.5:<port>`; the port and password are in the VM's Display device).

### 4. Install Ubuntu

In the installer (keyboard: arrows, Enter, Space for check boxes):

1. Language `English`, your keyboard layout.
2. Type of installation: **Ubuntu Server (minimized)**.
3. Network: leave **DHCP**. Note the address it shows (for example `10.0.0.60`). Tip: in your router give this VM a
   fixed address (DHCP reservation), then it never changes.
4. Proxy: empty. Mirror: as suggested.
5. Storage: **Use an entire disk**, and **uncheck "Set up this disk as an LVM group"** (otherwise Ubuntu only uses
   part of the 200 GB). Confirm with **Continue**.
6. Profile: your name, server name `opena4linux`, a user name and a good password.
7. Ubuntu Pro: skip. **SSH: check "Install OpenSSH server"**.
8. Featured server snaps: select **nothing** (Docker comes from Ubuntu's own packages in step 5).
9. When it says *Installation complete*, choose **Reboot Now**. If it asks to remove the installation medium, press
   Enter. Afterwards you can remove the CD-ROM device from the VM in TrueNAS (VM → Devices).

From now on, work from your PC: open a terminal and log in with `ssh <user>@<address of the VM>`.

### 5. Install Docker and the tools

Copy these lines one by one into the SSH window (each `sudo` asks for your password the first time):

```bash
sudo apt update && sudo apt full-upgrade -y
sudo apt install -y docker.io docker-buildx nftables jq curl git
sudo systemctl enable --now docker
sudo git clone --depth 1 https://github.com/kejoat/open-atrain4 /opt/open-atrain4
```

The last line puts this kit into `/opt/open-atrain4` (the runner scripts are started from there).

### 6. Turn on the firewall

```bash
sudo install -d -m 700 /etc/opena4-runner
sudo cp /opt/open-atrain4/ci/runner/nftables.conf /etc/opena4-runner/nftables.conf
sudo cp /opt/open-atrain4/ci/runner/opena4-firewall.service /opt/open-atrain4/ci/runner/opena4-runner@.service /etc/systemd/system/
sudo systemctl daemon-reload
```

1. Check the addresses at the top of the firewall file: `sudo nano /etc/opena4-runner/nftables.conf`. They are filled
   in for your network (router `10.0.0.1`, DNS `10.0.0.53`, `10.0.0.54`, `10.0.0.1`, SSH from `10.0.0.0/24`).
   Save with Ctrl+O, Enter, close with Ctrl+X.
2. Test the file without loading it: `sudo nft -c -f /etc/opena4-runner/nftables.conf` (no output = fine).
3. Load it and make it start at every boot: `sudo systemctl enable --now opena4-firewall`.
4. Check: `curl -sI https://github.com | head -1` shows `HTTP/2 200`, and `curl -m 5 http://10.0.0.2` fails
   (*Connection refused*): the internet works, the NAS is blocked. Your SSH window stays open.

### 7. Create the GitHub token

The VM needs a token to register runners with GitHub. Use a **fine-grained** token that can only touch this one
repository:

1. GitHub → your profile picture (top right) → **Settings** → **Developer settings** (bottom left) →
   **Personal access tokens** → **Fine-grained tokens** → **Generate new token**.
2. Token name `opena4linux runner`, Expiration e.g. 90 days (put a reminder in your calendar; an expired token shows
   up as `HTTP 401` in the log, see step 10), Resource owner: your account.
3. Repository access: **Only select repositories** → `open-atrain4`.
4. Permissions → **Repository permissions** → **Administration: Read and write**. Nothing else (GitHub adds
   *Metadata: Read-only* by itself).
5. **Generate token** and copy it (it starts with `github_pat_`; GitHub shows it only once).

Why *Administration*: registering a runner is an administrator action in GitHub's API; there is no smaller
permission for it. The token could also change repository settings, which is why it **stays on the VM only**: never
in the repository, never in GitHub secrets, never in a chat, never inside the job containers. Use a separate token for
the Windows VM, so you can revoke one without the other.

### 8. Store the token on the VM

This asks for the token without showing it and writes it into a file that only root can read:

```bash
sudo bash -c 'umask 077; read -rsp "Paste the token, then Enter: " t; echo; printf "%s" "$t" > /etc/opena4-runner/token'
sudo ls -l /etc/opena4-runner/token
```

The second line must show `-rw------- 1 root root`. (Paste in the SSH window: right click or Ctrl+Shift+V.)
To replace the token later, run the same two lines again; the runners pick up the new token by themselves.

### 9. Build the runner image

```bash
sudo /opt/open-atrain4/ci/runner/build-image.sh
```

This takes 5–15 minutes the first time (it downloads Ubuntu packages, the compilers and the GitHub runner) and ends
with `built opena4-runner:latest with runner <version>`. Afterwards the runners rebuild it by themselves once a week
and whenever GitHub releases a new runner version.

### 10. Start the runners

Two runners, so the two Linux builds of a CI run work at the same time:

```bash
sudo systemctl enable --now opena4-runner@1 opena4-runner@2
journalctl -u opena4-runner@1 -f
```

The log should say `registered opena4linux-1-... waiting for a job` (and the runner's own `Listening for Jobs`).
Leave the log with Ctrl+C.

### 11. Check in GitHub

Repository → **Settings** → **Actions** → **Runners**: two runners `opena4linux-1-…` and `opena4linux-2-…`, status
**Idle**. Their names change after every job: that is the "one job per runner" design.

### 12. Switch the CI over

1. Repository → **Settings** → **Secrets and variables** → **Actions** → tab **Variables** → **New repository
   variable**: Name `USE_SELF_HOSTED`, Value `true` → **Add variable**.
2. Test: **Actions** → **CI** → **Run workflow** (branch `main`). In the run, open a `linux (...)` job: the first log
   lines show the runner name `opena4linux-…`. The first run fills the caches and is not faster; later runs are.

### 13. Fork pull requests: require approval

Pull requests never run on your VMs (step 12 only affects pushes and manual runs). As a second safety layer, let
GitHub run workflows of outside contributors only after you looked at them:

Repository → **Settings** → **Actions** → **General** → section *Approval for running fork pull request workflows
from contributors* → **Require approval for all external contributors** → **Save**. You then click *Approve and run*
on a pull request after you have looked at its changes.

### 14. Daily updates and reboot

Every morning at **05:00** (Vienna time) the VM installs all Ubuntu updates and restarts:

1. **Drain**: no new jobs are taken. Idle runners stop at once; a runner that is in the middle of a job finishes it
   first (at most 60 minutes, then it is stopped anyway and the job fails).
2. `apt-get update` and `apt-get full-upgrade` (all updates, not only security fixes), then old Docker images and
   build cache are removed.
3. **Reboot**. The firewall and the runners start again by themselves.

During the day `unattended-upgrades` also installs updates (security fixes and normal updates), but never Docker
(its restart would kill running jobs) and it never reboots: those wait for 05:00. Set it up once:

```bash
sudo timedatectl set-timezone Europe/Vienna
sudo apt install -y unattended-upgrades
sudo cp /opt/open-atrain4/ci/runner/52opena4-unattended-upgrades /etc/apt/apt.conf.d/
sudo cp /opt/open-atrain4/ci/runner/needrestart-opena4.conf /etc/needrestart/conf.d/opena4.conf
sudo cp /opt/open-atrain4/ci/runner/opena4-daily-update.service /opt/open-atrain4/ci/runner/opena4-daily-update.timer /etc/systemd/system/
# the QXL driver hangs the VM at reboot (headless VM): keep it out
sudo cp /opt/open-atrain4/ci/runner/modprobe-opena4.conf /etc/modprobe.d/opena4.conf
sudo update-initramfs -u
sudo systemctl daemon-reload
sudo systemctl enable --now opena4-daily-update.timer
systemctl list-timers opena4-daily-update.timer
```

The last line shows the next run (`NEXT`). To test the whole sequence now: `sudo systemctl start
opena4-daily-update.service` (the VM reboots at the end; afterwards GitHub shows the two runners as **Idle** again).
Without the reboot: `sudo /opt/open-atrain4/ci/runner/daily-update.sh --no-reboot`.

**Another time**: `sudo systemctl edit opena4-daily-update.timer`, and in the empty part at the top write

```ini
[Timer]
OnCalendar=
OnCalendar=*-*-* 03:30:00
```

(the empty `OnCalendar=` removes the 05:00). Save, then `sudo systemctl daemon-reload` and check with
`systemctl list-timers opena4-daily-update.timer`. **Longer drain time** (for jobs over 60 minutes):
`sudo systemctl edit opena4-daily-update.service` with the two lines `[Service]` and
`Environment=OPENA4_DRAIN_MINUTES=90`. Log of the last run: `journalctl -u opena4-daily-update -b -1` (`-b -1`: the
boot before the reboot).

## Day to day

- **Logs**: `journalctl -u opena4-runner@1 -f` (and `@2`), firewall blocks: `sudo nft list table inet opena4_runner`
  (the `counter` numbers go up when something was blocked).
- **Update the kit** after it changed in the repository:
  `cd /opt/open-atrain4 && sudo git pull`, copy the two `.service` files again (step 6), then
  `sudo systemctl daemon-reload && sudo systemctl restart opena4-runner@1 opena4-runner@2`.
  If `nftables.conf` changed: copy it again and `sudo systemctl reload opena4-firewall`. If the files of step 14
  changed: copy them again as there and `sudo systemctl daemon-reload`.
- **Ubuntu updates**: automatic, every morning at 05:00 with a reboot (step 14). Log:
  `journalctl -u opena4-daily-update -b -1`; next run: `systemctl list-timers opena4-daily-update.timer`.
- **Settings** (optional): `/etc/opena4-runner/runner.conf` with lines like `OPENA4_MEMORY=14g` (memory limit per
  runner) and `OPENA4_JOBS=10` (parallel compiler processes per runner). With only one runner (`@1`) you can give it
  `OPENA4_MEMORY=28g` and `OPENA4_JOBS=16`. Restart the runners afterwards.
- **A job fails because a tool is missing** (works on GitHub, not on the VM): add the Ubuntu package to the
  `Dockerfile` in this folder, commit, update the kit on the VM and run `build-image.sh` again.
- **Caches**: each runner has two Docker volumes (`opena4-sccache-<n>`: compiler cache, up to 30 GB;
  `opena4-local-<n>`: vcpkg and its package cache). Size: `sudo docker system df -v`. To clear them:
  `sudo systemctl stop opena4-runner@1 opena4-runner@2`, then
  `sudo docker volume rm opena4-sccache-1 opena4-local-1 opena4-sccache-2 opena4-local-2`, start again.

## Switching off and removing

**Always first** delete the repository variable `USE_SELF_HOSTED` (Settings → Secrets and variables → Actions →
Variables), or set it to `false`. Otherwise new CI runs wait for a runner that is not there (up to 24 hours) instead
of using GitHub's machines.

- **Pause** (keep everything): after the variable, `sudo systemctl stop opena4-runner@1 opena4-runner@2`, or just shut
  the VM down in TrueNAS. To resume: start the VM / the runners, set the variable to `true` again.
- **Remove for good**:
  1. Delete the variable (see above).
  2. On the VM: `sudo systemctl disable --now opena4-runner@1 opena4-runner@2`.
  3. GitHub → Settings → Developer settings → Fine-grained tokens → the `opena4linux runner` token → **Delete**.
  4. Repository → Settings → Actions → Runners: delete runners that are still listed (offline ones go away by
     themselves after a while).
  5. TrueNAS → Virtual Machines → `opena4linux` → Stop → **Delete** (check *Delete Virtual Machine's Devices*, which
     also deletes the zvol `storage/opena4linux`).
  The workflow can stay as it is: without the variable it only uses GitHub's machines.

## Files

| File | What |
|---|---|
| `Dockerfile` | runner image: Ubuntu 24.04 (like GitHub's `ubuntu-24.04`), GCC 13, Clang 18 + sanitizer/libFuzzer runtimes, CMake, Ninja, Python 3, sccache, clang-format 21, vcpkg build prerequisites, the GitHub runner (SHA-256 checked); runs as user `runner` |
| `entrypoint.sh` | inside the container: refreshes the cached vcpkg checkout, starts the runner with its one-time registration |
| `build-image.sh` | builds the image with the newest runner release (`--if-outdated`: only when needed) |
| `run-loop.sh` | the loop on the VM: token → (at start: remove this instance's offline registrations left by a crash or power loss) → just-in-time registration → `docker run --rm` → repeat |
| `opena4-runner@.service` | systemd unit for one runner loop (`@1`, `@2`, ...) |
| `nftables.conf`, `opena4-firewall.service` | the firewall (own table, Docker's rules stay untouched) and its unit |
| `daily-update.sh`, `opena4-daily-update.service`, `opena4-daily-update.timer` | morning maintenance at 05:00: drain the runners, `apt-get full-upgrade`, Docker cleanup, reboot (step 14) |
| `52opena4-unattended-upgrades`, `needrestart-opena4.conf` | daytime updates: all Ubuntu updates except Docker, no service restarts that would kill a job, no reboot |
| `windows/` | the kit for the Windows VM |

## Hybrid use with GitHub-hosted runners (#457)

The VMs are not the only pool: with the variables set, only the sanitizer jobs (`windows-asan` on the Windows VM, `linux-clang-sanitize` on the Linux VM; split re-balanced in #462 after measuring) go to them; windows-debug, linux-gcc-debug, the package jobs and the small jobs run on free GitHub-hosted runners in parallel. Details and reasons: `docs/building.md`, section "Hybrid runner split".
