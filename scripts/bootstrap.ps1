<#
.SYNOPSIS
    Reproducible development environment bootstrap script for SmartCenter (Windows 11 x64).

.DESCRIPTION
    Provisions all required tools and third-party libraries from official channels:
      - Visual Studio 2022 Build Tools (Desktop development with C++: MSVC x64 + Windows 11 SDK)
      - CMake
      - Ninja
      - Git
      - Python 3.12 (+ Pillow for automated screenshot/UI verification)
      - Microsoft Windows Implementation Library (WIL v1.0.260126.7)
      - SQLite Amalgamation (3.55.0 / 3550000)

.EXAMPLE
    # Run from an Administrator PowerShell prompt:
    powershell -ExecutionPolicy Bypass -File .\scripts\bootstrap.ps1
#>

[CmdletBinding()]
param(
    [switch]$SkipThirdParty,
    [switch]$SkipPythonPackages
)

$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$ThirdPartyDir = Join-Path $RepoRoot "third_party"

$WilVersion = "v1.0.260126.7"
$WilUrl = "https://github.com/microsoft/wil/archive/refs/tags/$WilVersion.zip"
$SqliteYear = "2026"
$SqliteVersion = "3550000"
$SqliteUrl = "https://www.sqlite.org/$SqliteYear/sqlite-amalgamation-$SqliteVersion.zip"

function Test-IsAdmin {
    $principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
    return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Refresh-SessionPath {
    $machinePath = [System.Environment]::GetEnvironmentVariable("Path", "Machine")
    $userPath = [System.Environment]::GetEnvironmentVariable("Path", "User")
    $env:Path = "$machinePath;$userPath"
}

function Install-WingetPackage {
    param(
        [Parameter(Mandatory)][string]$Id,
        [Parameter(Mandatory)][string]$DisplayName,
        [string]$OverrideArgs = ""
    )

    Write-Host "`n==> Installing/checking $DisplayName ($Id)..." -ForegroundColor Cyan
    $argsList = @(
        "install",
        "--id", $Id,
        "--exact",
        "--silent",
        "--accept-package-agreements",
        "--accept-source-agreements"
    )
    if ($OverrideArgs) {
        $argsList += @("--override", $OverrideArgs)
    }

    & winget @argsList
    $code = $LASTEXITCODE

    # 0 = installed, -1978335189 (0x8A15002B) = already installed & up to date, 3010 = reboot required
    if ($code -eq 0) {
        Write-Host "    $DisplayName installed successfully." -ForegroundColor Green
        return $false
    } elseif ($code -eq -1978335189) {
        Write-Host "    $DisplayName is already installed and up to date." -ForegroundColor Green
        return $false
    } elseif ($code -eq 3010) {
        Write-Host "    $DisplayName installed successfully (reboot recommended)." -ForegroundColor Yellow
        return $true
    } else {
        throw "winget failed for $DisplayName ($Id) with exit code $code"
    }
}

if (-not (Test-IsAdmin)) {
    Write-Host "ERROR: This bootstrap script installs Visual Studio Build Tools, CMake, and Git, which require Administrator elevation." -ForegroundColor Red
    Write-Host "Please run it from an elevated PowerShell prompt:" -ForegroundColor Yellow
    Write-Host "  powershell -ExecutionPolicy Bypass -File `"$PSCommandPath`"" -ForegroundColor White
    exit 1
}

Write-Host "==========================================================" -ForegroundColor White
Write-Host " SmartCenter Development Environment Provisioning" -ForegroundColor White
Write-Host " Repo root: $RepoRoot" -ForegroundColor Gray
Write-Host "==========================================================" -ForegroundColor White

$rebootNeeded = $false

# 1. Core CLI tools
if (Install-WingetPackage -Id "Git.Git" -DisplayName "Git") { $rebootNeeded = $true }
if (Install-WingetPackage -Id "Kitware.CMake" -DisplayName "CMake") { $rebootNeeded = $true }
if (Install-WingetPackage -Id "Ninja-build.Ninja" -DisplayName "Ninja") { $rebootNeeded = $true }
if (Install-WingetPackage -Id "Python.Python.3.12" -DisplayName "Python 3.12") { $rebootNeeded = $true }

# 2. Visual Studio 2022 Build Tools with C++ Desktop workload (MSVC x64 + Windows 11 SDK)
$vsOverride = "--wait --quiet --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
if (Install-WingetPackage -Id "Microsoft.VisualStudio.2022.BuildTools" -DisplayName "Visual Studio 2022 Build Tools (MSVC x64 + Windows SDK)" -OverrideArgs $vsOverride) {
    $rebootNeeded = $true
}

Refresh-SessionPath

# 3. Python verification/testing utilities (Pillow for screenshot capture/cropping/comparison)
if (-not $SkipPythonPackages) {
    Write-Host "`n==> Installing Python testing utilities (Pillow)..." -ForegroundColor Cyan
    $pythonExe = Get-Command python -ErrorAction SilentlyContinue | Where-Object { $_.Source -notlike "*WindowsApps*" } | Select-Object -First 1 -ExpandProperty Source
    if (-not $pythonExe) {
        $candidate = Join-Path $env:LOCALAPPDATA "Programs\Python\Python312\python.exe"
        if (Test-Path $candidate) { $pythonExe = $candidate }
    }
    if (-not $pythonExe) {
        $candidate = "C:\Program Files\Python312\python.exe"
        if (Test-Path $candidate) { $pythonExe = $candidate }
    }
    if ($pythonExe) {
        & $pythonExe -m pip install --upgrade pip pillow
        if ($LASTEXITCODE -ne 0) { throw "pip install failed with exit code $LASTEXITCODE" }
        Write-Host "    Python Pillow installed successfully." -ForegroundColor Green
    } else {
        Write-Warning "Python 3.12 executable not found on PATH yet; skipping pip install."
    }
}

# 4. Vendored official third-party libraries (WIL + SQLite amalgamation)
if (-not $SkipThirdParty) {
    New-Item -ItemType Directory -Force -Path $ThirdPartyDir | Out-Null
    $tempDir = Join-Path $env:TEMP "smartcenter_bootstrap"
    New-Item -ItemType Directory -Force -Path $tempDir | Out-Null

    # 4a. Microsoft WIL
    $wilDest = Join-Path $ThirdPartyDir "wil"
    if (-not (Test-Path (Join-Path $wilDest "include\wil\result.h"))) {
        Write-Host "`n==> Downloading Microsoft WIL ($WilVersion)..." -ForegroundColor Cyan
        $wilZip = Join-Path $tempDir "wil.zip"
        $wilExtract = Join-Path $tempDir "wil_extract"
        if (Test-Path $wilExtract) { Remove-Item -Recurse -Force $wilExtract }
        Invoke-WebRequest -Uri $WilUrl -OutFile $wilZip -UseBasicParsing
        Expand-Archive -Path $wilZip -DestinationPath $wilExtract -Force
        $wilInner = Get-ChildItem -Path $wilExtract -Directory | Select-Object -First 1
        if (Test-Path $wilDest) { Remove-Item -Recurse -Force $wilDest }
        Move-Item -Path $wilInner.FullName -Destination $wilDest
        Write-Host "    WIL $WilVersion installed into third_party\wil" -ForegroundColor Green
    } else {
        Write-Host "`n==> Microsoft WIL already present in third_party\wil." -ForegroundColor Green
    }

    # 4b. SQLite Amalgamation
    $sqliteDest = Join-Path $ThirdPartyDir "sqlite"
    if (-not (Test-Path (Join-Path $sqliteDest "sqlite3.c"))) {
        Write-Host "`n==> Downloading SQLite amalgamation ($SqliteVersion)..." -ForegroundColor Cyan
        $sqliteZip = Join-Path $tempDir "sqlite.zip"
        $sqliteExtract = Join-Path $tempDir "sqlite_extract"
        if (Test-Path $sqliteExtract) { Remove-Item -Recurse -Force $sqliteExtract }
        Invoke-WebRequest -Uri $SqliteUrl -OutFile $sqliteZip -UseBasicParsing
        Expand-Archive -Path $sqliteZip -DestinationPath $sqliteExtract -Force
        $sqliteInner = Get-ChildItem -Path $sqliteExtract -Directory | Select-Object -First 1
        if (Test-Path $sqliteDest) { Remove-Item -Recurse -Force $sqliteDest }
        Move-Item -Path $sqliteInner.FullName -Destination $sqliteDest
        Write-Host "    SQLite $SqliteVersion installed into third_party\sqlite" -ForegroundColor Green
    } else {
        Write-Host "`n==> SQLite amalgamation already present in third_party\sqlite." -ForegroundColor Green
    }

    Remove-Item -Recurse -Force $tempDir -ErrorAction SilentlyContinue
}

# 5. Summary verification
Write-Host "`n==========================================================" -ForegroundColor White
Write-Host " Toolchain Verification Summary" -ForegroundColor White
Write-Host "==========================================================" -ForegroundColor White

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (Test-Path $vswhere) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    Write-Host "Visual Studio Build Tools : $vsPath" -ForegroundColor Green
} else {
    Write-Warning "vswhere.exe not found!"
}

