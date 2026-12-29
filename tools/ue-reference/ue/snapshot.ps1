# snapshot.ps1 - autocommit guard against losing source edits.
# Run before every build and after every source change.
# Handoff section 5.2.
#
# Note: git prints "LF will be replaced by CRLF" to stderr on this repository,
# and with $ErrorActionPreference='Stop' that aborts the script. stderr from git
# is therefore redirected into 2>$null on every call, and the exit code checked.

Set-Location -LiteralPath (Resolve-Path (Join-Path $PSScriptRoot "../.."))

# LOG-44 feature 12: pathspec-limited staging so git does NOT traverse the ~20 GB
# acquired Fab Content tree (ignored, but git add -A / status still scanned it).
# -u stages tracked modifications/deletions; the explicit add covers new code/content
# files only within our own paths. Fab packs stay on disk, untracked, unscanned.
git add -u -- Game/Source Game/docs Game/Config tools AGENTS.md .gitignore Game/Game.uproject 2>$null | Out-Null
git add -- Game/Source Game/docs Game/Config tools AGENTS.md .gitignore Game/Game.uproject Game/Content/SangiusTerra Game/Content/__ExternalActors__ Game/Content/__ExternalObjects__ Game/Content/Localization 2>$null | Out-Null
if ($LASTEXITCODE -ne 0) { Write-Host 'snapshot: git add failed'; exit 1 }

$dirty = git diff --cached --name-only 2>$null
if (-not $dirty) { 'snapshot: working tree clean'; exit 0 }

$count = ($dirty | Measure-Object).Count
$msg = "auto: $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')"
git -c user.name='Goose' -c user.email='goose@local' commit -q -m $msg 2>$null | Out-Null
if ($LASTEXITCODE -ne 0) { Write-Host 'snapshot: commit failed'; exit 1 }

"snapshot: committed $count paths ($msg)"
exit 0
