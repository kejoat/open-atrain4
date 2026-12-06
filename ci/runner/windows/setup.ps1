<#
.SYNOPSIS
    Sets up (or removes) the OpenA4 Windows CI runner on a dedicated Windows 11 VM. See README.md next to this file.

.DESCRIPTION
    Run in an elevated Windows PowerShell from a copy of this folder. Safe to run again (it updates what is there).
      .\setup.ps1              install the build tools, the runner and the two scheduled tasks, the firewall rules
      .\setup.ps1 -SetToken    store the fine-grained PAT (asks for it, nothing is shown on screen)
      .\setup.ps1 -Uninstall   remove tasks, firewall rules, user and C:\opena4-ci (the build tools stay)
    Layout: C:\opena4-ci\bin (scripts), runner-template (GitHub runner), jobs\current (fresh folder per job),
    cache\sccache + cache\local (vcpkg and its caches, kept between jobs), secrets\token (SYSTEM/Administrators
    only), logs. Jobs run as the local standard user opena4ci, which cannot read the token.
#>
#Requires -RunAsAdministrator
[CmdletBinding(DefaultParameterSetName = 'Install')]
param(
    [Parameter(ParameterSetName = 'Token')][switch]$SetToken,
    [Parameter(ParameterSetName = 'Uninstall')][switch]$Uninstall,
    [string]$Root = 'C:\opena4-ci',
    # Firewall: the VM may reach these LAN addresses (router, DNS servers), nothing else in private address ranges
    [string]$Gateway = '10.0.0.1',
    [string[]]$DnsServers = @('10.0.0.53', '10.0.0.54', '10.0.0.1')
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

$JobUser = 'opena4ci'
$LoopTask = 'OpenA4 Runner Loop'
$JobTask = 'OpenA4 Runner Job'
$FirewallGroup = 'OpenA4 CI runner'
$SidSystem = 'S-1-5-18'
$SidAdmins = 'S-1-5-32-544'
$SidUsers = 'S-1-5-32-545'
# sccache: pinned release, same as ci/runner/Dockerfile (update version and hash together)
$SccacheVersion = '0.20.1'
$SccacheSha256 = 'ca500a01139e9af8d5f5a5e69b6a0dd941ed79ed3399a91cc35bba484fe732fa'
# Same Build Tools components as docs/building.md (the C++ workload brings MSVC, Windows SDK, CMake, Ninja, ASan)
$VsOverride = '--wait --passive --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended ' +
    '--add Microsoft.VisualStudio.Component.VC.ASAN --add Microsoft.VisualStudio.Component.VC.Llvm.Clang ' +
    '--add Microsoft.VisualStudio.Component.VC.Llvm.ClangToolset'

function Get-Sid([string]$Name) { (New-Object Security.Principal.NTAccount($Name)).Translate([Security.Principal.SecurityIdentifier]).Value }

# Replaces the ACL of a folder (no inheritance from above): $Rights maps SID -> FileSystemRights
function Set-FolderAcl([string]$Path, [hashtable]$Rights) {
    New-Item -ItemType Directory -Force $Path | Out-Null
    $acl = New-Object Security.AccessControl.DirectorySecurity
    $acl.SetAccessRuleProtection($true, $false)
    $acl.SetOwner((New-Object Security.Principal.SecurityIdentifier $SidAdmins))
    foreach ($sid in $Rights.Keys) {
        $rule = New-Object Security.AccessControl.FileSystemAccessRule(
            (New-Object Security.Principal.SecurityIdentifier $sid), $Rights[$sid], 'ContainerInherit,ObjectInherit', 'None', 'Allow')
        $acl.AddAccessRule($rule)
    }
    Set-Acl -Path $Path -AclObject $acl
}

function Install-WingetPackage([string]$Id, [string[]]$Extra) {
    & winget list --id $Id -e --accept-source-agreements | Out-Null
    if ($LASTEXITCODE -eq 0) { Write-Host "$Id is installed"; return }
    Write-Host "installing $Id (this can take a while)"
    & winget install --id $Id -e --accept-source-agreements --accept-package-agreements @Extra
    if ($LASTEXITCODE -ne 0) { throw "winget install $Id failed ($LASTEXITCODE)" }
}

function New-Password {
    $bytes = New-Object byte[] 24
    [Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($bytes)
    return [Convert]::ToBase64String($bytes) + 'aA1!'   # meets any complexity rule
}

# "Log on as a batch job" for the job user (needed by a scheduled task with a stored password)
function Grant-BatchLogon([string]$Sid) {
    $tmp = Join-Path $env:TEMP 'opena4-secpol'
    New-Item -ItemType Directory -Force $tmp | Out-Null
    try {
        & secedit /export /cfg "$tmp\current.inf" /areas USER_RIGHTS | Out-Null
        $line = Get-Content "$tmp\current.inf" | Where-Object { $_ -like 'SeBatchLogonRight*' }
        if ($line -and $line -match [regex]::Escape("*$Sid")) { return }
        $new = if ($line) { "$line,*$Sid" } else { "SeBatchLogonRight = *$Sid" }
        @('[Unicode]', 'Unicode=yes', '[Version]', 'signature="$CHICAGO$"', 'Revision=1', '[Privilege Rights]', $new) |
            Set-Content "$tmp\new.inf" -Encoding Unicode
        & secedit /configure /db "$tmp\new.sdb" /cfg "$tmp\new.inf" /areas USER_RIGHTS | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "secedit failed ($LASTEXITCODE)" }
    } finally { Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue }
}

# Windows Firewall: a block rule always wins over an allow rule, so the allowed addresses are cut out of the blocked
# private ranges (10.0.0.0/8 minus gateway and DNS servers = several from-to ranges).
function ConvertTo-Number([string]$Ip) { $b = [Net.IPAddress]::Parse($Ip).GetAddressBytes(); [Array]::Reverse($b); [int64][BitConverter]::ToUInt32($b, 0) }
function ConvertTo-Ip([int64]$N) { $b = [BitConverter]::GetBytes([uint32]$N); [Array]::Reverse($b); (New-Object Net.IPAddress(, $b)).ToString() }
function Get-BlockRanges([string[]]$Cidrs, [string[]]$Allowed) {
    $allow = $Allowed | ForEach-Object { ConvertTo-Number $_ } | Sort-Object -Unique
    foreach ($cidr in $Cidrs) {
        $net, $bits = $cidr -split '/'
        $start = ConvertTo-Number $net
        $end = $start + [Math]::Pow(2, 32 - [int]$bits) - 1
        $cur = $start
        foreach ($a in $allow) {
            if ($a -lt $start -or $a -gt $end) { continue }
            if ($a -gt $cur) { if ($a - 1 -eq $cur) { ConvertTo-Ip $cur } else { '{0}-{1}' -f (ConvertTo-Ip $cur), (ConvertTo-Ip ($a - 1)) } }
            $cur = $a + 1
        }
        if ($cur -le $end) { if ($cur -eq $end) { ConvertTo-Ip $cur } else { '{0}-{1}' -f (ConvertTo-Ip $cur), (ConvertTo-Ip $end) } }
    }
}

# Machine PATH via the registry: [Environment]::SetEnvironmentVariable would turn it into REG_SZ and break the
# %SystemRoot% entries.
$EnvKey = 'HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager\Environment'
function Get-MachinePath { (Get-Item $EnvKey).GetValue('Path', '', 'DoNotExpandEnvironmentNames') -split ';' | Where-Object { $_ } }
function Set-MachinePath([string[]]$Parts) { Set-ItemProperty -Path $EnvKey -Name Path -Value ($Parts -join ';') -Type ExpandString }

function Remove-Everything {
    foreach ($t in $LoopTask, $JobTask) {
        if (Get-ScheduledTask -TaskName $t -ErrorAction SilentlyContinue) {
            Stop-ScheduledTask -TaskName $t -ErrorAction SilentlyContinue
            Unregister-ScheduledTask -TaskName $t -Confirm:$false
            Write-Host "removed task $t"
        }
    }
    Get-Process -IncludeUserName -ErrorAction SilentlyContinue |
        Where-Object { $_.UserName -and ($_.UserName -split '\\')[-1] -eq $JobUser } | Stop-Process -Force -ErrorAction SilentlyContinue
    Get-NetFirewallRule -Group $FirewallGroup -ErrorAction SilentlyContinue | Remove-NetFirewallRule
    if (Get-LocalUser -Name $JobUser -ErrorAction SilentlyContinue) {
        $sid = Get-Sid $JobUser
        Remove-LocalUser -Name $JobUser
        Get-CimInstance Win32_UserProfile | Where-Object { $_.SID -eq $sid } | Remove-CimInstance
        Write-Host "removed user $JobUser and its profile"
    }
    $tools = Join-Path $Root 'tools'
    Set-MachinePath @(Get-MachinePath | Where-Object { $_ -ne $tools })
    Remove-MpPreference -ExclusionPath $Root -ErrorAction SilentlyContinue
    if (Test-Path $Root) { cmd /c "rd /s /q `"$Root`""; Write-Host "removed $Root (token, caches, runner)" }
    Write-Host 'Done. Also delete the token on GitHub (Settings > Developer settings > Fine-grained tokens).'
}

if ($Uninstall) { Remove-Everything; return }

if ($SetToken) {
    $secrets = Join-Path $Root 'secrets'
    Set-FolderAcl $secrets @{ $SidSystem = 'FullControl'; $SidAdmins = 'FullControl' }
    $secure = Read-Host 'Paste the GitHub token (github_pat_...) and press Enter (nothing is shown)' -AsSecureString
    $plain = [Runtime.InteropServices.Marshal]::PtrToStringBSTR([Runtime.InteropServices.Marshal]::SecureStringToBSTR($secure))
    $plain = $plain.Trim()
    if ($plain -notmatch '^(github_pat_|ghp_)\w+$') { throw 'that does not look like a GitHub token (it starts with github_pat_)' }
    $file = Join-Path $secrets 'token'
    [IO.File]::WriteAllText($file, $plain)
    $plain = $null
    # the new file inherits the folder ACL: SYSTEM and Administrators only
    Write-Host "token stored in $file (readable by SYSTEM and Administrators only)"
    return
}

# ---- 1. software ------------------------------------------------------------------------------------------------------
if (-not (Get-Command winget -ErrorAction SilentlyContinue)) { throw 'winget is missing: install "App Installer" from the Microsoft Store first (README.md)' }
Install-WingetPackage 'Microsoft.VisualStudio.BuildTools' @('--override', $VsOverride)
Install-WingetPackage 'Git.Git' @('--scope', 'machine', '--silent')
Install-WingetPackage 'Microsoft.PowerShell' @('--scope', 'machine', '--silent')   # the CI steps use "shell: pwsh"
Install-WingetPackage 'Python.Python.3.12' @('--scope', 'machine', '--silent')
# Long paths (vcpkg build trees are deep)
Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\FileSystem' -Name LongPathsEnabled -Value 1 -Type DWord

# ---- 2. folders, user, permissions -------------------------------------------------------------------------------------
$password = New-Password
$secure = ConvertTo-SecureString $password -AsPlainText -Force
if (Get-LocalUser -Name $JobUser -ErrorAction SilentlyContinue) {
    Set-LocalUser -Name $JobUser -Password $secure -PasswordNeverExpires $true
} else {
    New-LocalUser -Name $JobUser -Password $secure -PasswordNeverExpires -UserMayNotChangePassword `
        -Description 'Runs the OpenA4 CI jobs (standard user)' | Out-Null
}
$usersGroup = Get-LocalGroup -SID $SidUsers
if (-not (Get-LocalGroupMember -Group $usersGroup | Where-Object { $_.Name -like "*\$JobUser" })) { Add-LocalGroupMember -Group $usersGroup -Member $JobUser }
$jobSid = Get-Sid $JobUser
Grant-BatchLogon $jobSid

Set-FolderAcl $Root @{ $SidSystem = 'FullControl'; $SidAdmins = 'FullControl'; $jobSid = 'ReadAndExecute' }
Set-FolderAcl (Join-Path $Root 'secrets') @{ $SidSystem = 'FullControl'; $SidAdmins = 'FullControl' }
Set-FolderAcl (Join-Path $Root 'logs') @{ $SidSystem = 'FullControl'; $SidAdmins = 'FullControl'; $jobSid = 'ReadAndExecute' }
Set-FolderAcl (Join-Path $Root 'jobs') @{ $SidSystem = 'FullControl'; $SidAdmins = 'FullControl'; $jobSid = 'Modify' }
Set-FolderAcl (Join-Path $Root 'cache') @{ $SidSystem = 'FullControl'; $SidAdmins = 'FullControl'; $jobSid = 'Modify' }
foreach ($d in 'bin', 'tools', 'downloads', 'cache\sccache', 'cache\local') { New-Item -ItemType Directory -Force (Join-Path $Root $d) | Out-Null }
Copy-Item (Join-Path $PSScriptRoot '*.ps1') (Join-Path $Root 'bin') -Force

# Builds write many small files: without this exclusion Defender's real-time scan slows them down several times.
Add-MpPreference -ExclusionPath $Root

# ---- 3. sccache and the GitHub runner ----------------------------------------------------------------------------------
$sccache = Join-Path $Root 'tools\sccache.exe'
if (-not (Test-Path $sccache) -or ((& $sccache --version) -notmatch [regex]::Escape($SccacheVersion))) {
    $name = "sccache-v$SccacheVersion-x86_64-pc-windows-msvc"
    $zip = Join-Path $Root "downloads\$name.zip"
    Invoke-WebRequest -UseBasicParsing "https://github.com/mozilla/sccache/releases/download/v$SccacheVersion/$name.zip" -OutFile $zip
    if ((Get-FileHash $zip -Algorithm SHA256).Hash -ne $SccacheSha256) { Remove-Item $zip; throw "SHA-256 mismatch for $name.zip" }
    Expand-Archive $zip -DestinationPath (Join-Path $Root 'downloads') -Force
    Copy-Item (Join-Path $Root "downloads\$name\sccache.exe") $sccache -Force
    Remove-Item $zip, (Join-Path $Root "downloads\$name") -Recurse -Force
}
$tools = Join-Path $Root 'tools'
$machinePath = @(Get-MachinePath)
if ($machinePath -notcontains $tools) { Set-MachinePath ($machinePath + $tools) }
& (Join-Path $Root 'bin\update-runner.ps1') -Root $Root -IfOutdated

# ---- 4. firewall: internet yes, home network no ----------------------------------------------------------------------
Set-NetFirewallProfile -All -Enabled True
Get-NetFirewallRule -Group $FirewallGroup -ErrorAction SilentlyContinue | Remove-NetFirewallRule
$allowed = @($Gateway) + $DnsServers
$ranges = @(Get-BlockRanges @('10.0.0.0/8', '172.16.0.0/12', '192.168.0.0/16', '169.254.0.0/16', '100.64.0.0/10') $allowed)
New-NetFirewallRule -Group $FirewallGroup -DisplayName 'OpenA4 CI: block home network (IPv4)' -Direction Outbound `
    -Action Block -RemoteAddress $ranges -Profile Any | Out-Null
New-NetFirewallRule -Group $FirewallGroup -DisplayName 'OpenA4 CI: block home network (IPv6)' -Direction Outbound `
    -Action Block -RemoteAddress 'fc00::/7' -Profile Any | Out-Null
Write-Host "firewall: blocked $($ranges -join ', '); allowed $($allowed -join ', ')"

# ---- 5. scheduled tasks -----------------------------------------------------------------------------------------------
$ps = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
$settings = New-ScheduledTaskSettingsSet -ExecutionTimeLimit ([TimeSpan]::Zero) -MultipleInstances IgnoreNew `
    -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -StartWhenAvailable `
    -RestartCount 999 -RestartInterval (New-TimeSpan -Minutes 1)
$jobAction = New-ScheduledTaskAction -Execute $ps -Argument "-NoProfile -ExecutionPolicy Bypass -File `"$Root\bin\runner-job.ps1`" -Root `"$Root`""
$jobSettings = New-ScheduledTaskSettingsSet -ExecutionTimeLimit ([TimeSpan]::Zero) -MultipleInstances IgnoreNew `
    -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
# The password only lives in the task store (Windows keeps it encrypted); nobody needs to know it.
Register-ScheduledTask -TaskName $JobTask -Action $jobAction -Settings $jobSettings -User "$env:COMPUTERNAME\$JobUser" `
    -Password $password -RunLevel Limited -Description 'One OpenA4 CI job as opena4ci (started by OpenA4 Runner Loop)' -Force | Out-Null
$password = $null
$loopAction = New-ScheduledTaskAction -Execute $ps -Argument "-NoProfile -ExecutionPolicy Bypass -File `"$Root\bin\runner-loop.ps1`" -Root `"$Root`""
$loopPrincipal = New-ScheduledTaskPrincipal -UserId 'SYSTEM' -LogonType ServiceAccount -RunLevel Highest
Register-ScheduledTask -TaskName $LoopTask -Action $loopAction -Settings $settings -Principal $loopPrincipal `
    -Trigger (New-ScheduledTaskTrigger -AtStartup) -Description 'Registers ephemeral GitHub runners for OpenA4, one job at a time' -Force | Out-Null

Write-Host ''
Write-Host 'Setup done. Next (README.md): .\setup.ps1 -SetToken, then restart the VM.'
