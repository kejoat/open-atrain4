<#
.SYNOPSIS
    Runs INSIDE Windows Sandbox (LogonCommand): prepares C:\a4\original and executes command files from the host.

.DESCRIPTION
    Protocol (folder C:\sbx = host local\sandbox):
      inbox\<id>.ps1   written by the host (sandbox.ps1 run); executed once in this interactive session, so
                       SendInput/screenshots hit the sandbox desktop, never the user's
      outbox\<id>.log  combined output, then outbox\<id>.exit (exit code) marks completion
      status.json      heartbeat (ready flag, IP, time), log\agent.log  agent log
    Windows PowerShell 5.1 compatible (the sandbox has no PowerShell 7).
#>
$ErrorActionPreference = 'Stop'
$Sbx = 'C:\sbx'
$In = "$Sbx\inbox"; $Out = "$Sbx\outbox"; $LogDir = "$Sbx\log"
New-Item -ItemType Directory -Force $In, $Out, $LogDir | Out-Null
$Log = "$LogDir\agent.log"
function Write-Log([string]$m) { "$(Get-Date -Format 'HH:mm:ss') $m" | Add-Content -Path $Log -Encoding UTF8 }

function Write-Status([bool]$ready, [string]$note = '') {
    $ip = (Get-NetIPAddress -AddressFamily IPv4 -ErrorAction SilentlyContinue |
           Where-Object { $_.IPAddress -notlike '127.*' } | Select-Object -First 1).IPAddress
    @{ ready = $ready; ip = $ip; time = (Get-Date).ToString('s'); note = $note } |
        ConvertTo-Json | Set-Content "$Sbx\status.json" -Encoding UTF8
}

try {
    Write-Log "agent start (user $env:USERNAME)"
    # Working copy: small files copied from the read-only share, data folders as junctions to the writable shares,
    # so A4.cmd and tools\dosbox\* run unchanged with their relative paths.
    $src = 'C:\a4src'; $dst = 'C:\a4\original'
    New-Item -ItemType Directory -Force $dst | Out-Null
    Copy-Item "$src\A4.cmd", "$src\dosbox-a4.conf", "$src\dosbox-test.conf" $dst -Force
    Copy-Item "$src\tools" $dst -Recurse -Force
    $links = @{ image = "$src\image"; drive_c = 'C:\a4drive_c'; capture = 'C:\a4capture' }
    foreach ($k in $links.Keys) {
        if (-not (Test-Path "$dst\$k")) { cmd /c mklink /J "$dst\$k" $links[$k] | Out-Null }
    }
    # Sandbox has no GPU by default: software-friendly output, window fits the sandbox desktop.
    foreach ($cf in 'dosbox-a4.conf', 'dosbox-test.conf') {
        $conf = Get-Content "$dst\$cf" -Raw
        $conf = $conf -replace '(?m)^window_size\s*=.*$', "window_size = 960x720`r`noutput = texture"
        Set-Content "$dst\$cf" $conf -Encoding ASCII
    }
    Write-Log "working copy ready at $dst"
    Write-Status $true 'idle'
} catch {
    Write-Log "setup failed: $_"; Write-Status $false "setup failed: $_"; throw
}

$ps = "$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe"
$JobTimeoutMs = 300000

# Host writes C:\sbx\shutdown to stop the sandbox. Shutting down from inside is the only clean way: killing the
# sandbox window on the host leaves the VM running (and blocks new starts) until an admin terminates it.
function Test-Shutdown {
    if (Test-Path "$Sbx\shutdown") {
        Remove-Item "$Sbx\shutdown" -Force
        Write-Log 'shutdown requested'; Write-Status $false 'shutting down'
        Stop-Computer -Force
    }
}
while ($true) {
    foreach ($job in Get-ChildItem $In -Filter *.ps1 -ErrorAction SilentlyContinue | Sort-Object LastWriteTime) {
        $id = $job.BaseName
        $run = "$Out\$id.ps1"
        Move-Item $job.FullName $run -Force   # claim it: never run a command twice
        Write-Log "run $id"
        Write-Status $true "running $id"
        try {
            # Own process with a deadline: a job that hangs (e.g. a started program inheriting the output pipe)
            # is killed instead of blocking the agent forever.
            $inner = "& '$run' *> '$Out\$id.log'; exit `$LASTEXITCODE"
            $p = Start-Process $ps -ArgumentList '-NoProfile', '-ExecutionPolicy', 'Bypass', '-Command', $inner `
                -WindowStyle Hidden -PassThru
            $deadline = (Get-Date).AddMilliseconds($JobTimeoutMs)
            while (-not $p.WaitForExit(500)) {
                Test-Shutdown   # the host's stop request must work even while a job hangs
                if ((Get-Date) -gt $deadline) { break }
            }
            if ($p.HasExited) { $code = $p.ExitCode }
            else { $p.Kill(); "agent: killed after $($JobTimeoutMs / 1000) s" | Add-Content "$Out\$id.log"; $code = 124 }
        } catch {
            "agent error: $_" | Add-Content "$Out\$id.log"; $code = 99
        }
        Set-Content "$Out\$id.exit" "$code"
        Write-Log "done $id exit $code"
        Write-Status $true 'idle'
    }
    Test-Shutdown
    Start-Sleep -Milliseconds 300
}
