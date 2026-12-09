<#
AVAOC (Aligner Video Audio and Other Cases) - Exact audio start detector and timeline synchronizer for musical videos and OpenShot (.osp).
Copyright (C) 2026  Diego Teren Lara Montero (Flamesdostuff)

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU Affero General Public License as published
by the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU Affero General Public License for more details.

You should have received a copy of the GNU Affero General Public License
along with this program.  If not, see <https://www.gnu.org/licenses/>.

Descarga e instala automaticamente el SDK compartido de FFmpeg para Windows x64
(encabezados, librerias .lib para MSVC y binarios .dll) dentro de third_party/ffmpeg.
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
