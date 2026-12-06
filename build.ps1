<#
.SYNOPSIS
    Configure, build and test OpenA4 on Windows (MSVC + Ninja + vcpkg), one command.

.DESCRIPTION
    Loads the Visual Studio C++ environment (Build Tools 2026 or newer, found with vswhere), bootstraps vcpkg in
    local\tools\vcpkg if needed and keeps all caches inside the repository (local\cache; in a git worktree those of the main tree, override: OPENA4_LOCAL_DIR). Build output goes to
    local\build\<preset>.

.EXAMPLE
    .\build.ps1                      # configure + build + test, preset windows-debug
    .\build.ps1 build -Preset windows-release
    .\build.ps1 test -Preset windows-asan
    .\build.ps1 clean
    .\build.ps1 -BuildDir local\build\agent-x   # own build folder (parallel builds)
    .\build.ps1 test -Shuffle -Repeat 20 -TestRegex shuffled   # whole suite in random order, 20 runs (flaky tests)
#>
[CmdletBinding()]
param(
    [ValidateSet('all', 'configure', 'build', 'test', 'clean')][string]$Action = 'all',
    [ValidateSet('windows-debug', 'windows-release', 'windows-asan')][string]$Preset = 'windows-debug',
    # Separate build folder, relative to the repo root or absolute (default local\build\<preset>), e.g. for parallel builds by several agents
    [string]$BuildDir,
    # Test order checks (flaky tests): random ctest schedule plus the opt-in ctest oa4_tests.shuffled (the whole suite
    # in one process with Catch2 --order rand; seed from OPENA4_TEST_SHUFFLE_SEED or random, printed on failure)
    [switch]$Shuffle,
    # Repeat every selected test up to N times, stopping at the first failure (ctest --repeat until-fail:N)
    [ValidateRange(1, 10000)][int]$Repeat = 1,
    # Only the tests whose name matches this regular expression (ctest -R), e.g. 'shuffled' or 'building tools'
    [string]$TestRegex
)
$ErrorActionPreference = 'Stop'
$Repo = $PSScriptRoot

# Keep the PC usable while several agents build: lower priority (children inherit it) and cap the parallelism.
# Default jobs = max(2, logical cores / 4); OPENA4_JOBS overrides; CI (env CI set) keeps full speed.
if (-not $env:CI) {
    try { (Get-Process -Id $PID).PriorityClass = 'BelowNormal' } catch { Write-Warning "cannot lower the priority: $_" }
    $jobs = 0
    if (-not [int]::TryParse([string]$env:OPENA4_JOBS, [ref]$jobs) -or $jobs -lt 1) {
        $jobs = [Math]::Max(2, [int]([Environment]::ProcessorCount / 4))
    }
    $env:CMAKE_BUILD_PARALLEL_LEVEL = "$jobs"
    $env:CTEST_PARALLEL_LEVEL = "$jobs"
    $env:VCPKG_MAX_CONCURRENCY = "$jobs"
    Write-Verbose "BelowNormal priority, $jobs jobs"
}

# Tools and caches (vcpkg, downloads, binary cache) are shared: in a linked git worktree they come from the main
# working tree's local\ (no junctions needed). OPENA4_LOCAL_DIR overrides. Build output stays per worktree.
function Get-LocalDir {
    if ($env:OPENA4_LOCAL_DIR) { return [IO.Path]::GetFullPath($env:OPENA4_LOCAL_DIR) }
    $common = & git -C $Repo rev-parse --path-format=absolute --git-common-dir 2>$null
    if ($LASTEXITCODE -eq 0 -and $common) {
        $main = Split-Path -Parent ([string]$common).Trim()
        return [IO.Path]::GetFullPath((Join-Path $main 'local'))
    }
    Write-Warning 'git-common-dir not available, using local\ of this folder'
    return Join-Path $Repo 'local'
}
$Local = Get-LocalDir
Write-Verbose "tools/cache dir: $Local"

