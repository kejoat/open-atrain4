# Takes a DOSBox screenshot (Ctrl+F5) and prints the path of the new PNG (in ..\..\capture\).
# Window capture via the screen does not work (OpenGL output is black), DOSBox's own screenshot does.
# The first keystroke after DOSBox gained focus is sometimes lost, so Ctrl+F5 is sent a second time if needed.
param([string]$CopyTo)
$capture = Join-Path $PSScriptRoot "..\..\capture"
$before = Get-ChildItem $capture -Filter *.png -ErrorAction SilentlyContinue | Sort-Object LastWriteTime | Select-Object -Last 1
$n = $null
for ($try = 1; $try -le 2 -and -not $n; $try++) {
    & (Join-Path $PSScriptRoot "keys.ps1") "{CTRL+F5}"
    for ($i = 0; $i -lt 20; $i++) {
        Start-Sleep -Milliseconds 500
        $last = Get-ChildItem $capture -Filter *.png -ErrorAction SilentlyContinue | Sort-Object LastWriteTime | Select-Object -Last 1
        if ($last -and (-not $before -or $last.FullName -ne $before.FullName)) { $n = $last; break }
    }
}
if (-not $n) { Write-Error "no new screenshot in $capture"; exit 1 }
if ($CopyTo) { Copy-Item $n.FullName $CopyTo -Force; $CopyTo } else { $n.FullName }
