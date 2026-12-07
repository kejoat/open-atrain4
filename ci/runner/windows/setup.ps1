<#
.SYNOPSIS
    Sets up (or removes) the OpenA4 Windows CI runner on a dedicated Windows 11 VM. See README.md next to this file.

.DESCRIPTION
    Run in an elevated Windows PowerShell from a copy of this folder. Safe to run again (it updates what is there).
      .\setup.ps1              install the build tools, the runner, the scheduled tasks (a loop and a job task per instance), the firewall rules
      .\setup.ps1 -SetToken    store the fine-grained PAT (asks for it, nothing is shown on screen)
      .\setup.ps1 -Uninstall   remove tasks, firewall rules, user and C:\opena4-ci (the build tools stay)
    Layout: C:\opena4-ci\bin (scripts), runner-template (GitHub runner), jobs\<N>\current (fresh folder per job of
    instance N), cache\sccache (shared) + cache\local, cache\local2 ... (vcpkg and its caches per instance, kept between
    jobs), secrets\token (SYSTEM/Administrators only), logs. Instance N runs its jobs as its own local standard user
    (opena4ci, opena4ci2 ...), which cannot read the token.
#>
#Requires -RunAsAdministrator
[CmdletBinding(DefaultParameterSetName = 'Install')]
param(
    [Parameter(ParameterSetName = 'Token')][switch]$SetToken,
    [Parameter(ParameterSetName = 'Uninstall')][switch]$Uninstall,
    [string]$Root = 'C:\opena4-ci',
    # Parallel runner instances (each: own user, tasks, job folder, vcpkg cache; sizing in README.md). Instances above
    # this number that an earlier run created are removed. 3 = all Windows jobs of one CI run at the same time.
    [ValidateRange(1, 16)][int]$Instances = 3,
    # Firewall: the VM may reach these LAN addresses (router, DNS servers), nothing else in private address ranges
    [string]$Gateway = '10.0.0.1',
    [string[]]$DnsServers = @('10.0.0.53', '10.0.0.54', '10.0.0.1'),
    # Firewall: SSH and Remote Desktop into the VM are allowed from this network only
    [string]$AdminNetwork = '10.0.0.0/24',
    # Daily maintenance (daily-update.ps1): time of day in the VM's time zone (Europe/Vienna)
    [string]$UpdateTime = '05:30',
    # Skip the Windows tuning (tune.ps1), e.g. on a machine that is not a dedicated CI VM
    [switch]$NoTuning
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

# Instance 1 keeps the plain names of the single-runner kit; instance N gets a number (opena4ci2, "OpenA4 Runner Job 2")
function Get-JobUser([int]$N) { if ($N -eq 1) { 'opena4ci' } else { "opena4ci$N" } }
function Get-LoopTask([int]$N) { if ($N -eq 1) { 'OpenA4 Runner Loop' } else { "OpenA4 Runner Loop $N" } }
function Get-JobTask([int]$N) { if ($N -eq 1) { 'OpenA4 Runner Job' } else { "OpenA4 Runner Job $N" } }
$UpdateTask = 'OpenA4 Daily Update'
$FirewallGroup = 'OpenA4 CI runner'
$SidSystem = 'S-1-5-18'
$SidAdmins = 'S-1-5-32-544'
$SidUsers = 'S-1-5-32-545'
# sccache: pinned release, same as ci/runner/Dockerfile (update version and hash together)
$SccacheVersion = '0.20.1'
$SccacheSha256 = 'ca500a01139e9af8d5f5a5e69b6a0dd941ed79ed3399a91cc35bba484fe732fa'
# Same Build Tools components as docs/building.md (the C++ workload brings MSVC, Windows SDK, CMake, Ninja, ASan)
$VsOverride = '--wait --quiet --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended ' +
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

# Downloads a file and checks it: SHA-256 when the publisher gives one, otherwise a valid Authenticode signature of
# the expected publisher.
function Get-VerifiedFile([string]$Url, [string]$OutFile, [string]$Sha256, [string]$Signer) {
    Invoke-WebRequest -UseBasicParsing -Uri $Url -OutFile $OutFile
    if ($Sha256) {
        $actual = (Get-FileHash $OutFile -Algorithm SHA256).Hash
        if ($actual -ne $Sha256) { Remove-Item $OutFile -Force; throw "SHA-256 mismatch for ${Url}: expected $Sha256, got $actual" }
    }
    if ($Signer) {
        $sig = Get-AuthenticodeSignature $OutFile
        if ($sig.Status -ne 'Valid' -or $sig.SignerCertificate.Subject -notmatch [regex]::Escape($Signer)) {
            Remove-Item $OutFile -Force
            throw "bad signature on ${Url}: $($sig.Status), $($sig.SignerCertificate.Subject)"
        }
    }
}

# Newest release asset of a GitHub repository with the SHA-256 digest GitHub publishes for it
function Get-GitHubAsset([string]$Repo, [string]$Pattern) {
    $release = Invoke-RestMethod -Uri "https://api.github.com/repos/$Repo/releases/latest" -Headers @{ 'User-Agent' = 'opena4-runner-setup' }
    $asset = $release.assets | Where-Object { $_.name -match $Pattern } | Select-Object -First 1
    if (-not $asset -or $asset.digest -notmatch '^sha256:([0-9a-f]{64})$') { throw "no asset matching $Pattern with a SHA-256 digest in $Repo" }
    [pscustomobject]@{ Name = $asset.name; Url = $asset.browser_download_url; Sha256 = $Matches[1].ToUpperInvariant() }
}

function Invoke-Installer([string]$File, [string[]]$Arguments) {
    $p = Start-Process -FilePath $File -ArgumentList $Arguments -Wait -PassThru
    if ($p.ExitCode -notin 0, 3010) { throw "$(Split-Path $File -Leaf) failed (exit code $($p.ExitCode))" }
}

# Installs with winget (source "winget" only; the Store source asks for the region) and falls back to a direct,
# checked download when winget is missing or fails (e.g. a fresh Server without App Installer). $Test says whether
# the tool is already there; $Direct installs it without winget.
function Install-Tool([string]$Name, [string]$Id, [string[]]$WingetArgs, [scriptblock]$Test, [scriptblock]$Direct) {
    if (& $Test) { Write-Host "$Name is installed"; return }
    if (Get-Command winget -ErrorAction SilentlyContinue) {
        Write-Host "installing $Name with winget (this can take a while)"
        & winget install --id $Id -e --source winget --accept-source-agreements --accept-package-agreements --disable-interactivity @WingetArgs
        if ($LASTEXITCODE -eq 0 -and (& $Test)) { return }
        Write-Warning "winget install $Id failed ($LASTEXITCODE); downloading it directly"
    }
    Write-Host "installing $Name from the publisher's download"
    $dl = Join-Path $Root 'downloads'
    New-Item -ItemType Directory -Force $dl | Out-Null
    & $Direct $dl
    if (-not (& $Test)) { throw "$Name is still missing after the installation" }
}

function Test-VsBuildTools {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { return $false }
    $found = & $vswhere -products * -latest -version '[18.0,' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
        Microsoft.VisualStudio.Component.VC.ASAN Microsoft.VisualStudio.Component.VC.Llvm.Clang -property installationPath
    return [bool]$found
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

# Removes the job users (opena4ci, opena4ci2 ...) accepted by $Filter (gets the instance number), with their
# processes and profiles.
function Remove-JobUsers([scriptblock]$Filter) {
    foreach ($u in @(Get-LocalUser | Where-Object { $_.Name -match '^opena4ci\d*$' })) {
        $n = if ($u.Name -eq 'opena4ci') { 1 } else { [int]($u.Name -replace '^opena4ci', '') }
        if (-not (& $Filter $n)) { continue }
        Get-Process -IncludeUserName -ErrorAction SilentlyContinue |
            Where-Object { $_.UserName -and ($_.UserName -split '\\')[-1] -eq $u.Name } | Stop-Process -Force -ErrorAction SilentlyContinue
        $sid = Get-Sid $u.Name
        Remove-LocalUser -Name $u.Name
        Get-CimInstance Win32_UserProfile | Where-Object { $_.SID -eq $sid } | Remove-CimInstance
        Write-Host "removed user $($u.Name) and its profile"
    }
}

function Remove-Everything {
    # all instances (also ones above the current -Instances), found by name
    foreach ($t in @(Get-ScheduledTask -ErrorAction SilentlyContinue | Where-Object { $_.TaskName -like 'OpenA4 Runner *' }) + @(Get-ScheduledTask -TaskName $UpdateTask -ErrorAction SilentlyContinue)) {
        Stop-ScheduledTask -TaskName $t.TaskName -ErrorAction SilentlyContinue
        Unregister-ScheduledTask -TaskName $t.TaskName -Confirm:$false
        Write-Host "removed task $($t.TaskName)"
    }
    Remove-JobUsers { $true }
    Get-NetFirewallRule -Group $FirewallGroup -ErrorAction SilentlyContinue | Remove-NetFirewallRule
    $tools = Join-Path $Root 'tools'
    Set-MachinePath @(Get-MachinePath | Where-Object { $_ -ne $tools })
    Remove-MpPreference -ExclusionPath $Root, (Join-Path $Root 'jobs'), (Join-Path $Root 'cache') -ErrorAction SilentlyContinue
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

# ---- 0. Windows tuning (tune.ps1) -------------------------------------------------------------------------------------
$restartNeeded = $false
if (-not $NoTuning) { $restartNeeded = [bool](& (Join-Path $PSScriptRoot 'tune.ps1') | Select-Object -Last 1) }

# ---- 1. software ------------------------------------------------------------------------------------------------------
Install-Tool 'Visual Studio Build Tools' 'Microsoft.VisualStudio.BuildTools' @('--override', $VsOverride) { Test-VsBuildTools } {
    param($dl)
    $exe = Join-Path $dl 'vs_buildtools.exe'
    Get-VerifiedFile 'https://aka.ms/vs/stable/vs_buildtools.exe' $exe -Signer 'O=Microsoft Corporation'
    Invoke-Installer $exe ($VsOverride -split ' ')
    Remove-Item $exe -Force
}
Install-Tool 'Git' 'Git.Git' @('--scope', 'machine', '--silent') { Test-Path "$env:ProgramFiles\Git\cmd\git.exe" } {
    param($dl)
    $a = Get-GitHubAsset 'git-for-windows/git' '^Git-[\d.]+-64-bit\.exe$'
    $exe = Join-Path $dl $a.Name
    Get-VerifiedFile $a.Url $exe -Sha256 $a.Sha256
    Invoke-Installer $exe @('/VERYSILENT', '/NORESTART', '/SUPPRESSMSGBOXES', '/SP-', '/NOCANCEL')
    Remove-Item $exe -Force
}
# the CI steps use "shell: pwsh"
Install-Tool 'PowerShell 7' 'Microsoft.PowerShell' @('--scope', 'machine', '--silent') { Test-Path "$env:ProgramFiles\PowerShell\7\pwsh.exe" } {
    param($dl)
    $a = Get-GitHubAsset 'PowerShell/PowerShell' '^PowerShell-[\d.]+-win-x64\.zip$'
    $zip = Join-Path $dl $a.Name
    Get-VerifiedFile $a.Url $zip -Sha256 $a.Sha256
    Expand-Archive $zip -DestinationPath "$env:ProgramFiles\PowerShell\7" -Force
    Remove-Item $zip -Force
    $p = @(Get-MachinePath)
    if ($p -notcontains "$env:ProgramFiles\PowerShell\7") { Set-MachinePath ($p + "$env:ProgramFiles\PowerShell\7") }
}
Install-Tool 'Python 3.12' 'Python.Python.3.12' @('--scope', 'machine', '--silent') { Test-Path "$env:ProgramFiles\Python312\python.exe" } {
    param($dl)
    $exe = Join-Path $dl 'python-3.12.10-amd64.exe'   # last 3.12 release with an installer
    Get-VerifiedFile 'https://www.python.org/ftp/python/3.12.10/python-3.12.10-amd64.exe' $exe -Signer 'O=Python Software Foundation'
    Invoke-Installer $exe @('/quiet', 'InstallAllUsers=1', 'PrependPath=1', 'Include_test=0')
    Remove-Item $exe -Force
}
# Long paths (vcpkg build trees are deep)
Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\FileSystem' -Name LongPathsEnabled -Value 1 -Type DWord

# ---- 2. folders, user, permissions -------------------------------------------------------------------------------------
# Instances above -Instances from an earlier run: stop their tasks and remove their users (folders are cleaned below)
foreach ($t in @(Get-ScheduledTask -ErrorAction SilentlyContinue | Where-Object { $_.TaskName -match '^OpenA4 Runner (Loop|Job) (\d+)$' })) {
    if ([int]($t.TaskName -replace '^.*\D', '') -gt $Instances) {   # the trailing number ("OpenA4" has a digit too)
        Stop-ScheduledTask -TaskName $t.TaskName -ErrorAction SilentlyContinue
        Unregister-ScheduledTask -TaskName $t.TaskName -Confirm:$false
        Write-Host "removed task $($t.TaskName) (more than -Instances $Instances)"
    }
}
Remove-JobUsers { param($n) $n -gt $Instances }

# One standard user per instance: the loop of an instance kills the processes of its own user between jobs, which
# must never hit a job of another instance. Each gets a new random password (kept only in its task).
$passwords = @{}; $jobSids = @{}
$usersGroup = Get-LocalGroup -SID $SidUsers
foreach ($n in 1..$Instances) {
    $user = Get-JobUser $n
    $passwords[$n] = New-Password
    $secure = ConvertTo-SecureString $passwords[$n] -AsPlainText -Force
    if (Get-LocalUser -Name $user -ErrorAction SilentlyContinue) {
        Set-LocalUser -Name $user -Password $secure -PasswordNeverExpires $true
    } else {
        New-LocalUser -Name $user -Password $secure -PasswordNeverExpires -UserMayNotChangePassword `
            -Description "OpenA4 CI jobs, instance $n" | Out-Null
    }
    if (-not (Get-LocalGroupMember -Group $usersGroup | Where-Object { $_.Name -like "*\$user" })) { Add-LocalGroupMember -Group $usersGroup -Member $user }
    $jobSids[$n] = Get-Sid $user
    Grant-BatchLogon $jobSids[$n]
}

function New-Acl([string]$JobRights, [int[]]$Only = $null) {
    $r = @{ $SidSystem = 'FullControl'; $SidAdmins = 'FullControl' }
    foreach ($n in $(if ($Only) { $Only } else { 1..$Instances })) { $r[$jobSids[$n]] = $JobRights }
    $r
}
Set-FolderAcl $Root (New-Acl 'ReadAndExecute')
Set-FolderAcl (Join-Path $Root 'secrets') @{ $SidSystem = 'FullControl'; $SidAdmins = 'FullControl' }
Set-FolderAcl (Join-Path $Root 'logs') (New-Acl 'ReadAndExecute')
# jobs\<N>: only the job user of instance N may write (the folder is deleted and refilled per job and inherits this)
Set-FolderAcl (Join-Path $Root 'jobs') (New-Acl 'ReadAndExecute')
foreach ($n in 1..$Instances) { Set-FolderAcl (Join-Path $Root "jobs\$n") (New-Acl 'Modify' @($n)) }
# jobs above -Instances, and the single-runner layout (jobs\current), are leftovers
Get-ChildItem (Join-Path $Root 'jobs') -Directory -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -eq 'current' -or ($_.Name -match '^\d+$' -and [int]$_.Name -gt $Instances) } |
    ForEach-Object { cmd /c "rd /s /q `"$($_.FullName)`""; Write-Host "removed $($_.FullName)" }
# cache: sccache is shared by all instances, the vcpkg folders are per instance (cache\local, cache\local2 ...)
Set-FolderAcl (Join-Path $Root 'cache') (New-Acl 'Modify')
foreach ($d in @('bin', 'tools', 'downloads', 'cache\sccache') + @(1..$Instances | ForEach-Object { if ($_ -eq 1) { 'cache\local' } else { "cache\local$_" } })) { New-Item -ItemType Directory -Force (Join-Path $Root $d) | Out-Null }
Copy-Item (Join-Path $PSScriptRoot '*.ps1') (Join-Path $Root 'bin') -Force

# Builds write many small files: without these exclusions Defender's real-time scan slows them down several times.
# Only the job folders (all instances live under jobs) and the caches are excluded (trade-off in README.md); the scripts and the token stay scanned.
Remove-MpPreference -ExclusionPath $Root -ErrorAction SilentlyContinue   # older kit versions excluded all of it
Add-MpPreference -ExclusionPath (Join-Path $Root 'jobs'), (Join-Path $Root 'cache')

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
# Inbound: SSH and Remote Desktop from the home network (the default Windows rules may only cover some profiles)
New-NetFirewallRule -Group $FirewallGroup -DisplayName 'OpenA4 CI: SSH from the home network' -Direction Inbound `
    -Action Allow -Protocol TCP -LocalPort 22 -RemoteAddress $AdminNetwork -Profile Any | Out-Null
foreach ($proto in 'TCP', 'UDP') {
    New-NetFirewallRule -Group $FirewallGroup -DisplayName "OpenA4 CI: Remote Desktop ($proto) from the home network" `
        -Direction Inbound -Action Allow -Protocol $proto -LocalPort 3389 -RemoteAddress $AdminNetwork -Profile Any | Out-Null
}
Write-Host "firewall: blocked $($ranges -join ', '); allowed $($allowed -join ', '); SSH/RDP in from $AdminNetwork"

# ---- 5. scheduled tasks -----------------------------------------------------------------------------------------------
$ps = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
$settings = New-ScheduledTaskSettingsSet -ExecutionTimeLimit ([TimeSpan]::Zero) -MultipleInstances IgnoreNew `
    -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -StartWhenAvailable `
    -RestartCount 999 -RestartInterval (New-TimeSpan -Minutes 1)
$jobSettings = New-ScheduledTaskSettingsSet -ExecutionTimeLimit ([TimeSpan]::Zero) -MultipleInstances IgnoreNew `
    -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
$loopPrincipal = New-ScheduledTaskPrincipal -UserId 'SYSTEM' -LogonType ServiceAccount -RunLevel Highest
foreach ($n in 1..$Instances) {
    $user = Get-JobUser $n
    $jobAction = New-ScheduledTaskAction -Execute $ps -Argument "-NoProfile -ExecutionPolicy Bypass -File `"$Root\bin\runner-job.ps1`" -Root `"$Root`" -Instance $n"
    # The password only lives in the task store (Windows keeps it encrypted); nobody needs to know it.
    Register-ScheduledTask -TaskName (Get-JobTask $n) -Action $jobAction -Settings $jobSettings -User "$env:COMPUTERNAME\$user" `
        -Password $passwords[$n] -RunLevel Limited -Description "One OpenA4 CI job as $user (started by $(Get-LoopTask $n))" -Force | Out-Null
    $passwords[$n] = $null
    $loopAction = New-ScheduledTaskAction -Execute $ps -Argument "-NoProfile -ExecutionPolicy Bypass -File `"$Root\bin\runner-loop.ps1`" -Root `"$Root`" -Instance $n"
    Register-ScheduledTask -TaskName (Get-LoopTask $n) -Action $loopAction -Settings $settings -Principal $loopPrincipal `
        -Trigger (New-ScheduledTaskTrigger -AtStartup) -Description "Registers ephemeral GitHub runners for OpenA4 (instance $n), one job at a time" -Force | Out-Null
    Write-Host "instance ${n}: user $user, tasks '$(Get-LoopTask $n)' and '$(Get-JobTask $n)', job folder $Root\jobs\$n"
}

# Daily maintenance: drain, Windows updates, restart (daily-update.ps1)
$updAction = New-ScheduledTaskAction -Execute $ps -Argument "-NoProfile -ExecutionPolicy Bypass -File `"$Root\bin\daily-update.ps1`" -Root `"$Root`""
$updSettings = New-ScheduledTaskSettingsSet -ExecutionTimeLimit (New-TimeSpan -Hours 4) -MultipleInstances IgnoreNew `
    -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -StartWhenAvailable
Register-ScheduledTask -TaskName $UpdateTask -Action $updAction -Settings $updSettings -Principal $loopPrincipal `
    -Trigger (New-ScheduledTaskTrigger -Daily -At $UpdateTime) -Force `
    -Description 'OpenA4 CI: stop taking jobs, install Windows updates, restart' | Out-Null
Write-Host "daily maintenance: $UpdateTime ($((Get-TimeZone).Id))"

Write-Host ''
if ($restartNeeded) { Write-Host 'Restart the VM to finish the tuning (Restart-Computer).' }
# A loop task that is not running (new instance) starts now; running loops keep their old definition until the next boot
if (Test-Path (Join-Path $Root 'secrets\token')) {
    foreach ($n in 1..$Instances) {
        if ((Get-ScheduledTask -TaskName (Get-LoopTask $n)).State -ne 'Running') { Start-ScheduledTask -TaskName (Get-LoopTask $n); Write-Host "started $(Get-LoopTask $n)" }
    }
}
Write-Host 'Setup done. Next (README.md): .\setup.ps1 -SetToken if not yet done, then restart the VM.'