# Process tag (= worktree / build dir name): env OPENA4_AGENT, else the -BuildDir folder, else the worktree folder.
# A PID file local\run\<tag>\<pid>.json lets the local process tool attribute (and clean up) this build's process tree.
function Get-Tag {
    if ($env:OPENA4_AGENT) { return $env:OPENA4_AGENT }
    if ($BuildDir) { $leaf = Split-Path -Leaf $BuildDir.TrimEnd('\', '/'); if ($leaf) { return $leaf } }
    if ((Split-Path -Leaf (Split-Path -Parent $Repo)) -eq 'wt') { return Split-Path -Leaf $Repo }
    return 'main'
}
$PidFile = $null
try {
    $Tag = Get-Tag
    $env:OPENA4_AGENT = $Tag   # children (and nested tools) inherit it
    $runDir = Join-Path $Local "run\$Tag"
    New-Item -ItemType Directory -Force $runDir | Out-Null
    $PidFile = Join-Path $runDir "$PID.json"
    $parent = (Get-CimInstance Win32_Process -Filter "ProcessId=$PID" -ErrorAction SilentlyContinue).ParentProcessId
    [ordered]@{ pid = $PID; tag = $Tag; kind = 'build.ps1'; os = 'win'; cmd = [Environment]::CommandLine
                started = (Get-Date).ToString('o'); parent_pid = $parent; worktree = $Repo } |
        ConvertTo-Json | Set-Content -Path $PidFile -Encoding utf8
    Write-Verbose "tag $Tag, PID file $PidFile"
} catch { Write-Warning "cannot write the process PID file: $_"; $PidFile = $null }

function Invoke-Step([string]$exe, [string[]]$argv) {
    Write-Verbose "$exe $($argv -join ' ')"
    & $exe @argv
    if ($LASTEXITCODE -ne 0) { throw "$exe $($argv[0]) failed with exit code $LASTEXITCODE" }
}

function Import-VsEnvironment {
    if ($env:VSCMD_VER) { Write-Verbose "VS environment already loaded ($env:VSCMD_VER)"; return }
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { throw 'Visual Studio Build Tools not found (vswhere.exe missing); see docs/building.md' }
    $vs = & $vswhere -products * -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'No Visual Studio installation with the C++ x64 tools found; see docs/building.md' }
    $vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    Write-Verbose "loading $vcvars"
    # Run vcvars in cmd and copy the resulting environment into this PowerShell session.
    $lines = cmd /c "`"$vcvars`" >nul && set"
    if ($LASTEXITCODE -ne 0) { throw "vcvars64.bat failed ($LASTEXITCODE)" }
    foreach ($l in $lines) { if ($l -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($Matches[1])" -Value $Matches[2] } }
}

function Initialize-Vcpkg {
    $vcpkg = Join-Path $Local 'tools\vcpkg'
    if (-not (Test-Path "$vcpkg\.git")) {
        Write-Host 'cloning vcpkg into local\tools\vcpkg'
        Invoke-Step git @('clone', '-q', 'https://github.com/microsoft/vcpkg', $vcpkg)
    }
    if (-not (Test-Path "$vcpkg\vcpkg.exe")) {
        Write-Host 'bootstrapping vcpkg'
        & "$vcpkg\bootstrap-vcpkg.bat" -disableMetrics
        if ($LASTEXITCODE -ne 0) { throw "vcpkg bootstrap failed ($LASTEXITCODE)" }
    }
    # Everything vcpkg downloads or caches stays inside the repository (project rule: nothing in AppData).
    $env:VCPKG_ROOT = $vcpkg
    $env:VCPKG_DOWNLOADS = Join-Path $Local 'cache\vcpkg-downloads'
    $env:VCPKG_DEFAULT_BINARY_CACHE = Join-Path $Local 'cache\vcpkg-binary'
    $env:VCPKG_DISABLE_METRICS = '1'
    New-Item -ItemType Directory -Force $env:VCPKG_DOWNLOADS, $env:VCPKG_DEFAULT_BINARY_CACHE | Out-Null
}

Push-Location $Repo
try {
    # Build output is per worktree ($Repo), only tools and caches come from the main tree ($Local)
    # Combine (not Join-Path) so an absolute -BuildDir is kept as it is
    $dir = if ($BuildDir) { [IO.Path]::GetFullPath([IO.Path]::Combine($Repo, $BuildDir)) } else { Join-Path $Repo "local\build\$Preset" }
    Write-Verbose "build dir: $dir"
    if ($Action -eq 'clean') {
        Remove-Item $dir -Recurse -Force -ErrorAction SilentlyContinue
        Write-Host "removed $dir"
        return
    }
    Import-VsEnvironment
    Initialize-Vcpkg
    if ($Action -in 'all', 'configure') { Invoke-Step cmake @('--preset', $Preset, '-B', $dir) }
    if ($Action -in 'build', 'test' -and -not (Test-Path (Join-Path $dir 'CMakeCache.txt'))) {
        throw "'$dir' is not configured yet: run '.\build.ps1 configure' (or no action, which configures first) with the same -Preset/-BuildDir"
    }
    if ($Action -in 'all', 'build') { Invoke-Step cmake @('--build', $dir) }
    if ($Action -in 'all', 'test') {
        $ctestArgs = @('--test-dir', $dir, '--output-on-failure', '--no-tests=error')
        if ($Shuffle) { $ctestArgs += '--schedule-random'; $env:OPENA4_TEST_SHUFFLE = '1' }
        if ($Repeat -gt 1) { $ctestArgs += "--repeat", "until-fail:$Repeat" }
        if ($TestRegex) { $ctestArgs += '-R', $TestRegex }
        try { Invoke-Step ctest $ctestArgs } finally { if ($Shuffle) { Remove-Item env:OPENA4_TEST_SHUFFLE -ErrorAction SilentlyContinue } }
    }
    Write-Host "done: $Action ($Preset)"
} finally {
    Pop-Location
    if ($PidFile) { Remove-Item $PidFile -ErrorAction SilentlyContinue }
}
