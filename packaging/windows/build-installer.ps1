<#
.SYNOPSIS
    Builds the OpenA4 Windows installer (Inno Setup, ADR 0018) from a configured and built release build folder.

.DESCRIPTION
    1. cmake --install <BuildDir> into <OutDir>\stage (programs, MSVC runtime, licences, notices; never game data)
    2. the version from "openA4.exe --version" (the CMake project version, the one place it is set)
    3. the program icon (packaging\icon\make_icons.py)
    4. ISCC packaging\windows\openA4.iss -> <OutDir>\OpenA4-<version>-setup-x64.exe

    Inno Setup 7 is looked up in -Iscc, $env:OPENA4_ISCC, local\tools\innosetup-*\ISCC.exe (main working tree) and
    Program Files. Nothing is published: the installer stays in <OutDir> (docs/building.md "Release packages").

.EXAMPLE
    .\build.ps1 configure -Preset windows-release -BuildDir local\build\windows-release
    .\build.ps1 build -Preset windows-release -BuildDir local\build\windows-release
    .\packaging\windows\build-installer.ps1 -BuildDir local\build\windows-release -Verbose
#>
[CmdletBinding()]
param(
    [string]$BuildDir = 'local\build\windows-release',
    [string]$OutDir = 'local\package\windows',
    [string]$Iscc
)
$ErrorActionPreference = 'Stop'
$Repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path

function Resolve-RepoPath([string]$path) {
    if ([IO.Path]::IsPathRooted($path)) { return [IO.Path]::GetFullPath($path) }
    return [IO.Path]::GetFullPath((Join-Path $Repo $path))
}

function Find-Iscc {
    if ($Iscc) { return $Iscc }
    if ($env:OPENA4_ISCC) { return $env:OPENA4_ISCC }
    # Tools live in the main working tree's local\ (also when building from a git worktree)
    $common = & git -C $Repo rev-parse --path-format=absolute --git-common-dir 2>$null
    $locals = @(Join-Path $Repo 'local')
    if ($LASTEXITCODE -eq 0 -and $common) { $locals += Join-Path (Split-Path -Parent ([string]$common).Trim()) 'local' }
    foreach ($l in $locals) {
        $found = Get-ChildItem -Path (Join-Path $l 'tools') -Filter 'innosetup-*' -Directory -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending | ForEach-Object { Join-Path $_.FullName 'ISCC.exe' } |
            Where-Object { Test-Path $_ } | Select-Object -First 1
        if ($found) { return $found }
    }
    foreach ($pf in @(${env:ProgramFiles}, ${env:ProgramFiles(x86)})) {
        $candidate = Join-Path $pf 'Inno Setup 7\ISCC.exe'
        if ($pf -and (Test-Path $candidate)) { return $candidate }
    }
    throw 'Inno Setup 7 (ISCC.exe) not found: install it (docs/building.md "Release packages") or pass -Iscc'
}

function Find-Python {
    foreach ($candidate in @(@('py', '-3', '-I'), @('python3', '-I'), @('python', '-I'))) {
        if (Get-Command $candidate[0] -ErrorAction SilentlyContinue) { return , $candidate }
    }
    throw 'Python 3 not found (needed for packaging\icon\make_icons.py)'
}

$build = Resolve-RepoPath $BuildDir
$out = Resolve-RepoPath $OutDir
$stage = Join-Path $out 'stage'
if (-not (Test-Path (Join-Path $build 'CMakeCache.txt'))) { throw "no configured build in $build (configure and build windows-release first)" }

# The cmake that configured the build (Visual Studio's copy is not on PATH outside a developer shell)
$cmake = (Select-String -Path (Join-Path $build 'CMakeCache.txt') -Pattern '^CMAKE_COMMAND:INTERNAL=(.+)$' |
    Select-Object -First 1).Matches.Groups[1].Value
if (-not $cmake -or -not (Test-Path $cmake)) { $cmake = 'cmake' }
Write-Verbose "staging $build -> $stage ($cmake)"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
& $cmake --install $build --prefix $stage
if ($LASTEXITCODE -ne 0) { throw "cmake --install failed ($LASTEXITCODE)" }
$exe = Join-Path $stage 'bin\openA4.exe'
if (-not (Test-Path $exe)) { throw "the install step did not produce $exe" }
$licences = @(Get-ChildItem (Join-Path $stage 'share\doc\OpenA4\licenses') -Filter '*.txt' -ErrorAction SilentlyContinue)
if ($licences.Count -eq 0) { throw 'the install step copied no third-party licence texts (vcpkg build?)' }
Write-Verbose "$($licences.Count) third-party licence texts"

# The version comes from the program itself, so it can never disagree with CMakeLists.txt
$versionLine = (& $exe --version | Out-String).Trim()
if ($versionLine -notmatch '^OpenA4 (\d+\.\d+\.\d+)$') { throw "unexpected output of openA4.exe --version: '$versionLine'" }
$version = $Matches[1]
Write-Host "OpenA4 $version"

$icon = Join-Path $out 'openA4.ico'
$py = Find-Python
& $py[0] @($py[1..($py.Count - 1)]) (Join-Path $Repo 'packaging\icon\make_icons.py') --ico $icon
if ($LASTEXITCODE -ne 0) { throw "make_icons.py failed ($LASTEXITCODE)" }

$isccExe = Find-Iscc
Write-Verbose "ISCC: $isccExe"
& $isccExe -q "/DAppVersion=$version" "/DStageDir=$stage" "/DOutputDir=$out" "/DIconFile=$icon" (Join-Path $PSScriptRoot 'openA4.iss')
if ($LASTEXITCODE -ne 0) { throw "ISCC failed ($LASTEXITCODE)" }
$setup = Join-Path $out "OpenA4-$version-setup-x64.exe"
if (-not (Test-Path $setup)) { throw "ISCC did not write $setup" }
Write-Host "installer: $setup ($([math]::Round((Get-Item $setup).Length / 1MB, 1)) MB)"
