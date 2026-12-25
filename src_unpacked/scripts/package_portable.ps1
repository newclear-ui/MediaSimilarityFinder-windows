param(
  [string]$BuildDir = "build-windows-gpu",
  [string]$Configuration = "Release",
  [string]$OutputDir = "",
  [string]$StageRoot = "D:\Temp\OpenCodeWork\msf_portable_stage",
  [int]$Keep = 5
)
$ErrorActionPreference = "Stop"
# Read the version once and reuse it, so the archive name, portable.json and
# this script can never disagree with CMakeLists.txt.
$projectRoot = Split-Path -Parent $PSScriptRoot
$gitRoot = Split-Path -Parent $projectRoot
$version = (Select-String -Path (Join-Path $projectRoot "CMakeLists.txt") -Pattern 'project\([^\)]*VERSION (\d+\.\d+\.\d+\.\d+)' |
  Select-Object -First 1).Matches[0].Groups[1].Value
if (-not $version) { throw "Could not read the version from CMakeLists.txt." }

$buildPath = if ([IO.Path]::IsPathRooted($BuildDir)) { $BuildDir } else { Join-Path $projectRoot $BuildDir }
$exe = Join-Path $buildPath "$Configuration\MediaSimilarityFinder.exe"
if (-not (Test-Path -LiteralPath $exe)) { throw "Executable not found: $exe" }

