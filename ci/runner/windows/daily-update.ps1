<#
.SYNOPSIS
    Morning maintenance of the Windows CI VM (scheduled task "OpenA4 Daily Update", 05:30, as SYSTEM; see README.md).

.DESCRIPTION
      1. drain: creates C:\opena4-ci\drain, so runner-loop.ps1 registers no new runner (in any instance). An idle runner is
         stopped at once; a running job may finish (at most -DrainMinutes, default 60; then it is stopped and fails on GitHub)
      2. installs all pending Windows updates (Windows Update Agent API, with Microsoft Update: also Visual Studio
         Build Tools, PowerShell 7, .NET)
      3. restarts the VM. The runner loop starts again at boot and ignores a drain flag older than the boot, the
         firewall rules are permanent.
    A failed step is logged and the script goes on: the restart always happens, so the runner always comes back.
      .\daily-update.ps1              full run (restarts!)
      .\daily-update.ps1 -NoReboot    everything except the restart (the drain flag is removed at the end)
    Run it as SYSTEM (the scheduled task): Windows does not let a remote (SSH) session install updates.
    Log: C:\opena4-ci\logs\daily-update.log.
#>
[CmdletBinding()]
param(
    [string]$Root = 'C:\opena4-ci',
    [int]$DrainMinutes = 60,
    [switch]$NoReboot
)
$ErrorActionPreference = 'Stop'
$drainFile = Join-Path $Root 'drain'
$logFile = Join-Path $Root 'logs\daily-update.log'
New-Item -ItemType Directory -Force (Split-Path $logFile) | Out-Null

function Write-Log([string]$Message) {
    $line = '{0:yyyy-MM-dd HH:mm:ss} {1}' -f (Get-Date), $Message
    Add-Content -Path $logFile -Value $line
    Write-Host $line
    if ((Get-Item $logFile).Length -gt 5MB) { Move-Item $logFile "$logFile.old" -Force }
}

# The runner only starts Runner.Worker while it runs a job; an idle runner only has Runner.Listener.
# Every instance has its own job task and job user; its worker runs as that user.
function Get-RunningJobTasks { @(Get-ScheduledTask -TaskName 'OpenA4 Runner Job*' -ErrorAction SilentlyContinue | Where-Object { $_.State -eq 'Running' }) }
function Test-Busy($Task) {
    $user = ($Task.Principal.UserId -split '\\')[-1]
    [bool](Get-Process -Name 'Runner.Worker' -IncludeUserName -ErrorAction SilentlyContinue |
        Where-Object { $_.UserName -and ($_.UserName -split '\\')[-1] -eq $user })
}

Write-Log "daily update started (drain up to $DrainMinutes minutes)"
# ---- 1. drain ---------------------------------------------------------------------------------------------------------
try {
    Set-Content -Path $drainFile -Value (Get-Date -Format o) -Encoding ASCII
    $deadline = (Get-Date).AddMinutes($DrainMinutes)
    while ($running = Get-RunningJobTasks) {
        foreach ($t in $running) {
            if (-not (Test-Busy $t)) {
                Write-Log "$($t.TaskName): runner is idle, stopping it"
                Stop-ScheduledTask -TaskName $t.TaskName
            } elseif ((Get-Date) -gt $deadline) {
                Write-Log "$($t.TaskName): drain time is up, stopping the running job"
                Stop-ScheduledTask -TaskName $t.TaskName
            }
        }
        Start-Sleep -Seconds 15
    }
    Write-Log 'all runners stopped'
} catch { Write-Log "drain failed: $($_.Exception.Message)" }

# ---- 2. Windows updates -----------------------------------------------------------------------------------------------
try {
    $session = New-Object -ComObject Microsoft.Update.Session
    $session.ClientApplicationID = 'opena4-daily-update'
    $muId = '7971f918-a847-4430-9279-4a52d1efe18d'
    $sm = New-Object -ComObject Microsoft.Update.ServiceManager
    if (-not ($sm.Services | Where-Object { $_.ServiceID -eq $muId })) {
        try { $sm.AddService2($muId, 7, '') | Out-Null; Write-Log 'Microsoft Update registered' }
        catch { Write-Log "could not register Microsoft Update: $($_.Exception.Message)" }
    }
    $searcher = $session.CreateUpdateSearcher()
    if ($sm.Services | Where-Object { $_.ServiceID -eq $muId }) { $searcher.ServerSelection = 3; $searcher.ServiceID = $muId }
    Write-Log 'searching for updates'
    $found = $searcher.Search("IsInstalled=0 and IsHidden=0 and Type='Software'").Updates
    $updates = New-Object -ComObject Microsoft.Update.UpdateColl
    foreach ($u in $found) {
        if (-not $u.EulaAccepted) { $u.AcceptEula() }
        [void]$updates.Add($u)
        Write-Log "  $($u.Title)"
    }
    if ($updates.Count -eq 0) {
        Write-Log 'no updates'
    } else {
        $downloader = $session.CreateUpdateDownloader(); $downloader.Updates = $updates
        $d = $downloader.Download()
        Write-Log "download: result $($d.ResultCode) (2 = ok, 3 = with errors)"
        $ready = New-Object -ComObject Microsoft.Update.UpdateColl
        foreach ($u in $updates) { if ($u.IsDownloaded) { [void]$ready.Add($u) } }
        if ($ready.Count -gt 0) {
            $installer = $session.CreateUpdateInstaller(); $installer.Updates = $ready
            $r = $installer.Install()
            for ($i = 0; $i -lt $ready.Count; $i++) {
                $res = $r.GetUpdateResult($i)
                Write-Log ('  {0}: result {1} (0x{2:X8})' -f $ready.Item($i).Title, $res.ResultCode, $res.HResult)
            }
            Write-Log "install: result $($r.ResultCode), restart required: $($r.RebootRequired)"
        }
    }
} catch { Write-Log "Windows Update failed: $($_.Exception.Message)" }

# ---- 3. restart -------------------------------------------------------------------------------------------------------
if ($NoReboot) {
    Remove-Item $drainFile -Force -ErrorAction SilentlyContinue
    Write-Log '-NoReboot: drain flag removed, the runner loop takes jobs again'
} else {
    Write-Log 'restarting'
    Restart-Computer -Force
}
