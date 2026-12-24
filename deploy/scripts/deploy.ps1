<#
.SYNOPSIS
    Deployment wrapper for IT3180 Group 26 on Windows 10/11 (PowerShell + WSL2 + Docker Desktop).
.DESCRIPTION
    Checks Windows prerequisites (Docker Desktop and WSL2 Ubuntu), optionally installs missing
    components via winget/wsl when online, then delegates execution to deploy/scripts/deploy.sh
    inside WSL2. WSL2 forwards 127.0.0.1:8080 directly to http://localhost:8080 on Windows.
.EXAMPLE
    .\deploy\scripts\deploy.ps1 up
    .\deploy\scripts\deploy.ps1 seed
    .\deploy\scripts\deploy.ps1 test
    .\deploy\scripts\deploy.ps1 down
#>

[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    [ValidateSet("setup", "up", "seed", "migrate", "build", "test", "status", "down", "reset", "help")]
    [string]$Command = "help",

    [string]$Distro = "",
    [int]$Port = 8080,
    [ValidateSet("Release", "Debug")]
    [string]$BuildType = "Release",
    [switch]$NoAutoInstall
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

function Write-Info([string]$Msg) { Write-Host "[deploy] $Msg" -ForegroundColor Cyan }
function Write-Ok([string]$Msg)   { Write-Host "[  ok  ] $Msg" -ForegroundColor Green }
function Write-Warn([string]$Msg) { Write-Host "[ warn ] $Msg" -ForegroundColor Yellow }
function Write-Fail([string]$Msg) { Write-Host "[ fail ] $Msg" -ForegroundColor Red; exit 1 }

if ($Command -eq "help") {
    Get-Help $MyInvocation.MyCommand.Path -Detailed
    exit 0
}

function Test-Online {
    try {
        $null = Invoke-WebRequest -Uri "https://github.com" -Method Head -TimeoutSec 4 -UseBasicParsing
        return $true
    } catch {
        return $false
    }
}

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$AutoInstall = -not $NoAutoInstall.IsPresent

function Invoke-NativeQuiet([scriptblock]$Block) {
    $prevEap = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        & $Block *> $null
        return $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $prevEap
    }
}

function Get-WslDistros {
    $prevEap = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $raw = & wsl.exe -l -q 2>$null
        if ($LASTEXITCODE -ne 0) {
            return @()
        }
        return @($raw | ForEach-Object { ($_ -replace "`0", "").Trim() } | Where-Object { $_ -and $_ -notmatch "^docker-desktop" })
    } finally {
        $ErrorActionPreference = $prevEap
    }
}

# 1. Check WSL2
if (-not (Get-Command wsl.exe -ErrorAction SilentlyContinue)) {
    if ($AutoInstall -and (Test-Online)) {
        Write-Warn "WSL2 not found. Installing WSL2 Ubuntu (administrator prompt + reboot required)..."
        Start-Process powershell -Verb RunAs -Wait -ArgumentList "wsl --install -d Ubuntu"
        Write-Fail "Reboot Windows after WSL installation completes, launch Ubuntu once to set a Unix user, then re-run this script."
    }
    Write-Fail "WSL2 is required because apartment_server uses POSIX libxcrypt. Run 'wsl --install -d Ubuntu' in an elevated PowerShell."
}

$Distros = @(Get-WslDistros)
if ($Distros.Count -eq 0) {
    if ($AutoInstall -and (Test-Online)) {
        Write-Warn "No Linux distribution found in WSL2. Installing Ubuntu..."
        wsl.exe --install -d Ubuntu
        Write-Fail "Complete Ubuntu initial user setup, then re-run this script."
    }
    Write-Fail "No WSL2 Linux distribution installed (or WSL is inaccessible). Run 'wsl --install -d Ubuntu'."
}

if ([string]::IsNullOrWhiteSpace($Distro)) {
    $UbuntuMatch = $Distros | Where-Object { $_ -match "^Ubuntu" } | Select-Object -First 1
    $Distro = if ($UbuntuMatch) { $UbuntuMatch } else { $Distros[0] }
}
Write-Ok "Using WSL2 distribution: $Distro"

