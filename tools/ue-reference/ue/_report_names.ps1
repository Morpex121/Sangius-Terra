param([string]$Root = "C:\Users\Hasee\Desktop\projekt\Game\Game\Saved\Automation")
$idx = Get-ChildItem $Root -Filter index.json -Recurse -ErrorAction SilentlyContinue |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
if (-not $idx) { Write-Host "NO_INDEX under $Root"; exit 1 }
Write-Host "INDEX=$($idx.FullName)"
$r = Get-Content $idx.FullName -Raw | ConvertFrom-Json
foreach ($t in $r.tests) {
    $n = if ($t.fullTestPath) { $t.fullTestPath } else { $t.testDisplayName }
    Write-Host ("NAME " + $n + " state=" + $t.state)
}