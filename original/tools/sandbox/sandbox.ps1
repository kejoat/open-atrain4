<#
.SYNOPSIS
    Runs DOSBox automation (keys, mouse, screenshots) inside Windows Sandbox, isolated from the user's desktop.

.DESCRIPTION
    The sandbox gets its own desktop: SendInput there never touches the user's mouse, keyboard or focus. Watch it in
    the "Windows Sandbox" window (clicking into it is the only way to interfere). No network inside.
      start            create local\sandbox\a4.wsb, launch the sandbox, wait for the agent (agent.ps1)
      status           agent heartbeat (status.json)
      run <script>     run PowerShell in the sandbox (cwd C:\a4\original), print its output, return its exit code
      a4 [dos|test]    start the game (A4.cmd) in the sandbox; test = DOS prompt with dosbox-test.conf. Muted
                       (DOSBox nosound) unless -Sound; prints the patches of the shared _.EXE (vanilla runs:
                       tools\headless, which keeps its own unpatched copy)
      keys <text>      tools\dosbox\keys.ps1 in the sandbox      mouse <x> <y> [right|move]
      snap             DOSBox screenshot; prints the host path (original\capture\*.png)
      py <args>        run Python 3.13 in the sandbox, e.g. py tools\a4trainer.py status
      stop             shut the sandbox down (all changes inside are discarded; saves/captures are on the host)
    Shares: original (read-only), original\drive_c + original\capture (writable), DOSBox Staging + local\tools\python
    (read-only), local\sandbox (control folder).

.EXAMPLE
    .\original\tools\sandbox\sandbox.ps1 start; .\original\tools\sandbox\sandbox.ps1 a4 dos
    .\original\tools\sandbox\sandbox.ps1 keys "cd \infogram\a4{ENTER}_{ENTER}"; .\original\tools\sandbox\sandbox.ps1 snap
#>
[CmdletBinding()]
param(
    [Parameter(Position = 0, Mandatory)][ValidateSet('start', 'status', 'run', 'a4', 'keys', 'mouse', 'snap', 'py', 'stop')]
    [string]$Command,
    [Parameter(Position = 1, ValueFromRemainingArguments)][string[]]$Rest,
    [int]$TimeoutSec = 120,
    [switch]$Sound      # a4: keep DOSBox sound on (automation runs are muted by default)
)
$ErrorActionPreference = 'Stop'

$Orig = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path          # original\
$Repo = Split-Path $Orig -Parent
$Sbx = Join-Path $Repo 'local\sandbox'
$GuestDosbox = 'C:\Users\WDAGUtilityAccount\AppData\Local\Programs\DOSBox Staging'  # = %LOCALAPPDATA% path A4.cmd uses
$HostDosbox = Join-Path $env:LOCALAPPDATA 'Programs\DOSBox Staging'
$GuestPy = 'C:\py\cpython-3.13.14-windows-x86_64-none\python.exe'

function Get-Status {
    $f = Join-Path $Sbx 'status.json'
    if (Test-Path $f) { try { return Get-Content $f -Raw | ConvertFrom-Json } catch { return $null } }
}

# Client/server processes only: the VM process (vmmemWindowsSandbox) can outlive them briefly.
function Test-Running { [bool](Get-Process WindowsSandbox* -ErrorAction SilentlyContinue) }

