<#
Installer for the original game setup (see README.md here). Safe to re-run.

  powershell -ExecutionPolicy Bypass -File original\Install.ps1
  powershell -ExecutionPolicy Bypass -File original\Install.ps1 -NoPatches   # leave _.EXE original

Makes the German CD version of A IV Network$ (Infogrames/Artdink 1995) playable in DOSBox Staging, in this folder
(C:\Repository\game-a4networks\original):
  1. DOSBox Staging (winget, per user) if missing
  2. image\AIV.cue + AIV.bin from the Alcohol image cd\AIV.mds/.mdf (data track + 12 CD-audio tracks)
  3. drive_c\INFOGRAM\A4\ = what the original INSTALL.EXE copies (the CD's \HD folder, byte-identical)
  4. the two floppy-only maps (Como, Vancouver) as C:MAP01/MAP02 (drive C: in the game's map list)
  5. the gameplay patches from tools\a4patch.py (bank always open, no taxes) unless -NoPatches
Existing parts are kept (saves are never touched). Needs Python 3 and 7-Zip (standard software of this PC).
The game media (cd\, floppy\) and everything generated are git-ignored; without cd\ it only warns (exit 0).
#>
param([switch]$NoPatches)
$ErrorActionPreference = "Stop"
$here = $PSScriptRoot

if (-not (Test-Path "$here\cd\AIV.mds")) {
    Write-Warning "CD image not found ($here\cd\AIV.mds/.mdf). Copy your game media to original\cd (and original\floppy), then run again."
    exit 0
}

# Python and 7-Zip
$py = (Get-Command py -ErrorAction SilentlyContinue).Source
$pyArgs = @('-3', '-I')
if (-not $py) { $py = (Get-Command python -ErrorAction SilentlyContinue).Source; $pyArgs = @('-I') }
if (-not $py) { throw "Python 3 not found (software component installs it)" }
$7z = "$env:ProgramFiles\7-Zip\7z.exe"
function Invoke-Py { & $py @pyArgs @args; if ($LASTEXITCODE) { throw "python $args failed ($LASTEXITCODE)" } }

# 1. DOSBox Staging
$dosbox = "$env:LOCALAPPDATA\Programs\DOSBox Staging\dosbox.exe"
if (-not (Test-Path $dosbox)) {
    Write-Host "installing DOSBox Staging (winget)"
    winget install --id DOSBoxStaging.DOSBoxStaging -e --scope user --silent --accept-source-agreements --accept-package-agreements
    if (-not (Test-Path $dosbox)) { throw "DOSBox Staging not found after winget install: $dosbox" }
}
Write-Host "DOSBox Staging: $dosbox"

# 2. CD image for DOSBox
$iso = "$here\image\AIV-track01.iso"
if (-not (Test-Path "$here\image\AIV.cue")) {
    Write-Host "converting cd\AIV.mds/.mdf -> image\AIV.cue/.bin (takes a minute)"
    Invoke-Py "$here\tools\mdf2cue.py" "$here\cd\AIV.mds" "$here\image" AIV | Out-Null
}
Write-Host "CD image: $here\image\AIV.cue"

# 3. game files = the CD's \HD folder (that is all INSTALL.EXE does)
$game = "$here\drive_c\INFOGRAM\A4"
if (-not (Test-Path "$game\_.EXE")) {
    if (-not (Test-Path $7z)) { throw "7-Zip not found: $7z" }
    if (-not (Test-Path $iso)) { Invoke-Py "$here\tools\mdf2cue.py" "$here\cd\AIV.mds" "$here\image" AIV | Out-Null }
    $tmp = Join-Path $env:TEMP "a4-hd-$PID"
    & $7z x -y "-o$tmp" $iso "HD\*" | Out-Null
    if ($LASTEXITCODE) { throw "7-Zip extraction failed" }
    New-Item -ItemType Directory -Force $game | Out-Null
    Copy-Item "$tmp\HD\*" $game -Recurse -Force
    Remove-Item $tmp -Recurse -Force
    Write-Host "installed game files: $game"
} else { Write-Host "game files present: $game" }
if (Test-Path $iso) { Remove-Item $iso }   # only needed for the extraction

# 4. floppy-only maps on drive C: (game: Neues Spiel -> click the drive symbol until C:)
$extra = @(@{ From = 'map01'; To = 'MAP01'; Name = 'COMO' }, @{ From = 'map04'; To = 'MAP02'; Name = 'VANCOUVER' })
foreach ($m in $extra) {
    $src = "$here\floppy\Disk\$($m.From)"; $dst = "$game\$($m.To)"
    if (Test-Path "$dst\AV.DAT") { continue }
    if (-not (Test-Path $src)) { Write-Warning "floppy map missing: $src"; continue }
    New-Item -ItemType Directory -Force $dst | Out-Null
    Get-ChildItem $src -File | ForEach-Object { Copy-Item $_.FullName (Join-Path $dst $_.Name.ToUpper()) }
    Invoke-Py "$here\tools\a4save.py" rename $dst $m.Name | Out-Null
    Remove-Item "$dst\AV.DAT.bak" -ErrorAction SilentlyContinue
    Write-Host "extra map: C:$($m.To) = $($m.Name)"
}

# 5. gameplay patches
if ($NoPatches) { Invoke-Py "$here\tools\a4patch.py" "$game\_.EXE" status }
else { Invoke-Py "$here\tools\a4patch.py" "$game\_.EXE" apply all }

Write-Host "done. Start: $here\A4.cmd   (trainer: python $here\tools\a4trainer.py status)"