function Assert-OutsideProject([string]$PathValue, [string]$Label) {
  $full = [IO.Path]::GetFullPath($PathValue)
  $root = [IO.Path]::GetFullPath($projectRoot).TrimEnd('\')
  if ($full.Equals($root, [StringComparison]::OrdinalIgnoreCase) -or
      $full.StartsWith($root + '\', [StringComparison]::OrdinalIgnoreCase)) {
    throw "$Label must be outside src_unpacked (AGENTS.md item 4): $full"
  }
  return $full
}

# Staging and temp archives live under D:\Temp\OpenCodeWork by rule (AGENTS.md
# item 12), never under src_unpacked or $env:TEMP. A fresh directory keeps this
# script free of direct deletion; old staging directories can be recycled later.
$stageRootPath = Assert-OutsideProject $StageRoot "StageRoot"
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$stageDir = if ($OutputDir) {
  Assert-OutsideProject $OutputDir "OutputDir"
} else {
  Join-Path $stageRootPath ("v{0}-{1}" -f $version, $stamp)
}
if (Test-Path -LiteralPath $stageDir) {
  if ((Get-ChildItem -LiteralPath $stageDir -Force | Measure-Object).Count -gt 0) {
    throw "Staging directory already exists and is not empty: $stageDir. Choose a fresh -OutputDir."
  }
} else {
  New-Item -ItemType Directory -Path $stageDir -Force | Out-Null
}
New-Item -ItemType Directory -Path (Join-Path $stageDir "Index") -Force | Out-Null
if (-not (Test-Path -LiteralPath $stageRootPath)) {
  New-Item -ItemType Directory -Path $stageRootPath -Force | Out-Null
}

Copy-Item -LiteralPath $exe -Destination $stageDir -Force
# P1 (0.9.4.67): the Backend executable ships beside the GUI executable so
# the supervisor can find it via the application directory (no PATH search,
# no shell command assembly). Present from P1 on; spawning arrives in P3.
$backendExe = Join-Path (Split-Path $exe -Parent) "MediaSimilarityFinderBackend.exe"
if (Test-Path -LiteralPath $backendExe) { Copy-Item -LiteralPath $backendExe -Destination $stageDir -Force }
# 0.9.4.123: ship the matching Release PDBs beside the executables so a field
# crash dump can be symbolized against exactly this build (the runbook
# requires the fault stack; without archived PDBs a dump only yields
# module+offset). Codegen is unchanged (/Zi + /DEBUG add debug info only).
# Missing PDBs fail the package: an un-symbolizable portable must never
# ship silently.
foreach ($pdbName in @("MediaSimilarityFinder.pdb", "MediaSimilarityFinderBackend.pdb")) {
  $pdbSrc = Join-Path (Split-Path $exe -Parent) $pdbName
  if (-not (Test-Path -LiteralPath $pdbSrc)) { throw "PDB not found (symbols would be missing): $pdbSrc" }
  Copy-Item -LiteralPath $pdbSrc -Destination $stageDir -Force
}
$qtBin = Split-Path $exe -Parent
# Project-local vcpkg prefix used by the current Windows build.
$vcpkgTripletRoot = Join-Path $projectRoot "vcpkg_installed\x64-windows"
Get-ChildItem -LiteralPath $qtBin -Filter *.dll -ErrorAction SilentlyContinue |
  Copy-Item -Destination $stageDir -Force

# Copy runtime DLLs from the project-local vcpkg installation. SQLite/FFmpeg
# are linked from this prefix, so the portable package must not depend on the
# developer/CI machine's PATH for these DLLs.
$vcpkgBin = Join-Path $vcpkgTripletRoot "bin"
if (Test-Path -LiteralPath $vcpkgBin) {
  Get-ChildItem -LiteralPath $vcpkgBin -Filter *.dll -ErrorAction SilentlyContinue |
    Copy-Item -Destination $stageDir -Force
}

# ffmpeg/ffprobe are runtime fallbacks used by VideoDecoder and the resolution
# probe. The manifest enables both tools; copy them from vcpkg's tools prefix.
$vcpkgTools = Join-Path $vcpkgTripletRoot "tools"

$windeployqt = Get-Command windeployqt.exe -ErrorAction SilentlyContinue
if (-not $windeployqt) {
  $windeployqt = Get-ChildItem -LiteralPath $vcpkgTools -Filter "windeployqt.exe" -Recurse -ErrorAction SilentlyContinue |
    Select-Object -First 1
}
if ($windeployqt) {
  $windeployqtPath = if ($windeployqt.PSObject.Properties.Name -contains "Source") { $windeployqt.Source } else { $windeployqt.FullName }
  & $windeployqtPath --release --no-translations (Join-Path $stageDir "MediaSimilarityFinder.exe")
  if ($LASTEXITCODE -ne 0) { throw "windeployqt failed: $LASTEXITCODE" }
}

foreach ($toolName in @("ffmpeg.exe", "ffprobe.exe")) {
  $tool = Get-ChildItem -LiteralPath $vcpkgTools -Filter $toolName -Recurse -ErrorAction SilentlyContinue |
    Select-Object -First 1
  if ($tool) {
    Copy-Item -LiteralPath $tool.FullName -Destination (Join-Path $stageDir $toolName) -Force
  } else {
    throw "$toolName was not found in project-local vcpkg tools."
  }
}

# vcpkg Qt keeps plugins under <prefix>\Qt6\plugins. Qt searches each library
# path plus its category subdirectories, and the executable directory itself is
# always a library path, so plugin categories must sit at the package root
# (platforms/, styles/, imageformats/, ...). A nested Qt6\plugins copy is never
# found and previously caused the "no Qt platform plugin" startup failure.
# windeployqt covers this when present; the manual layout below is authoritative.
$qtPluginRoot = Join-Path $vcpkgTripletRoot "Qt6\plugins"
if (Test-Path -LiteralPath $qtPluginRoot) {
  Get-ChildItem -LiteralPath $qtPluginRoot -Directory | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $stageDir $_.Name) -Recurse -Force -Exclude *.pdb
  }
}

# App-local VC++ runtime: target PCs may carry an older system vcruntime than
# the VS 2026 toolchain used here. Shipping the matching CRT beside the exe is
# Microsoft-supported app-local deployment and keeps the package dependency-free.
$vsCrt = Get-ChildItem "${env:ProgramFiles}\Microsoft Visual Studio\*\*\VC\Redist\MSVC\*\x64\Microsoft.VC145.CRT" -Directory -ErrorAction SilentlyContinue |
  Sort-Object FullName -Descending | Select-Object -First 1
