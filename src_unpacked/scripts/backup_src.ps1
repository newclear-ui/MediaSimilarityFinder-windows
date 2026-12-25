param(
  [int]$Keep = 5
)
# D9b backup rotation: keep the $Keep most recent source backups, send the
# oldest to the recycle bin when a new one is added.
#
# The zip is produced by `git archive`, so its contents and structure are
# byte-identical to what GitHub serves for the same commit. Nothing is copied
# from the working tree, which means uncommitted edits can never leak into a
# backup and a backup can never disagree with the remote.
$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$gitRoot = Split-Path -Parent $repoRoot
$backupDir = Join-Path $gitRoot "backup"
if (-not (Test-Path $backupDir)) { New-Item -ItemType Directory -Path $backupDir -Force | Out-Null }

# Refuse to back up anything the remote does not have. Without this check a
# local-only commit would produce a zip that silently diverges from GitHub.
$head = (& git -C $repoRoot rev-parse HEAD).Trim()
$remote = (& git -C $repoRoot rev-parse origin/main).Trim()
if ($head -ne $remote) {
  throw "HEAD ($head) differs from origin/main ($remote). Push first so the backup matches GitHub."
}
# `git status` prints nothing when the tree is clean, which becomes $null rather
# than an empty string, so join before trimming.
$dirty = ((& git -C $repoRoot status --porcelain --untracked-files=no) -join "`n").Trim()
if ($dirty) { throw "Uncommitted tracked changes present. Commit and push before making a backup." }

# Escape the dots: in a regex an unescaped '.' matches any character, which
# would truncate 0.9.4.25 to 0.9.4.
$version = (Select-String -Path (Join-Path $repoRoot "CMakeLists.txt") -Pattern 'project\([^\)]*VERSION (\d+\.\d+\.\d+\.\d+)' |
  Select-Object -First 1).Matches[0].Groups[1].Value
if (-not $version) { throw "Could not read the version from CMakeLists.txt." }
$zipName = "MediaSimilarityFinder-v$version-src.zip"
$zipPath = Join-Path $backupDir $zipName
# Exclude zips so a previous backup can never be nested inside the new one.
# Disable core.autocrlf for the archive: on a Windows checkout with autocrlf
# enabled, plain `git archive` writes CRLF text files, which no longer match
# the raw blobs GitHub serves. -c keeps every entry byte-identical to HEAD.
& git -C $gitRoot -c core.autocrlf=false archive --format=zip --output="$zipPath" -v $head -- src_unpacked ':(exclude)src_unpacked/*.zip'
if ($LASTEXITCODE -ne 0) { throw "git archive failed: $LASTEXITCODE" }
Write-Host "Created $zipName from $head"

# Rotate: keep the newest $Keep, recycle the rest. Sort numerically by the
# dotted version tuple, NOT lexically by name: lexical order breaks at
# three-digit components (v0.9.4.100 < v0.9.4.99 lexically) and would recycle
# the newest backup first. Each kind rotates independently, so a build with
# no portable package does not push out a source backup and vice versa.
foreach ($kind in @("-src.zip", "-Portable-Windows-x64.zip")) {
  $all = @(Get-ChildItem $backupDir -Filter "MediaSimilarityFinder-v*$kind" | Sort-Object {
    if ($_.Name -match 'v(\d+)\.(\d+)\.(\d+)\.(\d+)') {
      [long]$Matches[1] * 1000000000 + [long]$Matches[2] * 1000000 + [long]$Matches[3] * 1000 + [long]$Matches[4]
    } else { 0 }
  })
  if ($all.Count -gt $Keep) {
    $old = $all[0..($all.Count - $Keep - 1)]
    $safeRemove = Join-Path $PSScriptRoot "safe_remove.ps1"
    & $safeRemove -Path @($old | ForEach-Object { $_.FullName })
    foreach ($item in $old) {
      if (Test-Path -LiteralPath $item.FullName) { throw "Failed to recycle $($item.Name)" }
      Write-Host "Recycled $($item.Name)"
    }
  }
}

Get-ChildItem $backupDir -Filter "*.zip" |
  ForEach-Object { "{0}  {1:N2} MB  {2}" -f $_.Name, ($_.Length / 1MB), (Get-Date $_.LastWriteTime -Format 'yyyy-MM-dd HH:mm') }
