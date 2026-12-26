<#
.SYNOPSIS
    Builds SmartCenter (and unit tests) with MSVC x64, CMake, and Ninja.
#>
[CmdletBinding()]
param(
    [ValidateSet("Release", "Debug", "RelWithDebInfo")]
    [string]$Config = "Release",
    [switch]$Clean,
    [switch]$RunTests
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$BuildDir = Join-Path $RepoRoot "build\$Config"

if ($Clean -and (Test-Path $BuildDir)) {
    Remove-Item -Recurse -Force $BuildDir
}

$extraPaths = @(
    "C:\Program Files\CMake\bin",
    "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\Ninja-build.Ninja_Microsoft.Winget.Source_8wekyb3d8bbwe",
    "C:\Program Files\Git\cmd"
)
$env:Path = (($extraPaths | Where-Object { Test-Path $_ }) -join ";") + ";" + $env:Path

$vsDevCmd = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat"
if (-not (Test-Path $vsDevCmd)) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $vsRoot = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        $vsDevCmd = Join-Path $vsRoot "Common7\Tools\VsDevCmd.bat"
    }
}
if (-not (Test-Path $vsDevCmd)) {
    throw "Could not find VsDevCmd.bat. Run scripts/bootstrap.ps1 first."
}

$cmakeCmd = "`"$vsDevCmd`" -arch=amd64 -host_arch=amd64 && " +
    "cmake -S `"$RepoRoot`" -B `"$BuildDir`" -G Ninja " +
    "-DCMAKE_BUILD_TYPE=$Config " +
    "-DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded && " +
    "cmake --build `"$BuildDir`" --parallel"

if ($RunTests) {
    $cmakeCmd += " && ctest --test-dir `"$BuildDir`" --output-on-failure"
}

cmd.exe /c $cmakeCmd
if ($LASTEXITCODE -ne 0) {
    throw "Build failed with exit code $LASTEXITCODE"
}

Write-Host "Build succeeded: $BuildDir\SmartCenter.exe" -ForegroundColor Green