$kitsInclude = "${env:ProgramFiles(x86)}\Windows Kits\10\Include"
if (Test-Path $kitsInclude) {
    $sdks = (Get-ChildItem $kitsInclude | Select-Object -ExpandProperty Name) -join ", "
    Write-Host "Windows SDKs              : $sdks" -ForegroundColor Green
} else {
    Write-Warning "Windows SDK not found!"
}

foreach ($tool in @("cmake", "ninja", "git")) {
    $cmd = Get-Command $tool -ErrorAction SilentlyContinue
    if ($cmd) {
        Write-Host ("{0,-25} : {1}" -f $tool, $cmd.Source) -ForegroundColor Green
    } else {
        Write-Warning "$tool not found on PATH yet (open a new shell after bootstrap)."
    }
}

Write-Host ("{0,-25} : {1}" -f "WIL header", (Test-Path (Join-Path $ThirdPartyDir "wil\include\wil\result.h"))) -ForegroundColor Green
Write-Host ("{0,-25} : {1}" -f "SQLite amalgamation", (Test-Path (Join-Path $ThirdPartyDir "sqlite\sqlite3.c"))) -ForegroundColor Green

if ($rebootNeeded) {
    Write-Host "`nNOTE: One or more installers requested a reboot before compiling." -ForegroundColor Yellow
} else {
    Write-Host "`nBootstrap complete! Ready to verify the MSVC + Win32 toolchain." -ForegroundColor Green
}
