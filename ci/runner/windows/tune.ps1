<#
.SYNOPSIS
    Tunes Windows Server 2025 (Desktop Experience) as a headless build machine for the OpenA4 CI runner. Called by
    setup.ps1; safe to run again. See README.md, "What setup.ps1 changes in Windows".

.DESCRIPTION
    Keeps: Remote Desktop, OpenSSH Server, Windows Update, Microsoft Defender.
    Changes: computer name, time zone, power plan (no sleep), Windows Update policy (download automatically, install
    in the daily maintenance), telemetry to the minimum, Windows Error Reporting without dialogs (a crashing test must
    not hang a job), services and Windows parts a build machine does not need, scheduled defrag off (virtual disk on
    ZFS; TRIM still happens on every delete), no last-access time stamps, Server Manager not at logon.
    Returns $true when a restart is needed (new computer name, removed Windows features).
#>
#Requires -RunAsAdministrator
[CmdletBinding()]
param(
    [string]$ComputerName = 'opena4win',
    [string]$TimeZone = 'W. Europe Standard Time'   # Europe/Vienna
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$restart = $false

function Set-Reg([string]$Path, [string]$Name, $Value, [string]$Type = 'DWord') {
    if (-not (Test-Path $Path)) { New-Item -Path $Path -Force | Out-Null }
    Set-ItemProperty -Path $Path -Name $Name -Value $Value -Type $Type
}

# ---- name, time zone ---------------------------------------------------------------------------------------------------
if ($env:COMPUTERNAME -ne $ComputerName) {
    Rename-Computer -NewName $ComputerName -Force
    Write-Host "computer name: $env:COMPUTERNAME -> $ComputerName (after the restart)"
    $restart = $true
}
if ((Get-TimeZone).Id -ne $TimeZone) { Set-TimeZone -Id $TimeZone; Write-Host "time zone: $TimeZone" }

# ---- power: Ultimate Performance (High Performance if missing), never sleep ---------------------------------------------
$ultimate = 'e9a42b02-d5df-448d-aa00-03f14749eb61'
$scheme = (& powercfg /list) | Where-Object { $_ -match 'Ultimate Performance' } |
    ForEach-Object { if ($_ -match '([0-9a-f-]{36})') { $Matches[1] } } | Select-Object -First 1
if (-not $scheme) {
    $out = & powercfg /duplicatescheme $ultimate 2>$null
    if ($LASTEXITCODE -eq 0 -and "$out" -match '([0-9a-f-]{36})') { $scheme = $Matches[1] }
}
if (-not $scheme) { $scheme = '8c5e7fda-e8bf-4a96-9a85-cf2e3a9fd2a0' }   # High Performance
& powercfg /setactive $scheme
foreach ($t in 'standby-timeout-ac', 'hibernate-timeout-ac', 'monitor-timeout-ac', 'disk-timeout-ac') { & powercfg /change $t 0 }
& powercfg /hibernate off
$active = "$(& powercfg /getactivescheme)".Trim()
Write-Host "power plan: $active; no sleep, hibernate off"

# ---- Windows Update: download automatically, install + restart in the daily maintenance (daily-update.ps1) --------------
# AUOptions 3 = download automatically, install when told: Windows never restarts in the middle of a CI job by itself.
$au = 'HKLM:\SOFTWARE\Policies\Microsoft\Windows\WindowsUpdate\AU'
Set-Reg $au NoAutoUpdate 0
Set-Reg $au AUOptions 3
Set-Reg $au NoAutoRebootWithLoggedOnUsers 1
Set-Reg 'HKLM:\SOFTWARE\Policies\Microsoft\Windows\WindowsUpdate' SetAutoRestartNotificationDisable 1
Set-Service wuauserv -StartupType Manual   # trigger-started, as by default
# Microsoft Update: also updates for other Microsoft products (Visual Studio Build Tools, PowerShell 7, .NET)
try {
    $sm = New-Object -ComObject Microsoft.Update.ServiceManager
    if (-not ($sm.Services | Where-Object { $_.ServiceID -eq '7971f918-a847-4430-9279-4a52d1efe18d' })) {
        $sm.AddService2('7971f918-a847-4430-9279-4a52d1efe18d', 7, '') | Out-Null
        Write-Host 'Microsoft Update registered (updates for Visual Studio, PowerShell, .NET)'
    }
} catch { Write-Warning "could not register Microsoft Update: $($_.Exception.Message) (daily-update.ps1 retries)" }

# ---- telemetry minimum, no error dialogs, no Server Manager at logon -----------------------------------------------------
Set-Reg 'HKLM:\SOFTWARE\Policies\Microsoft\Windows\DataCollection' AllowTelemetry 0   # "Security" (Server/Enterprise)
Set-Reg 'HKLM:\SOFTWARE\Policies\Microsoft\Windows\DataCollection' DisableOneSettingsDownloads 1
Set-Reg 'HKLM:\SOFTWARE\Microsoft\Windows\Windows Error Reporting' DontShowUI 1
Set-Reg 'HKLM:\SOFTWARE\Policies\Microsoft\Windows\Windows Error Reporting' DontShowUI 1
Set-Reg 'HKLM:\SOFTWARE\Microsoft\ServerManager' DoNotOpenServerManagerAtLogon 1
Set-Reg 'HKLM:\SOFTWARE\Policies\Microsoft\Windows\CloudContent' DisableWindowsConsumerFeatures 1
Get-ScheduledTask -TaskPath '\Microsoft\Windows\Server Manager\' -TaskName 'ServerManager' -ErrorAction SilentlyContinue |
    Disable-ScheduledTask | Out-Null

# ---- services a headless build machine does not need --------------------------------------------------------------------
# Kept on purpose: TermService (RDP), sshd, wuauserv/UsoSvc (updates), WinDefend, Audiosrv (SDL audio tests), WerSvc
# (crash dumps; its dialogs are off above).
$services = [ordered]@{
    Spooler = 'Print Spooler'; DiagTrack = 'telemetry'; dmwappushservice = 'telemetry push'; lfsvc = 'geolocation'
    MapsBroker = 'offline maps'; XblAuthManager = 'Xbox'; XblGameSave = 'Xbox'; WSearch = 'search indexer'
    stisvc = 'scanners/cameras'; wisvc = 'Insider program'; RemoteRegistry = 'remote registry'
    PcaSvc = 'program compatibility pop-ups (installer smoke test)'
}
foreach ($name in $services.Keys) {
    $svc = Get-Service -Name $name -ErrorAction SilentlyContinue
    if (-not $svc -or $svc.StartType -eq 'Disabled') { continue }
    Stop-Service -Name $name -Force -ErrorAction SilentlyContinue
    Set-Service -Name $name -StartupType Disabled
    Write-Host "service disabled: $name ($($services[$name]))"
}

# ---- Windows parts a build machine does not need ------------------------------------------------------------------------
foreach ($f in 'WindowsAdminCenterSetup', 'XPS-Viewer', 'Wireless-Networking') {
    $feature = Get-WindowsFeature -Name $f -ErrorAction SilentlyContinue
    if ($feature -and $feature.Installed) {
        $r = Uninstall-WindowsFeature -Name $f
        if ($r.RestartNeeded -eq 'Yes') { $restart = $true }
        Write-Host "feature removed: $f"
    }
}
$caps = 'App.StepsRecorder', 'Browser.InternetExplorer', 'MathRecognizer', 'Media.WindowsMediaPlayer', 'XPS.Viewer',
    'AzureArcSetup', 'Language.Handwriting', 'Language.Speech', 'Language.TextToSpeech'
$installed = Get-WindowsCapability -Online | Where-Object { $_.State -eq 'Installed' }
foreach ($c in $caps) {
    foreach ($cap in ($installed | Where-Object { $_.Name -like "$c~*" })) {
        $r = Remove-WindowsCapability -Online -Name $cap.Name
        if ($r.RestartNeeded) { $restart = $true }
        Write-Host "capability removed: $($cap.Name)"
    }
}
foreach ($app in 'Microsoft.WindowsFeedbackHub') {
    Get-AppxPackage -AllUsers -Name $app | Remove-AppxPackage -AllUsers -ErrorAction SilentlyContinue
    Get-AppxProvisionedPackage -Online | Where-Object { $_.DisplayName -eq $app } | Remove-AppxProvisionedPackage -Online | Out-Null
}

# ---- disk -------------------------------------------------------------------------------------------------------------
# The disk is a ZFS zvol that Windows sees as an unknown hard disk: the weekly "optimize" would defragment it (pointless
# on copy-on-write storage, grows snapshots). TRIM on every delete stays on (DisableDeleteNotify = 0).
Get-ScheduledTask -TaskPath '\Microsoft\Windows\Defrag\' -TaskName 'ScheduledDefrag' -ErrorAction SilentlyContinue |
    Disable-ScheduledTask | Out-Null
& fsutil behavior set disablelastaccess 1 | Out-Null   # builds read many files; no write per read
& fsutil behavior set disabledeletenotify 0 | Out-Null

if ($restart) { Write-Host 'tuning: a restart is needed to finish' }
return $restart