if ($vsCrt) {
  foreach ($crtName in @("vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll", "concrt140.dll")) {
    $crtSrc = Join-Path $vsCrt.FullName $crtName
    if (Test-Path -LiteralPath $crtSrc) { Copy-Item -LiteralPath $crtSrc -Destination $stageDir -Force }
  }
} else {
  Write-Warning "VS CRT redist not found; target PCs need a matching VC++ Redistributable."
}
$readme = Join-Path $projectRoot "README.md"
if (Test-Path -LiteralPath $readme) { Copy-Item -LiteralPath $readme -Destination $stageDir -Force }

$smoke = Start-Process -FilePath (Join-Path $stageDir "MediaSimilarityFinder.exe") -ArgumentList @("--smoke") -WorkingDirectory $stageDir -Wait -PassThru -NoNewWindow
if ($smoke.ExitCode -ne 0) { throw "Portable smoke failed: $($smoke.ExitCode)" }
@{
  product = "MediaSimilarityFinder"
  version = $version
  mode = "portable"
  indexRoot = "Index"
} | ConvertTo-Json | Set-Content (Join-Path $stageDir "portable.json") -Encoding UTF8

# The compiled backup lives in the repository-root backup/ folder, the same
# place the source backup from scripts/backup_src.ps1 is written. Build the zip
# in the D:\Temp\OpenCodeWork stage first so a damaged archive never sits in
# backup/. Existing same-version archives and older rotation candidates go to
# the Recycle Bin through safe_remove.ps1, never direct deletion.
$backupDir = Join-Path $gitRoot "backup"
if (-not (Test-Path -LiteralPath $backupDir)) { New-Item -ItemType Directory -Path $backupDir -Force | Out-Null }
$zip = "MediaSimilarityFinder-v$version-Portable-Windows-x64.zip"
$zipPath = Join-Path $backupDir $zip
$tmpZip = Join-Path $stageRootPath ("{0}.{1}.tmp.zip" -f $zip, $PID)
if (Test-Path -LiteralPath $tmpZip) {
  throw "Temporary archive already exists: $tmpZip. Wait for the other package job or remove it via safe_remove.ps1."
}
Compress-Archive -Path (Join-Path $stageDir '*') -DestinationPath $tmpZip -Force
$safeRemove = Join-Path $PSScriptRoot "safe_remove.ps1"
if (Test-Path -LiteralPath $zipPath) {
  & $safeRemove -Path $zipPath
  if (Test-Path -LiteralPath $zipPath) { throw "Failed to recycle existing portable backup: $zipPath" }
}
Move-Item -LiteralPath $tmpZip -Destination $zipPath
Write-Host "Portable package created: $zipPath"
Write-Host "Stage directory retained: $stageDir"

# Rotate independently by the numeric version tuple (v0.9.4.99 sorts before
# v0.9.4.100). Oldest archives beyond $Keep are moved to the Recycle Bin.
$all = @(Get-ChildItem -LiteralPath $backupDir -Filter "MediaSimilarityFinder-v*-Portable-Windows-x64.zip" | Sort-Object {
  if ($_.Name -match 'v(\d+)\.(\d+)\.(\d+)\.(\d+)') {
    [long]$Matches[1] * 1000000000 + [long]$Matches[2] * 1000000 + [long]$Matches[3] * 1000 + [long]$Matches[4]
  } else { 0 }
})
if ($all.Count -gt $Keep) {
  $old = $all[0..($all.Count - $Keep - 1)]
  & $safeRemove -Path @($old | ForEach-Object { $_.FullName })
  foreach ($item in $old) {
    if (Test-Path -LiteralPath $item.FullName) { throw "Failed to recycle old portable backup: $($item.FullName)" }
    Write-Host "Recycled $($item.Name)"
  }
}
