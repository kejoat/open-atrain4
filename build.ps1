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
    .\build.ps1 -Changed            # build, then only the tests the changes since origin/main can affect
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
    [string]$TestRegex,
    # Only the tests the changes since the merge base with -Base can affect (scripts/ci/affected_tests.py): the full
    # suite when a change cannot be mapped to a module, none for docs-only changes
    [switch]$Changed,
    [string]$Base = 'origin/main'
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
} elseif (-not $env:CTEST_PARALLEL_LEVEL) {
    # CI: the runner is ours alone, so the tests use every core (the suite is parallel-safe, #44)
    $env:CTEST_PARALLEL_LEVEL = "$([Environment]::ProcessorCount)"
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
    $installer = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer'
    $vswhere = Join-Path $installer 'vswhere.exe'
    if (-not (Test-Path $vswhere)) {
        throw "Visual Studio Build Tools not found: $vswhere is missing. Install the Build Tools with the C++ x64 workload; see docs/building.md"
    }
    # vcvars64.bat calls vswhere.exe by name, so its folder must be on PATH (#144).
    if (($env:PATH -split ';') -notcontains $installer) { $env:PATH = "$installer;$env:PATH" }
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

# Shared compiler cache (ccache 4.14.3, downloaded once into local\tools) for all worktrees and build folders, stored in
# local\cache\ccache of the main tree.
$CcacheVersion = '4.14.3'
$CcacheSha256 = 'C845C3D65BE81954C75659145A522A793A27586BF940C5DCFE18AF33FA1A67DD'  # ccache-4.14.3-windows-x86_64.zip
function Get-Ccache {
    $name = "ccache-$CcacheVersion-windows-x86_64"
    $exe = Join-Path $Local "tools\$name\ccache.exe"
    if (Test-Path $exe) { return $exe }
    Write-Host "downloading $name (shared compiler cache)"
    $tmp = Join-Path $Local "downloads\$name-$PID"
    New-Item -ItemType Directory -Force $tmp | Out-Null
    try {
        $zip = Join-Path $tmp "$name.zip"
        Invoke-WebRequest -UseBasicParsing "https://github.com/ccache/ccache/releases/download/v$CcacheVersion/$name.zip" -OutFile $zip
        $hash = (Get-FileHash $zip -Algorithm SHA256).Hash
        if ($hash -ne $CcacheSha256) { throw "ccache download has SHA-256 $hash, expected $CcacheSha256" }
        Expand-Archive $zip -DestinationPath $tmp
        # Another build may have installed it meanwhile; both copies are the same file.
        if (-not (Test-Path $exe)) { Move-Item (Join-Path $tmp $name) (Split-Path $exe) }
    } finally {
        Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
    }
    return $exe
}

# The CMAKE_CXX_COMPILER_LAUNCHER list: ccache with its settings as KEY=VALUE arguments (so a plain `cmake --build`
# uses them too); '' switches a launcher off (OPENA4_CCACHE=0, or ccache not available); $null leaves the cache
# variable alone (CI and an explicit CMAKE_CXX_COMPILER_LAUNCHER environment variable, e.g. sccache).
function Get-CompilerLauncher([string]$buildDir) {
    if ($env:CI -or $env:CMAKE_CXX_COMPILER_LAUNCHER) { return $null }
    if ($env:OPENA4_CCACHE -eq '0') { Write-Verbose 'compiler cache off (OPENA4_CCACHE=0)'; return '' }
    try { $exe = Get-Ccache } catch { Write-Warning "building without the compiler cache: $_"; return '' }
    # base_dir: ccache hands paths below it to the compiler relative to the build folder, so worktrees whose build
    # folders sit at the same place inside them (default local\build\<preset>, or a relative -BuildDir) share entries.
    # Only for a build folder inside this tree: then the relative paths still start at the repository root (log lines
    # strip the leading ..\ steps). A build folder elsewhere keeps absolute paths and hits only its own entries.
    $settings = @("cache_dir=$((Join-Path $Local 'cache\ccache').Replace('\', '/'))", 'max_size=20G', 'hash_dir=false')
    $root = $Repo.TrimEnd('\') + '\'
    if ($buildDir.StartsWith($root, [StringComparison]::OrdinalIgnoreCase)) { $settings += "base_dir=$($Repo.TrimEnd('\').Replace('\', '/'))" }
    return (@($exe.Replace('\', '/')) + $settings) -join ';'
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
    if ($Action -in 'all', 'configure') {
        $configureArgs = @('--preset', $Preset, '-B', $dir)
        if (-not $env:CI) {
            # Own vcpkg buildtrees/packages per build folder: the shared ones hold vcpkg-running.lock, which made
            # parallel configures of several agents wait minutes for each other; finished ports still come from the
            # shared binary cache. Short paths (local\vt\<hash>): inside a deep build folder, port builds
            # can exceed MAX_PATH. CI runs one build per machine and keeps vcpkg's default.
            $sha = [Security.Cryptography.SHA256]::Create()
            $hash = -join ($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($dir.ToLowerInvariant()))[0..3] | ForEach-Object { $_.ToString('x2') })
            $configureArgs += "-DVCPKG_INSTALL_OPTIONS=--x-buildtrees-root=$Local\vt\$hash;--x-packages-root=$Local\vp\$hash"
        }
        $launcher = Get-CompilerLauncher $dir
        if ($launcher) { $configureArgs += "-DCMAKE_CXX_COMPILER_LAUNCHER=$launcher" }
        elseif ($null -ne $launcher) { $configureArgs += '-UCMAKE_CXX_COMPILER_LAUNCHER' }
        Write-Verbose "compiler launcher: $launcher"
        Invoke-Step cmake $configureArgs
    }
    if ($Action -in 'build', 'test' -and -not (Test-Path (Join-Path $dir 'CMakeCache.txt'))) {
        throw "'$dir' is not configured yet: run '.\build.ps1 configure' (or no action, which configures first) with the same -Preset/-BuildDir"
    }
    if ($Action -in 'all', 'build') { Invoke-Step cmake @('--build', $dir) }
    if ($Action -in 'all', 'test') {
        $ctestArgs = @('--test-dir', $dir, '--output-on-failure', '--no-tests=error')
        if ($Shuffle) { $ctestArgs += '--schedule-random'; $env:OPENA4_TEST_SHUFFLE = '1' }
        if ($Repeat -gt 1) { $ctestArgs += "--repeat", "until-fail:$Repeat" }
        if ($TestRegex) { $ctestArgs += '-R', $TestRegex }
        $run = $true
        if ($Changed) {
            $selection = Join-Path $dir 'affected-tests.txt'
            $py = 'python'; $pyArgs = @('-I')
            if (Get-Command py -ErrorAction SilentlyContinue) { $py = 'py'; $pyArgs = @('-3', '-I') }
            $pyArgs += @((Join-Path $Repo 'scripts\ci\affected_tests.py'), '--source-dir', $Repo, '--build-dir', $dir,
                '--ctest', (Get-Command ctest).Source, '--base', $Base, '--out', $selection)
            & $py @pyArgs
            switch ($LASTEXITCODE) {
                0 { $ctestArgs += '-I', $selection }
                10 { }  # the full suite
                11 { $run = $false }
                default { throw "scripts\ci\affected_tests.py failed with exit code $LASTEXITCODE" }
            }
        }
        if ($run) {
            # #448: tests never open a real audio device (CMake sets the same per test; this covers ctest started here)
            $env:SDL_AUDIO_DRIVER = 'dummy'; $env:SDL_AUDIODRIVER = 'dummy'; $env:OA4_MUTE = '1'
            # #453: and no window on the desktop (offscreen video driver, hidden windows)
            $env:SDL_VIDEO_DRIVER = 'offscreen'; $env:SDL_VIDEODRIVER = 'offscreen'; $env:OA4_HIDE_WINDOWS = '1'
            try { Invoke-Step ctest $ctestArgs } finally { if ($Shuffle) { Remove-Item env:OPENA4_TEST_SHUFFLE -ErrorAction SilentlyContinue } }
        }
    }
    Write-Host "done: $Action ($Preset)"
} finally {
    Pop-Location
    if ($PidFile) { Remove-Item $PidFile -ErrorAction SilentlyContinue }
}
