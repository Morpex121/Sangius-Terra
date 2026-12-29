# safe_replace.ps1 - anchor-based file editing with truncation guards.
#
# Why this exists: on 2026-11-16 a whole-file write reduced
# RuneCasterComponent.cpp (25 KB) to a single newline. No backup, no history.
# This tool makes that failure mode impossible: it only ever edits through a
# literal anchor that must occur exactly once, and it refuses any result that
# shrinks the file drastically.
#
# Usage:
#   .\safe_replace.ps1 -Path FILE -Anchor 'old text' -Replacement 'new text'
#   .\safe_replace.ps1 -Path FILE -Anchor 'old' -Replacement 'new' -DryRun
#
# Exit codes: 0 ok, 1 anchor missing/ambiguous, 2 guard tripped, 3 write failed.

param(
    [Parameter(Mandatory = $true)][string]$Path,
    [Parameter(Mandatory = $true)][string]$Anchor,
    [Parameter(Mandatory = $true)][AllowEmptyString()][string]$Replacement,
    [switch]$DryRun,
    [double]$MinRatio = 0.8,
    [int]$MinBytes = 100
)

$ErrorActionPreference = 'Stop'

if (-not (Test-Path -LiteralPath $Path)) { Write-Error "missing file: $Path"; exit 1 }

$bytes = [IO.File]::ReadAllBytes($Path)
$hasBom = $bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF
$text = [IO.File]::ReadAllText($Path)

function Count-Occurrences([string]$Haystack, [string]$Needle) {
    if ([string]::IsNullOrEmpty($Needle)) { return 0 }
    $count = 0; $i = 0
    while (($i = $Haystack.IndexOf($Needle, $i, [StringComparison]::Ordinal)) -ge 0) {
        $count++; $i += $Needle.Length
    }
    return $count
}

$hits = Count-Occurrences $text $Anchor
if ($hits -ne 1) {
    Write-Host "ABORT: anchor occurs $hits times (need exactly 1) in $(Split-Path $Path -Leaf)" -ForegroundColor Red
    exit 1
}

$after = $text.Replace($Anchor, $Replacement)

# Guard 1: a drastic shrink means the anchor ate more than intended.
if ($after.Length -lt $text.Length * $MinRatio) {
    Write-Host ("ABORT: file would shrink {0} -> {1} bytes ({2:P0}), limit is {3:P0}" -f `
        $text.Length, $after.Length, ($after.Length / $text.Length), $MinRatio) -ForegroundColor Red
    exit 2
}

# Guard 2: a large file must never collapse to a stub.
if ($text.Length -gt ($MinBytes * 10) -and $after.Length -lt $MinBytes) {
    Write-Host "ABORT: result is only $($after.Length) bytes, refusing to truncate a $($text.Length) byte file" -ForegroundColor Red
    exit 2
}

# Guard 3: no NUL bytes - a truncated or binary-garbage write.
if ($after.Contains([char]0)) {
    Write-Host 'ABORT: result contains NUL bytes' -ForegroundColor Red
    exit 2
}

if ($DryRun) {
    Write-Host "DRY RUN ok: $($text.Length) -> $($after.Length) bytes"
    exit 0
}

$encoding = New-Object System.Text.UTF8Encoding($hasBom)
[IO.File]::WriteAllText($Path, $after, $encoding)
Write-Host "ok: $(Split-Path $Path -Leaf) $($text.Length) -> $($after.Length) bytes"
exit 0
