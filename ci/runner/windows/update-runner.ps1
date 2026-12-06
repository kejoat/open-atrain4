<#
.SYNOPSIS
    Installs or updates the GitHub Actions runner template in C:\opena4-ci\runner-template (see README.md).

.DESCRIPTION
    Downloads the newest actions/runner release for Windows x64, checks it against the SHA-256 digest GitHub
    publishes for the release asset and unpacks it as the template that runner-loop.ps1 copies for every job.
    Called by setup.ps1 and once a day by runner-loop.ps1 (-IfOutdated): GitHub stops sending jobs to runners that
    are too old.
#>
[CmdletBinding()]
param(
    [string]$Root = 'C:\opena4-ci',
    # Only download when the template is not already the newest release
    [switch]$IfOutdated
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'   # Invoke-WebRequest is very slow with the progress bar in PowerShell 5.1
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

$headers = @{ 'User-Agent' = 'opena4-runner-setup'; 'Accept' = 'application/vnd.github+json' }
$release = Invoke-RestMethod -Uri 'https://api.github.com/repos/actions/runner/releases/latest' -Headers $headers
$version = $release.tag_name.TrimStart('v')
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw "unexpected runner version '$version'" }
$name = "actions-runner-win-x64-$version.zip"
$asset = $release.assets | Where-Object { $_.name -eq $name }
if (-not $asset -or $asset.digest -notmatch '^sha256:([0-9a-f]{64})$') { throw "no SHA-256 digest for $name in the release data" }
$sha256 = $Matches[1]

$template = Join-Path $Root 'runner-template'
$versionFile = Join-Path $template '.opena4-version'
if ($IfOutdated -and (Test-Path $versionFile) -and ((Get-Content $versionFile -Raw).Trim() -eq $version)) {
    Write-Verbose "runner template is current ($version)"
    return
}

$downloads = Join-Path $Root 'downloads'
New-Item -ItemType Directory -Force $downloads | Out-Null
$zip = Join-Path $downloads $name
Write-Host "downloading GitHub Actions runner $version"
Invoke-WebRequest -UseBasicParsing -Uri $asset.browser_download_url -OutFile $zip
$actual = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLowerInvariant()
if ($actual -ne $sha256) { Remove-Item $zip -Force; throw "SHA-256 mismatch for ${name}: expected $sha256, got $actual" }

# Unpack next to the old template and swap, so a half-unpacked template is never used
$new = "$template.new"
if (Test-Path $new) { Remove-Item $new -Recurse -Force }
Expand-Archive -Path $zip -DestinationPath $new
Set-Content -Path (Join-Path $new '.opena4-version') -Value $version -Encoding ASCII
if (Test-Path $template) { Remove-Item $template -Recurse -Force }
Rename-Item $new (Split-Path $template -Leaf)
Remove-Item $zip -Force
Write-Host "runner template: $version"
