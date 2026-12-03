<#
.SYNOPSIS
    Downloads and installs the prebuilt FFmpeg Windows x64 shared development SDK
    (headers, MSVC .lib import libraries, and .dll binaries) into third_party/ffmpeg.

.PARAMETER License
    "gpl" (default, widest codec support) or "lgpl".

.PARAMETER TargetDir
    Destination directory (default: <repo_root>/third_party/ffmpeg).

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File scripts\setup_ffmpeg_windows.ps1
#>
param(
    [ValidateSet("gpl", "lgpl")]
    [string]$License = "gpl",
    [string]$TargetDir = ""
)

$ErrorActionPreference = "Stop"

$RepoRoot = Resolve-Path (Join-Path $PSScriptRoot "..")
if ([string]::IsNullOrWhiteSpace($TargetDir)) {
    $TargetDir = Join-Path $RepoRoot "third_party\ffmpeg"
}

$HeaderCheck = Join-Path $TargetDir "include\libavformat\avformat.h"
$LibCheck    = Join-Path $TargetDir "lib\avformat.lib"
if ((Test-Path $HeaderCheck) -and (Test-Path $LibCheck)) {
    Write-Host "[OK] FFmpeg SDK already installed at: $TargetDir" -ForegroundColor Green
    exit 0
}

$ArchiveName = "ffmpeg-master-latest-win64-$License-shared.zip"
$Url = "https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/$ArchiveName"
$TempRoot = Join-Path ([System.IO.Path]::GetTempPath()) ("ffmpeg_setup_" + [System.Guid]::NewGuid().ToString("N"))
$ZipPath  = Join-Path $TempRoot $ArchiveName

New-Item -ItemType Directory -Force -Path $TempRoot | Out-Null

try {
    Write-Host "[1/3] Downloading FFmpeg Windows x64 shared SDK ($License)..." -ForegroundColor Cyan
    Write-Host "      URL: $Url"
    $ProgressPreference = "SilentlyContinue"
    Invoke-WebRequest -Uri $Url -OutFile $ZipPath -UseBasicParsing

    Write-Host "[2/3] Extracting archive..." -ForegroundColor Cyan
    $ExtractDir = Join-Path $TempRoot "extracted"
    Expand-Archive -Path $ZipPath -DestinationPath $ExtractDir -Force

    $InnerDir = Get-ChildItem -Path $ExtractDir -Directory | Select-Object -First 1
    if (-not $InnerDir) {
        throw "Unexpected zip structure: no top-level folder found."
    }

    Write-Host "[3/3] Installing into $TargetDir..." -ForegroundColor Cyan
    if (Test-Path $TargetDir) {
        Remove-Item -Path $TargetDir -Recurse -Force
    }
    New-Item -ItemType Directory -Force -Path (Split-Path $TargetDir -Parent) | Out-Null
    Move-Item -Path $InnerDir.FullName -Destination $TargetDir

    if (-not (Test-Path $HeaderCheck) -or -not (Test-Path $LibCheck)) {
        throw "Installation verification failed: missing expected headers or .lib files."
    }

    Write-Host "[OK] FFmpeg SDK ready at: $TargetDir" -ForegroundColor Green
    Write-Host "     include: $(Join-Path $TargetDir 'include')"
    Write-Host "     lib:     $(Join-Path $TargetDir 'lib')"
    Write-Host "     bin:     $(Join-Path $TargetDir 'bin')"
} finally {
    if (Test-Path $TempRoot) {
        Remove-Item -Path $TempRoot -Recurse -Force -ErrorAction SilentlyContinue
    }
}
