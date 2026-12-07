# Windows CI runner (optional)

Kit for the Windows VM `opena4win` that runs the `windows` (both presets) and `package-windows` CI jobs. Read the
overview and the safety notes in [`../README.md`](../README.md) first; this file only covers the Windows part.

Windows has no cheap throw-away containers, so the design differs from Linux:

- The VM runs **N runner instances in parallel** (default 3, `.\setup.ps1 -Instances N`), so all three Windows jobs of one
  CI run (`windows-debug`, `windows-asan`, the installer job) run side by side. Everything below exists once per
  instance, instance 1 keeps the plain names: user `opena4ci` / `opena4ci2` / ..., tasks *OpenA4 Runner Loop* /
  *OpenA4 Runner Loop 2* and *OpenA4 Runner Job* / *OpenA4 Runner Job 2*, job folder `C:\opena4-ci\jobs\<N>`, logs
  `runner-loop<N>.log` and `cache\logs\runner-job<N>.log`, runner names `opena4win-<N>-<time>`.
- Every job gets a **fresh runner folder** `C:\opena4-ci\jobs\<N>\current` (with the checkout and build inside).
  Before the next job it is deleted, together with all processes and temp files the last job left (only those of
  this instance's user, so a job of the other instance is never touched).
- Jobs run as **`opena4ci`, `opena4ci2`, ...: standard Windows users** (no administrator), one per instance. They
  cannot read the GitHub token, and each can write only to its own job folder.
- The loops that register runners run as **SYSTEM** (scheduled tasks *OpenA4 Runner Loop [N]*); each starts its jobs
  with the scheduled task *OpenA4 Runner Job [N]* as its own user. A loop also deletes its own stale (offline)
  registrations when it starts.
- Kept between jobs: `C:\opena4-ci\cache\sccache` (compiler cache, **shared** by all instances: sccache writes its
  files atomically; every instance's sccache server uses its own port 4226, 4227, ...) and `C:\opena4-ci\cache\local`,
  `cache\local2`, ... (vcpkg and its package cache, **one per instance**: two jobs would otherwise reset each
  other's vcpkg checkout). The runner template is shared and guarded by a lock while it is updated or copied.
- **Windows Firewall** blocks the home network (10.0.0.0/8 and the other private ranges) except the router 10.0.0.1
  and the DNS servers 10.0.0.53 and 10.0.0.54. SSH and Remote Desktop into the VM work from 10.0.0.0/24.
- Every morning at **05:30** (Vienna time) the VM stops taking jobs, installs all Windows updates and restarts
  (section *Daily updates and restart*).

The VM runs **Windows Server 2025** (Desktop Experience) as a free **evaluation**: it works 180 days, then Windows
shuts itself down every hour. Then install it again (this kit sets it up in about an hour) or use a licence. Check the remaining time in an administrator PowerShell with `slmgr /dlv`
(*Timebased activation expiration*); `slmgr /rearm` (then restart) resets it a limited number of times.

## Step by step

### 1. Download Windows Server

Download the **Windows Server 2025 evaluation** ISO (64-bit, English) from the Microsoft Evaluation Center
(<https://www.microsoft.com/evalcenter>).

### 2. Create the disk (zvol) in TrueNAS

TrueNAS → **Datasets** → pool **`storage`** → **Add Zvol**: Name `opena4win`, Size `200 GiB` → **Save**.
(Do not touch the existing `windows` VM: that is the Veeam server.)

### 3. Create the VM

1. Left menu → **Virtual Machines** → **Add**.
2. **Operating System**: Guest Operating System `Windows`, Name `opena4win`, Description `OpenA4 Windows CI runner`,
   Boot Method **`UEFI`**, **Start on Boot** on, **Enable Display** on. → **Next**.
3. **CPU and Memory**: Virtual CPUs `1`, Cores `12`, Threads `1`, CPU Mode **`Host Passthrough`**, Memory Size
   `24 GiB`, *Minimum Memory* empty. → **Next**.
4. **Disks**: **Use existing disk image**, Disk Type **`AHCI`** (Windows has no VirtIO driver during setup), Zvol
   `storage/opena4win`. → **Next**.
5. **Network Interface**: Adapter Type **`Intel e82545 (e1000)`** (works without extra drivers), Attach NIC **`br0`**.
   → **Next**.
6. **Installation Media**: upload / choose the Windows Server ISO. → **Next** → GPU: nothing → **Save**.
7. Start the VM and open its display (if the web display fails: *Remote Viewer* to `spice://10.0.0.5:<port>`, port
   and password in the VM's Display device). Press a key when it says *Press any key to boot from CD*.

### 4. Install Windows Server

1. Language and keyboard, **Install Windows Server**, choose **Windows Server 2025 Standard (or Datacenter)
   Evaluation (Desktop Experience)**, accept the licence, choose the 200 GB disk, **Next**.
2. Set a good password for `Administrator`.
3. Log in (the display's *Ctrl+Alt+Del* button) → **Settings** → **Windows Update** → install everything, restart,
   repeat until nothing is left.
4. **Settings** → **System** → **Remote Desktop** → **On**. From now on you can work from your PC with *Remote Desktop
   Connection* (`mstsc`) to the VM's address (**Settings** → **Network & internet** → **Ethernet** shows it; tip:
   give it a fixed address in your router).
5. Optional, to let a script on your PC do the rest over SSH: in an administrator PowerShell
   `Add-WindowsCapability -Online -Name OpenSSH.Server~~~~0.0.1.0` (Server 2025 has it already),
   `Set-Service sshd -StartupType Automatic; Start-Service sshd`, put your public key into
   `C:\ProgramData\ssh\administrators_authorized_keys` and run
   `icacls C:\ProgramData\ssh\administrators_authorized_keys /inheritance:r /grant SYSTEM:F /grant Administrators:F`.
   The network is *Public* on a fresh Server, and the built-in SSH rule only covers *Private*: open port 22 once with
   `New-NetFirewallRule -Name opena4-ssh-lan -DisplayName 'OpenSSH Server (LAN)' -Direction Inbound -Protocol TCP -LocalPort 22 -RemoteAddress 10.0.0.0/24 -Action Allow -Profile Any`
   (the setup adds the same rule later).

### 5. Get the kit and run the setup

1. In the VM, open <https://github.com/kejoat/open-atrain4> in Edge → **Code** → **Download ZIP**, and extract it
   (right click → *Extract All*), e.g. to `C:\Users\Administrator\Downloads\open-atrain4-main`. (Over SSH: copy the
   `ci\runner\windows` folder with `scp`.)
2. Start → type `PowerShell` → right click **Windows PowerShell** → **Run as administrator**.
3. Type (adjust the path if you extracted elsewhere):

   ```powershell
   Set-ExecutionPolicy -Scope Process Bypass -Force
   cd C:\Users\Administrator\Downloads\open-atrain4-main\open-atrain4-main\ci\runner\windows
   Get-ChildItem *.ps1 | Unblock-File
   .\setup.ps1
   ```

   This takes 20–40 minutes and shows little while Visual Studio installs. It first tunes Windows for a build
   machine (`tune.ps1`, section *What the setup changes in Windows*), then installs **Visual Studio Build Tools 2026**
   (C++ workload with MSVC, Windows SDK, CMake, Ninja, AddressSanitizer and the Clang tools, the same as in
   `docs/building.md`), **Git**, **PowerShell 7** (the CI steps use `pwsh`), **Python 3.12** and **sccache** (with
   winget; where winget is missing or fails, straight from the publisher, checked by SHA-256 or signature: on Server
   2025 winget refuses PowerShell 7, which then comes from the GitHub release zip); creates the
   user `opena4ci` with a random password nobody needs to know; creates `C:\opena4-ci` with the right permissions;
   downloads the GitHub runner (SHA-256 checked); adds the firewall rules and the scheduled tasks (a loop and a job task per instance, plus the daily update); switches on
   long paths and Microsoft Defender exclusions for the job folder and the caches.
   At the end it prints which addresses the firewall blocks and allows, and whether a restart is needed. If your
   router or DNS addresses ever change: `.\setup.ps1 -Gateway 10.0.0.1 -DnsServers 10.0.0.53,10.0.0.54,10.0.0.1`.
   `-Instances 3` (default) sets the number of parallel runners. Other options: `-AdminNetwork 10.0.0.0/24` (SSH/RDP allowed from), `-UpdateTime 05:30`, `-NoTuning`.

### 6. The GitHub token

1. Create a **second** fine-grained token exactly as in step 7 of [`../README.md`](../README.md#7-create-the-github-token)
   (name `opena4win runner`, only repository `open-atrain4`, *Administration: Read and write*). The same reasons
   apply: it can register runners, so it stays on this VM only.
2. In the administrator PowerShell (same folder):

   ```powershell
   .\setup.ps1 -SetToken
   ```

   Paste the token (right click) and press Enter; nothing is shown. It is stored in `C:\opena4-ci\secrets\token`,
   which only SYSTEM and administrators can read (not `opena4ci`, so no CI job can read it). To replace it later, run
   the same command again.

### 7. Start and check

1. Restart the VM (Start → Power → Restart). The task *OpenA4 Runner Loop* starts by itself at every boot.
2. After a minute: GitHub → repository → **Settings** → **Actions** → **Runners** shows one `opena4win-<N>-…` per
   instance as **Idle** (or `gh api repos/kejoat/open-atrain4/actions/runners`).
3. Log of the loop of instance N: `C:\opena4-ci\logs\runner-loop<N>.log` (open it in Notepad). It should say
   `registered opena4win-... waiting for a job`. Log of the current/last job start:
   `C:\opena4-ci\cache\logs\runner-job<N>.log`.

### 8. Switch the CI over

Repository → **Settings** → **Secrets and variables** → **Actions** → **Variables** → **New repository variable**:
Name **`USE_SELF_HOSTED_WINDOWS`**, Value `true`. Then **Actions** → **CI** → **Run workflow** to test: the
`windows (...)` jobs run on `opena4win-…`. The first run fills the caches; later runs are faster.

The Windows jobs of a run (`windows-debug`, `windows-asan`, and on manual runs `package-windows`) are spread over the
instances: with the default 3 all of them run at the same time. The setup starts every loop whose task is not running
yet (a new instance); loops that were already running keep their old script until the restart.

**Sizing** (measured 2026-12-07 on the 12 vCPU / 24 GiB VM with two jobs running): at most about 10 GiB of RAM in use
(16.5 GiB or more free), the CPU at 100 % (compile and test phases fill all 12 vCPUs), a job folder of about 4 GiB, the
caches about 7 GiB (sccache 4, vcpkg 1–2 per instance), 150 GiB of the 200 GiB disk free. Three instances therefore fit
in RAM and disk; they share the CPU, so each job takes longer but none waits in the queue. Rule of thumb per instance:
2 vCPUs and 4–6 GiB of RAM at least, 30–40 GiB of disk. For more speed raise the vCPUs in TrueNAS (*Virtual Machines* →
*opena4win* → *Edit*, CPU and Memory; only while the VM is off, so only when no Windows runner is busy).

## Daily updates and restart

Windows Update **downloads** updates by itself during the day but never installs them or restarts on its own (policy
*download automatically, install when told*), so it cannot interrupt a CI job. Every morning at **05:30** (Vienna
time) the task *OpenA4 Daily Update* (SYSTEM) runs `daily-update.ps1`:

1. **Drain**: it creates `C:\opena4-ci\drain`, so no loop registers a new runner. Idle runners are stopped at once;
   runners in the middle of a job finish it first (at most 60 minutes in total, then they are stopped and the jobs fail).
   The update only starts when **all** instances are stopped.
2. It installs **all** pending updates through the Windows Update API, with *Microsoft Update* switched on, so Visual
   Studio Build Tools and .NET are updated too. Git, PowerShell 7, Python and sccache are not updated by it: uninstall
   the old one and run `.\setup.ps1` again when a job needs a newer version (sccache: raise `$SccacheVersion`). The
   GitHub runner updates itself.
3. **Restart**. The runner loops start again at boot (it ignores a drain flag from before the restart); the firewall
   rules are permanent.

Log: `C:\opena4-ci\logs\daily-update.log`. Test the whole sequence now (the VM restarts at the end):
`Start-ScheduledTask 'OpenA4 Daily Update'`. Without the restart, in an administrator PowerShell on the VM (not over
SSH: Windows does not let a remote session install updates, so only the drain part works there):
`& C:\opena4-ci\bin\daily-update.ps1 -NoReboot`. **Another time**: `.\setup.ps1 -UpdateTime 03:30`. **Longer drain
time** (jobs over 60 minutes): edit the task's action in the Task Scheduler and add `-DrainMinutes 90`.

## What the setup changes in Windows

`tune.ps1` (run by `setup.ps1`; skip it with `-NoTuning`) makes the VM a headless build machine. It keeps Remote
Desktop, the OpenSSH server, Windows Update and Microsoft Defender.

- Computer name `opena4win`, time zone *W. Europe Standard Time* (Vienna), power plan *Ultimate Performance* (or *High
  performance*), never sleep, no hibernation.
- Windows Update as in *Daily updates and restart*; *Microsoft Update* (other Microsoft products) on.
- Telemetry at the lowest level (*Security*; the services *DiagTrack* and *dmwappushservice* off), no consumer
  features, Server Manager does not open at logon, **Windows Error Reporting shows no dialogs** (a crashing test would
  otherwise hang the job until it times out; crash dumps still work).
- Services switched off: Print Spooler, telemetry, geolocation, offline maps, Xbox (if present), search indexer,
  scanners/cameras, Insider program, remote registry, Program Compatibility Assistant (its pop-ups after installers
  would disturb the installer smoke test). Audio stays (SDL tests).
- Removed Windows parts: features *Windows Admin Center setup*, *XPS Viewer*, *Wireless networking*; capabilities
  *Steps Recorder*, *Internet Explorer mode*, *Math recognizer*, *Windows Media Player*, *XPS viewer*, *Azure Arc
  setup*, handwriting/speech/text-to-speech language packs; the app *Feedback Hub*. (Restart afterwards.)
- Disk: the weekly *Optimize drives* task is off (the disk is a ZFS zvol that Windows sees as an unknown hard disk;
  defragmenting copy-on-write storage only grows snapshots). TRIM after every delete stays on, so freed space still
  goes back to the pool. No last-access time stamps (builds read many files).
- **Microsoft Defender stays on**, with exclusions for `C:\opena4-ci\jobs` (checkout and build, all instances) and
  `C:\opena4-ci\cache` (sccache, vcpkg and its downloads). Trade-off: files there are not scanned when written, which
  makes builds several times faster; a malicious file in a dependency would only be caught when it runs outside these
  folders or by a full scan. Only pushes from the owner run on the VM, and the token, the scripts (`bin`) and the rest
  of Windows stay scanned.

## Troubleshooting

- **Runner not listed in GitHub**: read `C:\opena4-ci\logs\runner-loop<N>.log` (`runner-loop1.log` for the first instance). `HTTP 401` = token expired or wrong
  (step 6 again); `HTTP 403/404` = the token lacks the repository or the *Administration* permission.
- **`job task did not start (last result 0x8007052E)`**: the stored password of the instance's user (`opena4ci`, `opena4ci2`) no longer matches; run
  `.\setup.ps1` again (it sets a new password everywhere). `0x80070569`: the user lacks the right *Log on as a batch
  job*; `.\setup.ps1` grants it.
- **Task status**: Start → *Task Scheduler* → *Task Scheduler Library* → *OpenA4 Runner Loop [N]* / *OpenA4 Runner Job [N]* /
  *OpenA4 Daily Update*.
- **Runner idle in the log after a failed maintenance** (`draining (C:\opena4-ci\drain exists)`): delete
  `C:\opena4-ci\drain` or restart the VM; `C:\opena4-ci\logs\daily-update.log` says what failed.
- **A job fails on the VM but works on GitHub**: usually a missing tool. Install it in `setup.ps1`, commit, download
  the kit again and run `.\setup.ps1`.
- **Caches**: to clear them, stop all *OpenA4 Runner Loop [N]* tasks, delete the contents of
  `C:\opena4-ci\cache\sccache` and `C:\opena4-ci\cache\local*`, restart the VM.
- **More or fewer instances**: `.\setup.ps1 -Instances 4` (or 1, 2). Instances above the number are removed with their
  tasks, user and job folder; a stopped drain or a running job of such an instance is cut off, so run it while idle.

## Updating the kit

Download the ZIP again (step 5), then in an administrator PowerShell in the new `ci\runner\windows` folder run
`.\setup.ps1` and restart the VM. Your token and the caches stay. The GitHub runner itself updates by itself
(checked once a day).

**Over SSH** (how the kit is maintained; instances 2 and 3 were added this way): log in as `Administrator` with the
key from step 4.5 (`ssh Administrator@<address of the VM>`; that session is elevated), copy the folder with
`scp -r ci/runner/windows Administrator@<address>:C:/Users/Administrator/kit` and run
`powershell -ExecutionPolicy Bypass -File C:\Users\Administrator\kit\setup.ps1 -NoTuning` (`-NoTuning` when only the
runner part changes). A running job is not cut off: the setup replaces the task definitions (a running task goes on)
and starts only loops that are not running yet. To be safe, run it while `gh api repos/kejoat/open-atrain4/actions/runners`
shows no `opena4win-…` runner as busy.

## Switching off and removing

**Always first** delete the repository variable `USE_SELF_HOSTED_WINDOWS` (or set it to `false`); otherwise new CI
runs wait for a runner that is not there instead of using GitHub's machines.

- **Pause**: after the variable, shut the VM down in TrueNAS. To resume, start it and set the variable again.
- **Remove for good**:
  1. Delete the variable.
  2. In the VM, in an administrator PowerShell in the kit folder: `.\setup.ps1 -Uninstall` (removes the tasks, the
     firewall rules, the users `opena4ci*` and `C:\opena4-ci`; the build tools and the Windows tuning stay).
  3. GitHub → Settings → Developer settings → Fine-grained tokens → `opena4win runner` → **Delete**; repository →
     Settings → Actions → Runners: delete runners that are still listed.
  4. TrueNAS → Virtual Machines → `opena4win` → Stop → **Delete** with *Delete Virtual Machine's Devices* (also deletes
     the zvol `storage/opena4win`).

## Files

| File | What |
|---|---|
| `setup.ps1` | installs and configures everything; `-SetToken` stores the token; `-Uninstall` removes it all |
| `tune.ps1` | Windows tuning for a headless build machine (called by `setup.ps1`) |
| `daily-update.ps1` | morning maintenance (task *OpenA4 Daily Update*, SYSTEM, 05:30): drain → Windows updates → restart |
| `runner-loop.ps1` | the loop of one instance (`-Instance N`, task *OpenA4 Runner Loop [N]*, SYSTEM): clean up → wait while draining → token → (at start: remove this instance's offline registrations left by a crash or power loss) → just-in-time registration → fresh runner folder → start the job task → repeat |
| `runner-job.ps1` | one job of an instance as its user (task *OpenA4 Runner Job [N]*): refreshes the instance's cached vcpkg, starts the runner |
| `update-runner.ps1` | downloads the newest GitHub runner (SHA-256 checked) as the template for the job folders |
