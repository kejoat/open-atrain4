<#
.SYNOPSIS
    Installs the reverse-engineering toolchain into local\ (git-ignored): JDK 21, Ghidra 12.1.4, GhidraMCP 2.0.

.DESCRIPTION
    Everything stays inside the repo folder (nothing in AppData, no PATH/JAVA_HOME changes, no admin rights):
      local\downloads\        verified downloads (SHA-256 pinned below)
      local\tools\jdk\        Temurin JDK 21
      local\tools\ghidra\     Ghidra 12.1.4 (+ GhidraMCP extension), settings/cache redirected to local\ghidra\
      local\tools\python\     Python 3.13 (via uv; GhidraMCP headless needs <= 3.13)
      local\tools\ghidramcp\  venv with ghidra-mcp + pyghidra (Ghidra's bundled wheels)
      local\ghidra\projects\  Ghidra projects (contain game code, never commit)
    Idempotent: finished steps are skipped. Versions/hashes must be updated together (GhidraMCP needs exactly this
    Ghidra version). Requires uv (https://docs.astral.sh/uv/) and Windows 10+ (tar.exe).

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File scripts\setup-re-tools.ps1 -Verbose
#>
[CmdletBinding()]
param([switch]$Force)  # reinstall tools even if present

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'  # Invoke-WebRequest is very slow with the progress bar

$Repo  = Split-Path -Parent $PSScriptRoot
$Local = Join-Path $Repo 'local'
$Dl    = Join-Path $Local 'downloads'
$Tools = Join-Path $Local 'tools'
$env:UV_CACHE_DIR = Join-Path $Local 'cache\uv'  # keep uv's package cache inside the repo too

$Pkgs = @{
    jdk = @{
        Url  = 'https://github.com/adoptium/temurin21-binaries/releases/download/jdk-21.0.13.1%2B2/OpenJDK21U-jdk_x64_windows_hotspot_21.0.13.1_2.zip'
        File = 'OpenJDK21U-jdk_x64_windows_hotspot_21.0.13.1_2.zip'
        Sha  = 'bbebea1469996b276683c9299c227b294f85c847039c82633218186a4ad4fbf2'
    }
    ghidra = @{
        Url  = 'https://github.com/NationalSecurityAgency/ghidra/releases/download/Ghidra_12.1.4_build/ghidra_12.1.4_PUBLIC_20260921.zip'
        File = 'ghidra_12.1.4_PUBLIC_20260921.zip'
        Sha  = 'ddac49f903da9d5bac833e5cc79395098b9c33cfd3279be5f31bd00387d2d4db'
    }
    ghidramcp = @{
        Url  = 'https://github.com/LaurieWired/GhidraMCP/releases/download/2.0/GhidraMCP-release-2-0.zip'
        File = 'GhidraMCP-release-2-0.zip'
        Sha  = 'ebf904fd6782e429e95a60a24fe0724b20c0acb2dedb304135a5281f6b5f2e72'
    }
}

function Get-Verified([hashtable]$p) {
    # Download once, always verify the pinned hash (also for files already present).
    $path = Join-Path $Dl $p.File
    if (-not (Test-Path $path)) {
        Write-Host "download $($p.File)"
        Invoke-WebRequest -Uri $p.Url -OutFile "$path.part" -UseBasicParsing
        Move-Item "$path.part" $path
    }
    $hash = (Get-FileHash $path -Algorithm SHA256).Hash.ToLower()
    if ($hash -ne $p.Sha) { throw "SHA-256 mismatch for $($p.File): $hash (expected $($p.Sha)). Delete it and retry." }
    Write-Verbose "verified $($p.File)"
    return $path
}

function Expand-To([string]$zip, [string]$dest) {
    # Extract into a temp folder and move the single top-level folder to $dest.
    $tmp = Join-Path $Local "tmp\extract-$([guid]::NewGuid().ToString('N'))"
    New-Item -ItemType Directory -Force $tmp | Out-Null
    try {
        Invoke-Native "$env:SystemRoot\System32\tar.exe" @('-xf', $zip, '-C', $tmp)  # much faster than Expand-Archive
        $top = @(Get-ChildItem $tmp)
        $src = if ($top.Count -eq 1 -and $top[0].PSIsContainer) { $top[0].FullName } else { $tmp }
        if (Test-Path $dest) { Remove-Item $dest -Recurse -Force }
        Move-Item $src $dest
    } finally {
        if (Test-Path $tmp) { Remove-Item $tmp -Recurse -Force }
    }
}

function Invoke-Native([string]$exe, [string[]]$argv) {
    Write-Verbose "$exe $($argv -join ' ')"
    & $exe @argv
    if ($LASTEXITCODE -ne 0) { throw "$exe failed with exit code $LASTEXITCODE" }
}

New-Item -ItemType Directory -Force $Dl, $Tools, (Join-Path $Local 'tmp'), (Join-Path $Local 'ghidra\projects') | Out-Null

# 1. JDK 21
$jdk = Join-Path $Tools 'jdk'
if ($Force -or -not (Test-Path "$jdk\bin\java.exe")) { Expand-To (Get-Verified $Pkgs.jdk) $jdk; Write-Host "installed JDK -> $jdk" }

# 2. Ghidra + GhidraMCP extension
$ghidra = Join-Path $Tools 'ghidra'
if ($Force -or -not (Test-Path "$ghidra\ghidraRun.bat")) { Expand-To (Get-Verified $Pkgs.ghidra) $ghidra; Write-Host "installed Ghidra -> $ghidra" }

$mcpRel = Join-Path $Local 'tmp\ghidramcp-release'
if ($Force -or -not (Test-Path "$ghidra\Ghidra\Extensions\GhidraMCP") -or -not (Test-Path "$Dl\ghidra_mcp-2.0.0-py3-none-any.whl")) {
    Expand-Archive -Path (Get-Verified $Pkgs.ghidramcp) -DestinationPath $mcpRel -Force
    $ext = Get-ChildItem $mcpRel -Recurse -Filter 'ghidra_12.1.4_PUBLIC_*_GhidraMCP.zip' | Select-Object -First 1
    $whl = Get-ChildItem $mcpRel -Recurse -Filter 'ghidra_mcp-2.0.0-py3-none-any.whl' | Select-Object -First 1
    if (-not $ext -or -not $whl) { throw "GhidraMCP release zip has an unexpected layout" }
    Expand-Archive -Path $ext.FullName -DestinationPath "$ghidra\Ghidra\Extensions" -Force
    Copy-Item $whl.FullName $Dl -Force
    Remove-Item $mcpRel -Recurse -Force
    Write-Host "installed GhidraMCP extension"
}

# Ghidra config: our JDK, settings + cache inside local\ghidra (default would be AppData)
$props = "$ghidra\support\launch.properties"
$text = Get-Content $props -Raw
$fwd = { param($p) $p -replace '\\', '/' }
$text = $text -replace '(?m)^JAVA_HOME_OVERRIDE=.*$', "JAVA_HOME_OVERRIDE=$(& $fwd $jdk)"
$text = $text -replace '(?m)^#?VMARGS=-Dapplication\.settingsdir=.*$', "VMARGS=-Dapplication.settingsdir=$(& $fwd "$Local\ghidra\settings")"
$text = $text -replace '(?m)^#?VMARGS=-Dapplication\.cachedir=.*$', "VMARGS=-Dapplication.cachedir=$(& $fwd "$Local\ghidra\cache")"
Set-Content -Path $props -Value $text -NoNewline -Encoding ASCII
Write-Verbose "configured $props"

# 3. Python 3.13 + GhidraMCP venv
if (-not (Get-Command uv -ErrorAction SilentlyContinue)) { throw "uv not found: install it from https://docs.astral.sh/uv/ and rerun" }
$pyDir = Join-Path $Tools 'python'
$venv  = Join-Path $Tools 'ghidramcp'
if ($Force -or -not (Test-Path "$venv\Scripts\ghidra-mcp.exe")) {
    Invoke-Native uv @('python', 'install', '--install-dir', $pyDir, '--no-bin', '3.13')
    $py = Get-ChildItem $pyDir -Recurse -Filter python.exe | Where-Object FullName -match 'cpython-3\.13' | Select-Object -First 1
    if (-not $py) { throw "Python 3.13 not found under $pyDir" }
    if (Test-Path $venv) { Remove-Item $venv -Recurse -Force }
    Invoke-Native uv @('venv', '--quiet', '--python', $py.FullName, $venv)
    # pyghidra/jpype from Ghidra's own wheels so they match this Ghidra version
    Invoke-Native uv @('pip', 'install', '--quiet', '--python', "$venv\Scripts\python.exe",
        '--find-links', "$ghidra\Ghidra\Features\PyGhidra\pypkg\dist", 'pyghidra==3.1.0',
        "$Dl\ghidra_mcp-2.0.0-py3-none-any.whl")
    Write-Host "installed GhidraMCP venv -> $venv"
}

Write-Host "ready. MCP server: local\tools\ghidramcp\Scripts\ghidra-mcp.exe (see docs\tooling.md); GUI: local\tools\ghidra\ghidraRun.bat"
