<#
.SYNOPSIS
    Runs ephemeral GitHub Actions runners for OpenA4 on the Windows CI VM, one job after another (scheduled task
    "OpenA4 Runner Loop", runs as SYSTEM; see README.md).

.DESCRIPTION
    For every job:
      1. clean up: stop leftover processes of the job user, delete the last runner folder and the user's temp files;
         wait while C:\opena4-ci\drain exists (daily-update.ps1 sets it before the morning updates and restart)
      2. read the fine-grained PAT from C:\opena4-ci\secrets\token (SYSTEM/Administrators only)
      3. ask GitHub for a just-in-time (JIT) runner configuration, valid for exactly one job
      4. copy the runner template to a fresh folder C:\opena4-ci\jobs\current and leave the JIT configuration there
      5. start the task "OpenA4 Runner Job" (runner-job.ps1 as the unprivileged user opena4ci) and wait for it
      6. remove the registration if it is still there (the runner never got a job), repeat
    At start it also removes offline registrations named <computer>-* that a power loss, a killed VM or a crash left
    behind, so Settings > Actions > Runners does not fill up with dead entries.
    The job user never sees the PAT, only its own one-time JIT configuration. Log: C:\opena4-ci\logs\runner-loop.log.
#>
[CmdletBinding()]
param(
    [string]$Root = 'C:\opena4-ci',
    [string]$Repo = 'kejoat/open-atrain4',
    [string[]]$Labels = @('self-hosted', 'windows', 'x64', 'opena4'),
    [string]$JobUser = 'opena4ci',
    [string]$JobTask = 'OpenA4 Runner Job'
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

$current = Join-Path $Root 'jobs\current'
$template = Join-Path $Root 'runner-template'
$tokenFile = Join-Path $Root 'secrets\token'
$logFile = Join-Path $Root 'logs\runner-loop.log'
$drainFile = Join-Path $Root 'drain'
New-Item -ItemType Directory -Force (Split-Path $logFile) | Out-Null

function Write-Log([string]$Message) {
    $line = '{0:yyyy-MM-dd HH:mm:ss} {1}' -f (Get-Date), $Message
    Add-Content -Path $logFile -Value $line
    Write-Verbose $line
    if ((Get-Item $logFile).Length -gt 10MB) { Move-Item $logFile "$logFile.old" -Force }
}

# The PAT is read fresh for every registration (a new token works without a restart) and only kept in memory.
function Read-Token {
    if (-not (Test-Path $tokenFile)) { throw "token file $tokenFile is missing (README.md, step 'Token': .\setup.ps1 -SetToken)" }
    $allowed = @('S-1-5-18', 'S-1-5-32-544')   # SYSTEM, Administrators
    foreach ($ace in (Get-Acl $tokenFile).Access) {
        if ($ace.AccessControlType -ne 'Allow') { continue }
        try { $sid = $ace.IdentityReference.Translate([Security.Principal.SecurityIdentifier]).Value } catch { $sid = "$($ace.IdentityReference)" }
        if ($allowed -notcontains $sid) { throw "refusing ${tokenFile}: $($ace.IdentityReference) can read it (run .\setup.ps1 -SetToken again)" }
    }
    $t = (Get-Content $tokenFile -Raw).Trim()
    if (-not $t) { throw "token file $tokenFile is empty" }
    return $t
}

function Invoke-GitHub([string]$Method, [string]$Path, $Body, [string]$Token) {
    $headers = @{
        'Authorization' = "Bearer $Token"; 'Accept' = 'application/vnd.github+json'
        'X-GitHub-Api-Version' = '2022-11-28'; 'User-Agent' = 'opena4-runner'
    }
    $params = @{ Method = $Method; Uri = "https://api.github.com$Path"; Headers = $headers; TimeoutSec = 60 }
    if ($null -ne $Body) { $params.Body = ($Body | ConvertTo-Json -Compress); $params.ContentType = 'application/json' }
    Invoke-RestMethod @params
}

function Get-HttpStatus($ErrorRecord) {
    try { return [int]$ErrorRecord.Exception.Response.StatusCode } catch { return 0 }
}

function Remove-Registration([string]$RunnerId, [string]$Token) {
    if (-not $RunnerId) { return }
    try {
        Invoke-GitHub DELETE "/repos/$Repo/actions/runners/$RunnerId" $null $Token | Out-Null
        Write-Log "removed leftover registration $RunnerId"
    } catch {
        # 404 is normal: GitHub removes a JIT runner itself after its job
        if ((Get-HttpStatus $_) -ne 404) { Write-Log "could not remove registration ${RunnerId}: $($_.Exception.Message) (remove it in Settings > Actions > Runners)" }
    }
}

# Offline registrations of this VM (name prefix <computer>-): leftovers of earlier runs that the loop could not remove
# (power loss, killed VM or task). Runs once at start, before this loop registers anything itself.
function Remove-StaleRegistrations([string]$Token) {
    $prefix = ('{0}-' -f $env:COMPUTERNAME).ToLowerInvariant()
    for ($page = 1; ; $page++) {
        try { $list = Invoke-GitHub GET "/repos/$Repo/actions/runners?per_page=100&page=$page" $null $Token }
        catch { Write-Log "cannot list runners for the stale check (HTTP $(Get-HttpStatus $_))"; return }
        foreach ($r in @($list.runners)) {
            if ($r.status -eq 'offline' -and ([string]$r.name).StartsWith($prefix)) {
                Write-Log "stale registration $($r.name)"
                Remove-Registration ([string]$r.id) $Token
            }
        }
        if (@($list.runners).Count -lt 100) { return }
    }
}

# Windows has no throw-away containers: instead every job gets a fresh runner folder (with the work folder inside),
# and everything the last job left behind is removed first.
function Reset-Workspace {
    $task = Get-ScheduledTask -TaskName $JobTask -ErrorAction SilentlyContinue
    if ($task -and $task.State -eq 'Running') { Stop-ScheduledTask -TaskName $JobTask; Write-Log 'stopped a leftover job task' }
    Get-Process -IncludeUserName -ErrorAction SilentlyContinue |
        Where-Object { $_.UserName -and ($_.UserName -split '\\')[-1] -eq $JobUser } |
        ForEach-Object {
            $p = $_
            try { Stop-Process -Id $p.Id -Force -ErrorAction Stop } catch { Write-Log "could not stop $($p.ProcessName): $($_.Exception.Message)" }
        }
    for ($i = 0; $i -lt 5 -and (Test-Path $current); $i++) {
        try { Remove-Item $current -Recurse -Force -ErrorAction Stop }
        catch { cmd /c "rd /s /q `"$current`"" 2>$null; Start-Sleep -Seconds 3 }
    }
    if (Test-Path $current) { throw "cannot remove $current (files still in use?)" }
    $sid = (New-Object Security.Principal.NTAccount($JobUser)).Translate([Security.Principal.SecurityIdentifier]).Value
    $userProfile = Get-CimInstance Win32_UserProfile | Where-Object { $_.SID -eq $sid } | Select-Object -First 1
    if ($userProfile) {
        Get-ChildItem (Join-Path $userProfile.LocalPath 'AppData\Local\Temp') -Force -ErrorAction SilentlyContinue |
            Remove-Item -Recurse -Force -ErrorAction SilentlyContinue
    }
}

# Drain (daily-update.ps1): no new registration while the flag exists. A flag older than the last boot is a leftover
# of the restart that ended the maintenance (Linux keeps it in /run, which a reboot empties).
function Wait-Drain {
    $boot = (Get-CimInstance Win32_OperatingSystem).LastBootUpTime
    $logged = $false
    while (Test-Path $drainFile) {
        if ((Get-Item $drainFile).LastWriteTime -lt $boot) { Remove-Item $drainFile -Force; Write-Log 'removed the drain flag from before the restart'; return }
        if (-not $logged) { Write-Log "draining ($drainFile exists): no new registration"; $logged = $true }
        Start-Sleep -Seconds 30
    }
    if ($logged) { Write-Log 'drain flag gone, taking jobs again' }
}

function Wait-JobTask {
    # wait until the task has started (up to a minute), then until it has finished
    $deadline = (Get-Date).AddMinutes(1)
    while ((Get-ScheduledTask -TaskName $JobTask).State -ne 'Running') {
        if ((Get-Date) -gt $deadline) {
            $info = Get-ScheduledTaskInfo -TaskName $JobTask
            throw ('job task did not start (last result 0x{0:X8}; see README.md, troubleshooting)' -f $info.LastTaskResult)
        }
        Start-Sleep -Seconds 2
    }
    while ((Get-ScheduledTask -TaskName $JobTask).State -eq 'Running') { Start-Sleep -Seconds 5 }
    return (Get-ScheduledTaskInfo -TaskName $JobTask).LastTaskResult
}

Write-Log "runner loop started (repo $Repo, labels $($Labels -join ','))"
$failures = 0
$staleChecked = $false
$lastUpdate = [datetime]::MinValue
while ($true) {
    $token = $null; $runnerId = $null
    try {
        if (((Get-Date) - $lastUpdate).TotalHours -ge 24 -or -not (Test-Path $template)) {
            try { & (Join-Path $PSScriptRoot 'update-runner.ps1') -Root $Root -IfOutdated; $lastUpdate = Get-Date }
            catch { Write-Log "runner update failed, keeping the current template: $($_.Exception.Message)" }
        }
        Reset-Workspace
        Wait-Drain
        $token = Read-Token
        if (-not $staleChecked) { Remove-StaleRegistrations $token; $staleChecked = $true }

        $name = ('{0}-{1}' -f $env:COMPUTERNAME, [DateTimeOffset]::UtcNow.ToUnixTimeSeconds()).ToLowerInvariant()
        $body = @{ name = $name; runner_group_id = 1; labels = $Labels; work_folder = '_work' }
        try {
            $reg = Invoke-GitHub POST "/repos/$Repo/actions/runners/generate-jitconfig" $body $token
        } catch {
            $err = $_
            $status = Get-HttpStatus $err
            if ($status -eq 401) { throw 'GitHub rejected the token (HTTP 401: expired or wrong?)' }
            if ($status -eq 403 -or $status -eq 404) { throw "token lacks access (HTTP $status): it needs repository $Repo with 'Administration: Read and write'" }
            throw "JIT registration failed (HTTP $status): $($err.Exception.Message)"
        }
        $runnerId = [string]$reg.runner.id
        Write-Log "registered $name (id $runnerId), waiting for a job"

        & robocopy $template $current /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
        if ($LASTEXITCODE -ge 8) { throw "copying the runner template failed (robocopy $LASTEXITCODE)" }
        # The job folder inherits "opena4ci: modify" from C:\opena4-ci\jobs; the JIT configuration is for that user.
        [IO.File]::WriteAllText((Join-Path $current '.jitconfig'), $reg.encoded_jit_config)
        $reg = $null

        Start-ScheduledTask -TaskName $JobTask
        $result = Wait-JobTask
        Write-Log ('job task finished (0x{0:X8})' -f $result)
        $failures = 0
    } catch {
        $failures++
        Write-Log "error: $($_.Exception.Message)"
        Start-Sleep -Seconds ([Math]::Min(300, 30 * $failures))
    } finally {
        if ($token) { Remove-Registration $runnerId $token }
    }
    Start-Sleep -Seconds 2
}
