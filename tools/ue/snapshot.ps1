# snapshot.ps1 - autocommit guard against losing source edits.
# Run before every build and after every source change.
# Handoff section 5.2.
#
# Note: git prints "LF will be replaced by CRLF" to stderr on this repository,
# and with $ErrorActionPreference='Stop' that aborts the script. stderr from git
# is therefore redirected into 2>$null on every call, and the exit code checked.

Set-Location 'C:\Users\Hasee\Desktop\projekt\Game'

git add -A 2>$null | Out-Null
if ($LASTEXITCODE -ne 0) { Write-Host 'snapshot: git add failed'; exit 1 }

$dirty = git status --porcelain 2>$null
if (-not $dirty) { 'snapshot: working tree clean'; exit 0 }

$count = ($dirty | Measure-Object).Count
$msg = "auto: $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')"
git -c user.name='Goose' -c user.email='goose@local' commit -q -m $msg 2>$null | Out-Null
if ($LASTEXITCODE -ne 0) { Write-Host 'snapshot: commit failed'; exit 1 }

"snapshot: committed $count paths ($msg)"
exit 0