function Start-Sandbox {
    if (Test-Running) { throw 'a Windows Sandbox is already running (only one at a time); use "stop" first' }
    if (Get-Process vmmemWindowsSandbox -ErrorAction SilentlyContinue) {
        throw ('an orphaned sandbox VM is still running (window was killed). Ends by itself after a reboot, or ' +
            'in an admin PowerShell: hcsdiag list, then hcsdiag kill <id of the WindowsSandbox entry>')
    }
    Remove-Item (Join-Path $Sbx 'shutdown') -ErrorAction SilentlyContinue
    foreach ($p in $HostDosbox, (Join-Path $Repo 'local\tools\python')) {
        if (-not (Test-Path $p)) { throw "missing $p (DOSBox: original\Install.ps1, Python: scripts\setup-re-tools.ps1)" }
    }
    New-Item -ItemType Directory -Force $Sbx, (Join-Path $Orig 'capture') | Out-Null
    foreach ($d in 'inbox', 'outbox', 'log') { Remove-Item (Join-Path $Sbx $d) -Recurse -Force -ErrorAction SilentlyContinue }
    Remove-Item (Join-Path $Sbx 'status.json') -ErrorAction SilentlyContinue
    Copy-Item (Join-Path $PSScriptRoot 'agent.ps1') $Sbx -Force

    $maps = @(
        @{ h = $Orig; s = 'C:\a4src'; ro = $true }
        @{ h = (Join-Path $Orig 'drive_c'); s = 'C:\a4drive_c'; ro = $false }
        @{ h = (Join-Path $Orig 'capture'); s = 'C:\a4capture'; ro = $false }
        @{ h = $Sbx; s = 'C:\sbx'; ro = $false }
        @{ h = $HostDosbox; s = $GuestDosbox; ro = $true }
        @{ h = (Join-Path $Repo 'local\tools\python'); s = 'C:\py'; ro = $true }
    )
    $mf = ($maps | ForEach-Object {
        "    <MappedFolder><HostFolder>$($_.h)</HostFolder><SandboxFolder>$($_.s)</SandboxFolder><ReadOnly>$($_.ro.ToString().ToLower())</ReadOnly></MappedFolder>"
    }) -join "`n"
    $wsb = @"
<Configuration>
  <Networking>Disable</Networking>
  <ClipboardRedirection>Disable</ClipboardRedirection>
  <PrinterRedirection>Disable</PrinterRedirection>
  <MemoryInMB>4096</MemoryInMB>
  <MappedFolders>
$mf
  </MappedFolders>
  <LogonCommand><Command>powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File C:\sbx\agent.ps1</Command></LogonCommand>
</Configuration>
"@
    $wsbFile = Join-Path $Sbx 'a4.wsb'
    Set-Content $wsbFile $wsb -Encoding UTF8
    Write-Verbose "config $wsbFile"
    Start-Process (Join-Path $env:SystemRoot 'System32\WindowsSandbox.exe') -ArgumentList "`"$wsbFile`""
    Write-Host 'sandbox starting (first start can take a minute)...'
    $deadline = (Get-Date).AddSeconds([Math]::Max($TimeoutSec, 180))
    while ((Get-Date) -lt $deadline) {
        $s = Get-Status
        if ($s -and $s.ready) { Write-Host "agent ready ($($s.time))"; return }
        if ($s -and $s.note -like 'setup failed*') { throw "agent: $($s.note) (see local\sandbox\log\agent.log)" }
        Start-Sleep 2
    }
    throw 'agent did not report ready; check the sandbox window and local\sandbox\log\agent.log'
}

function Invoke-Guest([string]$script) {
    $s = Get-Status
    if (-not (Test-Running) -or -not $s -or -not $s.ready) { throw 'sandbox/agent not running; use "start" first' }
    $id = '{0:yyyyMMdd-HHmmss}-{1}' -f (Get-Date), ([guid]::NewGuid().ToString('N').Substring(0, 6))
    # try/catch: a terminating error would otherwise bypass the agent's output redirection and vanish
    $body = "`$ErrorActionPreference = 'Stop'`r`nSet-Location C:\a4\original`r`ntry {`r`n$script`r`n} catch {`r`n" +
        "  `"ERROR: `$_ `$(`$_.InvocationInfo.PositionMessage)`"; exit 1`r`n}`r`nexit `$LASTEXITCODE"
    $tmp = Join-Path $Sbx "inbox\$id.tmp"
    Set-Content $tmp $body -Encoding UTF8
    Move-Item $tmp (Join-Path $Sbx "inbox\$id.ps1")   # atomic hand-over: the agent never sees a half-written file
    Write-Verbose "sent $id"
    $exit = Join-Path $Sbx "outbox\$id.exit"
    $deadline = (Get-Date).AddSeconds($TimeoutSec)
    while (-not (Test-Path $exit)) {
        if ((Get-Date) -gt $deadline) { throw "timeout after $TimeoutSec s waiting for $id" }
        Start-Sleep -Milliseconds 300
    }
    $log = Join-Path $Sbx "outbox\$id.log"
    if (Test-Path $log) { Get-Content $log }
    $code = [int](Get-Content $exit -Raw)
    if ($code -ne 0) { Write-Warning "guest command $id exited with $code" }
    $global:LASTEXITCODE = $code
}

function ConvertTo-PsLiteral([string]$s) { "'" + ($s -replace "'", "''") + "'" }

switch ($Command) {
    'start' { Start-Sandbox }
    'status' { $s = Get-Status; if ((Test-Running) -and $s) { $s } else { 'not running' } }
    'run' { Invoke-Guest ($Rest -join ' ') }
    'a4' {
        # Start-Process: DOSBox must not inherit the job's output pipe, or the job never finishes
        # no mode: omit the argument (Start-Process rejects an empty string in -ArgumentList)
        $arg = if ($Rest -and $Rest[0] -in 'dos', 'test') { ", '$($Rest[0])'" } else { '' }
        # The sandbox shares the owner's drive_c, whose _.EXE carries Install.ps1's patches (unless -NoPatches)
        $applied = & py -3 -I (Join-Path $Orig 'tools\a4patch.py') status | Where-Object { $_ -match '^\S+\s+applied\b' } |
            ForEach-Object { ($_ -split '\s+')[0] }
        Write-Host "_.EXE: $(if ($applied) { 'patched: ' + ($applied -join ',') } else { 'vanilla' })"
        # A4.cmd appends A4_DOSBOX_ARGS to the DOSBox command line: muted unless -Sound
        $mute = if ($Sound) { '' } else { "`$env:A4_DOSBOX_ARGS = '--set nosound=on'`r`n" }
        Invoke-Guest ($mute + "Start-Process cmd -ArgumentList '/c', 'A4.cmd'$arg -WorkingDirectory C:\a4\original " +
            "-WindowStyle Hidden; Start-Sleep 6; (Get-Process dosbox* | Select-Object -First 1).MainWindowTitle")
    }
    'keys' { Invoke-Guest "& tools\dosbox\keys.ps1 $(ConvertTo-PsLiteral ($Rest -join ' '))" }
    'mouse' {
        if ($Rest.Count -lt 2) { throw 'usage: mouse <x> <y> [right|move]' }
        $flag = switch ($Rest[2]) { 'right' { ' -Right' } 'move' { ' -NoClick' } default { '' } }
        Invoke-Guest "& tools\dosbox\mouse.ps1 $([int]$Rest[0]) $([int]$Rest[1])$flag"
    }
    'snap' {
        $out = Invoke-Guest '& tools\dosbox\snap.ps1'
        $name = Split-Path ($out | Select-Object -Last 1) -Leaf
        Join-Path $Orig "capture\$name"
    }
    'py' { Invoke-Guest "& '$GuestPy' -I $(($Rest | ForEach-Object { ConvertTo-PsLiteral $_ }) -join ' ')" }
    'stop' {
        if (-not (Test-Running)) { 'not running'; return }
        # Clean shutdown from inside (agent watches this file even while a job runs). Never kill the client
        # processes: that leaves the VM running and blocks every new start until an admin runs hcsdiag kill.
        Set-Content (Join-Path $Sbx 'shutdown') '' -Encoding ASCII
        for ($i = 0; $i -lt 90 -and (Test-Running); $i++) { Start-Sleep 1 }
        Remove-Item (Join-Path $Sbx 'status.json'), (Join-Path $Sbx 'shutdown') -ErrorAction SilentlyContinue
        if (Test-Running) { Write-Warning 'sandbox did not shut down; close its window (X) to end it' } else { 'stopped' }
    }
}
