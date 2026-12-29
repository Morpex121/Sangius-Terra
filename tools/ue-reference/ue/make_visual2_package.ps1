param(
  [string]$Root = 'C:\Users\Hasee\Desktop\projekt\Game',
  [string]$ReportTxt = 'TERRALAB-VISUAL-2-REPORT.txt',
  [string]$ZipName = 'TERRALAB-VISUAL-2-screenshots.zip'
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zipPath = Join-Path $Root $ZipName
if (Test-Path -LiteralPath $zipPath) { Remove-Item -Force -LiteralPath $zipPath }
$fs = [IO.File]::Open($zipPath, [IO.FileMode]::CreateNew, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
$zip = New-Object System.IO.Compression.ZipArchive($fs, [IO.Compression.ZipArchiveMode]::Create)
function Add-TerraFile($path, $entryName) {
  if (-not (Test-Path -LiteralPath $path)) { Write-Host "skip missing $path"; return }
  $entry = $zip.CreateEntry($entryName, [IO.Compression.CompressionLevel]::Optimal)
  $out = $entry.Open()
  $in = [IO.File]::Open($path, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite)
  try { $in.CopyTo($out) } finally { $in.Close(); $out.Close() }
}
$vis = Join-Path $Root 'Game\Saved\TerraVis'
foreach ($set in @('vis2_baseline','vis2_after')) {
  $label = if ($set -eq 'vis2_baseline') { 'baseline' } else { 'after' }
  Get-ChildItem (Join-Path $vis $set) -Filter *.png | Sort-Object Name | ForEach-Object {
    Add-TerraFile $_.FullName "$label/$($_.Name)"
  }
}
foreach ($sheet in @('vis1_contact_sheet.png','vis2_contact_sheet_anchors.png','vis2_contact_sheet_closeups.png')) {
  Add-TerraFile (Join-Path $vis $sheet) "contact_sheets/$sheet"
}
Add-TerraFile (Join-Path $Root $ReportTxt) $ReportTxt
foreach ($doc in @('TERRALAB-VISUAL-2.md','VISUAL-TECH-REGISTRY.json','VISUAL-QUALITY-KNOBS.json','terralab-visual-gates.json')) {
  Add-TerraFile (Join-Path $Root "Game\docs\$doc") $doc
}
$zip.Dispose(); $fs.Close()
$size = (Get-Item -LiteralPath $zipPath).Length
"zip=$zipPath bytes=$size"
$z = [IO.Compression.ZipFile]::OpenRead($zipPath)
$z.Entries | Select-Object FullName,Length | Format-Table -AutoSize
$z.Dispose()
