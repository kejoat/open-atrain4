<#
.SYNOPSIS
    Runs the original game headless in WSL (Xvfb + DOSBox Staging for Linux): no window, no sound, parallel instances.

.DESCRIPTION
    Thin wrapper: passes all arguments to a4headless.py inside the WSL distribution (default Ubuntu). See that
    script's help (headless.ps1 -h) and original\README.md "Headless in WSL".
      start --id N [--fresh]   a4 --id N [play|fast|dos|test]   keys --id N "<text>"   mouse --id N X Y [right|move]
      click --id N [right]     snap --id N [name] [--screen]    rest --id N <path>     stop --id N | --all    list
    Runs in the WSL distribution 'Ubuntu' (override with $env:A4_WSL_DISTRO).
    The REST API of instance N is on http://127.0.0.1:(8086+N) from Windows too (WSL localhost forwarding), e.g.
    py -3 -I original\tools\a4trainer.py --port 8087 status

.EXAMPLE
    .\original\tools\headless\headless.ps1 start --id 1
    .\original\tools\headless\headless.ps1 a4 --id 1 fast
    .\original\tools\headless\headless.ps1 snap --id 1 title
#>
# No param block: every argument (also -v, --id) goes to a4headless.py unchanged. Distribution: $env:A4_WSL_DISTRO.
$ErrorActionPreference = 'Stop'
$Distro = if ($env:A4_WSL_DISTRO) { $env:A4_WSL_DISTRO } else { 'Ubuntu' }

# Pass the process tag (see docs/building.md, OPENA4_AGENT) into WSL
if ($env:OPENA4_AGENT) { $env:WSLENV = if ($env:WSLENV) { "$env:WSLENV`:OPENA4_AGENT" } else { 'OPENA4_AGENT' } }
$script = Join-Path $PSScriptRoot 'a4headless.py'
# C:\x\y -> /mnt/c/x/y (WSL's default automount)
$wslPath = '/mnt/' + $script.Substring(0, 1).ToLower() + ($script.Substring(2) -replace '\\', '/')
# --exec: no shell inside WSL, so arguments like "cd \infogram\a4{ENTER}" arrive unchanged
& wsl.exe -d $Distro --exec python3 $wslPath @args
exit $LASTEXITCODE
