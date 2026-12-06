# Windows CI runner (optional)

Kit for the Windows VM `opena4win` that runs the `windows` (both presets) and `package-windows` CI jobs. Read the
overview and the safety notes in [`../README.md`](../README.md) first; this file only covers the Windows part.

Windows has no cheap throw-away containers, so the design differs from Linux:

- Every job gets a **fresh runner folder** `C:\opena4-ci\jobs\current` (with the checkout and build inside). Before the
  next job it is deleted, together with all processes and temp files the last job left.
- Jobs run as **`opena4ci`, a standard Windows user** (no administrator). It cannot read the GitHub token.
- The loop that registers runners runs as **SYSTEM** (scheduled task *OpenA4 Runner Loop*); it starts each job with
  the scheduled task *OpenA4 Runner Job* as `opena4ci`.
- Kept between jobs: `C:\opena4-ci\cache\sccache` (compiler cache) and `C:\opena4-ci\cache\local` (vcpkg and its
  package cache).
- **Windows Firewall** blocks the home network (10.0.0.0/8 and the other private ranges) except the router 10.0.0.1
  and the DNS servers 10.0.0.53 and 10.0.0.54. Remote Desktop into the VM still works.

## Step by step

### 1. Download Windows

Download the **Windows 11 Enterprise evaluation** ISO (64-bit, English or German) from the Microsoft Evaluation
Center (<https://www.microsoft.com/evalcenter>). It runs 90 days without a product key; after that, install the VM
again (this kit sets it up in about an hour) or use a licence.

### 2. Create the disk (zvol) in TrueNAS

TrueNAS → **Datasets** → pool **`storage`** → **Add Zvol**: Name `opena4win`, Size `200 GiB` → **Save**.
(Do not touch the existing `windows` VM: that is the Veeam server.)

### 3. Create the VM

1. Left menu → **Virtual Machines** → **Add**.
2. **Operating System**: Guest Operating System `Windows`, Name `opena4win`, Description `OpenA4 Windows CI runner`,
   Boot Method **`UEFI`**, **Enable Secure Boot** on, **Enable TPM** on (Windows 11 needs both), **Start on Boot**
   on, **Enable Display** on. → **Next**.
3. **CPU and Memory**: Virtual CPUs `1`, Cores `12`, Threads `1`, CPU Mode **`Host Passthrough`**, Memory Size
   `24 GiB`, *Minimum Memory* empty. → **Next**.
4. **Disks**: **Use existing disk image**, Disk Type **`AHCI`** (Windows has no VirtIO driver during setup), Zvol
   `storage/opena4win`. → **Next**.
5. **Network Interface**: Adapter Type **`Intel e82545 (e1000)`** (works without extra drivers), Attach NIC **`br0`**.
   → **Next**.
6. **Installation Media**: upload / choose the Windows ISO. → **Next** → GPU: nothing → **Save**.
7. Start the VM and open its display (if the web display fails: *Remote Viewer* to `spice://10.0.0.5:<port>`, port
   and password in the VM's Display device). Press a key when it says *Press any key to boot from CD*.

### 4. Install Windows

1. Language and keyboard, **Install Windows 11**, accept the licence, choose the 200 GB disk, **Next**.
2. In the first-start questions choose your region and keyboard. For the account: **Sign-in options** → **Domain join
   instead** → this creates a **local** account (name e.g. `admin`, a good password, the three security questions).
3. Privacy settings: switch everything off.
4. After the first login: **Settings** → **Windows Update** → install everything, restart, repeat until nothing is
   left. Then **Windows Update** → **Advanced options** → **Active hours**: set them to the time you usually work, so
   Windows does not restart in the middle of a CI run.
5. **Settings** → **System** → **Remote Desktop** → **On**. From now on you can work from your PC with *Remote Desktop
   Connection* (`mstsc`) to the VM's address (**Settings** → **Network & internet** → **Ethernet** shows it; tip:
   give it a fixed address in your router).
6. **Settings** → **System** → **Power**: *Screen and sleep* → **Never** for sleep.

### 5. Get the kit and run the setup

1. In the VM, open <https://github.com/kejoat/open-atrain4> in Edge → **Code** → **Download ZIP**, and extract it
   (right click → *Extract All*), e.g. to `C:\Users\admin\Downloads\open-atrain4-main`.
2. Start → type `PowerShell` → right click **Windows PowerShell** → **Run as administrator**.
3. Type (adjust the path if you extracted elsewhere):

   ```powershell
   Set-ExecutionPolicy -Scope Process Bypass -Force
   cd C:\Users\admin\Downloads\open-atrain4-main\open-atrain4-main\ci\runner\windows
   Get-ChildItem *.ps1 | Unblock-File
   .\setup.ps1
   ```

   This takes 20–40 minutes. It installs **Visual Studio Build Tools** (C++ workload with MSVC, Windows SDK, CMake,
   Ninja, AddressSanitizer and the Clang tools, the same as in `docs/building.md`), **Git**, **PowerShell 7** (the CI
   steps use `pwsh`), **Python 3.12** and **sccache**; creates the user `opena4ci` with a random password nobody
   needs to know; creates `C:\opena4-ci` with the right permissions; downloads the GitHub runner (SHA-256 checked);
   adds the firewall rules and the two scheduled tasks; switches on long paths and a Microsoft Defender exclusion for
   `C:\opena4-ci` (builds write many small files; scanning each one makes them several times slower).
   At the end it prints which addresses the firewall blocks and allows. If your router or DNS addresses ever
   change: `.\setup.ps1 -Gateway 10.0.0.1 -DnsServers 10.0.0.53,10.0.0.54,10.0.0.1`.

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
2. After a minute: GitHub → repository → **Settings** → **Actions** → **Runners** shows `opena4win-…` as **Idle**.
3. Log of the loop: `C:\opena4-ci\logs\runner-loop.log` (open it in Notepad). It should say
   `registered opena4win-... waiting for a job`. Log of the current/last job start:
   `C:\opena4-ci\cache\logs\runner-job.log`.

### 8. Switch the CI over

Repository → **Settings** → **Secrets and variables** → **Actions** → **Variables** → **New repository variable**:
Name **`USE_SELF_HOSTED_WINDOWS`**, Value `true`. Then **Actions** → **CI** → **Run workflow** to test: the
`windows (...)` jobs run on `opena4win-…`. The first run fills the caches; later runs are faster.

The three Windows jobs of a run (`windows-debug`, `windows-asan`, and on manual runs `package-windows`) run one
after the other on this one runner.

## Troubleshooting

- **Runner not listed in GitHub**: read `C:\opena4-ci\logs\runner-loop.log`. `HTTP 401` = token expired or wrong
  (step 6 again); `HTTP 403/404` = the token lacks the repository or the *Administration* permission.
- **`job task did not start (last result 0x8007052E)`**: the stored password of `opena4ci` no longer matches; run
  `.\setup.ps1` again (it sets a new password everywhere). `0x80070569`: the user lacks the right *Log on as a batch
  job*; `.\setup.ps1` grants it.
- **Task status**: Start → *Task Scheduler* → *Task Scheduler Library* → *OpenA4 Runner Loop* / *OpenA4 Runner Job*.
- **A job fails on the VM but works on GitHub**: usually a missing tool. Install it in `setup.ps1`, commit, download
  the kit again and run `.\setup.ps1`.
- **Caches**: to clear them, `Stop-ScheduledTask 'OpenA4 Runner Loop'`, delete the contents of
  `C:\opena4-ci\cache\sccache` and `C:\opena4-ci\cache\local`, restart the VM.

## Updating the kit

Download the ZIP again (step 5), then in an administrator PowerShell in the new `ci\runner\windows` folder run
`.\setup.ps1` and restart the VM. Your token and the caches stay. The GitHub runner itself updates by itself
(checked once a day).

## Switching off and removing

**Always first** delete the repository variable `USE_SELF_HOSTED_WINDOWS` (or set it to `false`); otherwise new CI
runs wait for a runner that is not there instead of using GitHub's machines.

- **Pause**: after the variable, shut the VM down in TrueNAS. To resume, start it and set the variable again.
- **Remove for good**:
  1. Delete the variable.
  2. In the VM, in an administrator PowerShell in the kit folder: `.\setup.ps1 -Uninstall` (removes the tasks, the
     firewall rules, the user `opena4ci` and `C:\opena4-ci`; the build tools stay).
  3. GitHub → Settings → Developer settings → Fine-grained tokens → `opena4win runner` → **Delete**; repository →
     Settings → Actions → Runners: delete runners that are still listed.
  4. TrueNAS → Virtual Machines → `opena4win` → Stop → **Delete** with *Delete Virtual Machine's Devices* (also deletes
     the zvol `storage/opena4win`).

## Files

| File | What |
|---|---|
| `setup.ps1` | installs and configures everything; `-SetToken` stores the token; `-Uninstall` removes it all |
| `runner-loop.ps1` | the loop (task *OpenA4 Runner Loop*, SYSTEM): clean up → token → just-in-time registration → fresh runner folder → start the job task → repeat |
| `runner-job.ps1` | one job as `opena4ci` (task *OpenA4 Runner Job*): refreshes the cached vcpkg, starts the runner |
| `update-runner.ps1` | downloads the newest GitHub runner (SHA-256 checked) as the template for the job folders |