# 2. Check Docker Desktop
if (-not (Get-Command docker.exe -ErrorAction SilentlyContinue)) {
    if ($AutoInstall -and (Test-Online) -and (Get-Command winget.exe -ErrorAction SilentlyContinue)) {
        Write-Warn "Docker Desktop not found. Installing via winget..."
        winget.exe install --id Docker.DockerDesktop -e --accept-source-agreements --accept-package-agreements
        Write-Fail "Start Docker Desktop, enable Settings -> Resources -> WSL Integration for '$Distro', then re-run."
    }
    Write-Fail "Docker Desktop is required. Install from https://www.docker.com/products/docker-desktop/ and enable WSL Integration for '$Distro'."
}

$dockerExit = Invoke-NativeQuiet { docker.exe info }
if ($dockerExit -ne 0) {
    $DesktopExe = Join-Path $env:ProgramFiles "Docker\Docker\Docker Desktop.exe"
    if (Test-Path $DesktopExe) {
        Write-Warn "Docker daemon not running. Launching Docker Desktop..."
        Start-Process $DesktopExe
        $retries = 30
        do {
            Start-Sleep -Seconds 2
            $dockerExit = Invoke-NativeQuiet { docker.exe info }
            $retries--
        } while ($dockerExit -ne 0 -and $retries -gt 0)
    }
    $dockerExit = Invoke-NativeQuiet { docker.exe info }
    if ($dockerExit -ne 0) {
        Write-Fail "Docker Desktop is not running. Start Docker Desktop and wait until Engine is ready."
    }
}
Write-Ok "Docker Desktop is running."

# 3. Convert Windows repo path to WSL path and delegate to deploy.sh
$WinPathForward = ($RepoRoot -replace "\\", "/").Replace("'", "'\''")
$WslPathOutput = (& wsl.exe -d $Distro -- bash -lc "wslpath -a '$WinPathForward'" | Out-String)
$WslRepoPath = if ($null -ne $WslPathOutput) { $WslPathOutput.Trim() } else { "" }
if ($LASTEXITCODE -ne 0 -or [string]::IsNullOrWhiteSpace($WslRepoPath)) {
    Write-Fail "Failed to map repository path '$RepoRoot' into WSL2."
}

$SafeWslPath = $WslRepoPath.Replace("'", "'\''")
$AutoInstallEnv = if ($AutoInstall) { "1" } else { "0" }
$BuildTypeEnv = if ($PSBoundParameters.ContainsKey("BuildType")) { "BUILD_TYPE=$BuildType " } else { "" }
$PortEnv = if ($PSBoundParameters.ContainsKey("Port")) { "BLUEMOON_PORT=$Port " } else { "" }
$BashCmd = "cd '$SafeWslPath' && AUTO_INSTALL=$AutoInstallEnv ${BuildTypeEnv}${PortEnv}bash ./deploy/scripts/deploy.sh $Command"

Write-Info "Running '$Command' inside WSL2 ($Distro)..."
& wsl.exe -d $Distro -- bash -lc $BashCmd
$ExitCode = $LASTEXITCODE

if ($ExitCode -eq 0 -and $Command -eq "up") {
    # Keep WSL2 alive while apartment_server runs so idle distro shutdown does not kill it.
    $WatchScript = "pid_file='$SafeWslPath/.apartment_server.pid'`nwhile [ -f `"`$pid_file`" ] && kill -0 `"`$(cat `"`$pid_file`" 2>/dev/null)`" 2>/dev/null; do sleep 2; done"
    $WatchB64 = [Convert]::ToBase64String([System.Text.Encoding]::UTF8.GetBytes($WatchScript))
    Start-Process -FilePath "wsl.exe" -WindowStyle Hidden -ArgumentList "-d `"$Distro`" -- bash -c `"printf '%s' '$WatchB64' | base64 -d | bash`"" | Out-Null
}

exit $ExitCode
