<#
.SYNOPSIS
    Runs one GitHub Actions job as the unprivileged job user of an instance (opena4ci, opena4ci2 ...; scheduled task
    "OpenA4 Runner Job" / "OpenA4 Runner Job N", started by runner-loop.ps1; see README.md).

.DESCRIPTION
    Refreshes the cached vcpkg checkout, reads the one-time JIT configuration that runner-loop.ps1 left in the fresh
    runner folder, deletes it and starts the runner. The runner takes exactly one job and exits. This user cannot
    read the PAT (C:\opena4-ci\secrets is SYSTEM/Administrators only).
#>
[CmdletBinding()]
param(
    [string]$Root = 'C:\opena4-ci',
    [ValidateRange(1, 16)][int]$Instance = 1
)
$ErrorActionPreference = 'Stop'

$current = Join-Path $Root "jobs\$Instance\current"
$logDir = Join-Path $Root 'cache\logs'
New-Item -ItemType Directory -Force $logDir | Out-Null
Start-Transcript -Path (Join-Path $logDir "runner-job$Instance.log") -Force | Out-Null
try {
    # The job steps inherit these: build.ps1 takes vcpkg and its caches from OPENA4_LOCAL_DIR, sccache uses its
    # local disk cache. Both folders survive between jobs; the runner folder with the checkout does not.
    # vcpkg (git checkout, build trees) is per instance, or two jobs would reset each other's checkout. sccache
    # writes its cache files atomically, so all instances share one cache (each user has its own server, hence the
    # port per instance).
    $env:OPENA4_LOCAL_DIR = Join-Path $Root $(if ($Instance -eq 1) { 'cache\local' } else { "cache\local$Instance" })
    $env:SCCACHE_DIR = Join-Path $Root 'cache\sccache'
    $env:SCCACHE_SERVER_PORT = [string](4225 + $Instance)
    $env:SCCACHE_CACHE_SIZE = '30G'
    $env:VCPKG_DISABLE_METRICS = '1'

    # A hosted runner clones the newest vcpkg for every job; do the same with the cached checkout, otherwise a newer
    # builtin-baseline in vcpkg.json is not found. Not fatal: build.ps1 reports real problems itself.
    $vcpkg = Join-Path $env:OPENA4_LOCAL_DIR 'tools\vcpkg'
    if (Test-Path (Join-Path $vcpkg '.git')) {
        & git -C $vcpkg fetch -q origin master
        if ($LASTEXITCODE -eq 0) { & git -C $vcpkg reset -q --hard FETCH_HEAD }
        if ($LASTEXITCODE -eq 0) { & git -C $vcpkg clean -qfd }
        if ($LASTEXITCODE -ne 0) {
            Write-Warning "could not refresh $vcpkg, removing it so build.ps1 clones a fresh one"
            Remove-Item $vcpkg -Recurse -Force
        } else {
            $meta = Join-Path $vcpkg 'scripts\vcpkg-tool-metadata.txt'
            $done = Join-Path $vcpkg '.opena4-bootstrapped'
            if (-not (Test-Path $done) -or ((Get-Content $meta -Raw) -ne (Get-Content $done -Raw))) {
                Write-Host 'vcpkg tool version changed, bootstrapping'
                Remove-Item (Join-Path $vcpkg 'vcpkg.exe') -Force -ErrorAction SilentlyContinue
                & (Join-Path $vcpkg 'bootstrap-vcpkg.bat') -disableMetrics
                if ($LASTEXITCODE -eq 0) { Copy-Item $meta $done -Force }
            }
        }
    }

    $cfgFile = Join-Path $current '.jitconfig'
    if (-not (Test-Path $cfgFile)) { throw "$cfgFile is missing (this task is started by runner-loop.ps1)" }
    $cfg = (Get-Content $cfgFile -Raw).Trim()
    Remove-Item $cfgFile -Force
    Set-Location $current
    Write-Host "starting the runner in $current"
    & .\run.cmd --jitconfig $cfg
    $rc = $LASTEXITCODE
    Write-Host "runner exited ($rc)"
    exit $rc
} finally {
    Stop-Transcript | Out-Null
}
