param(
  [string]$LeftDir,
  [string]$RightDir,
  [string]$OutFile,
  [string]$LeftLabel = 'BEFORE',
  [string]$RightLabel = 'AFTER',
  [int]$CellW = 640,
  [int]$CellH = 360,
  [string]$NameRegex = '.*'
)
Add-Type -AssemblyName System.Drawing
$left = Get-ChildItem -LiteralPath $LeftDir -Filter *.png | Where-Object { $_.Name -match $NameRegex } | Sort-Object Name
$right = Get-ChildItem -LiteralPath $RightDir -Filter *.png | Where-Object { $_.Name -match $NameRegex } | Sort-Object Name
if ($left.Count -eq 0) { throw "no PNG in $LeftDir" }
$rightByName = @{}
foreach ($f in $right) { $rightByName[$f.Name] = $f }
$rows = $left.Count
$pad = 10
$labelW = 230
$W = $pad + $labelW + $CellW + $pad + $CellW + $pad
$H = $pad + 34 + $rows * ($CellH + $pad) + $pad
$bmp = New-Object System.Drawing.Bitmap $W, $H
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.Clear([System.Drawing.Color]::FromArgb(24, 26, 32))
$g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
$fontH = New-Object System.Drawing.Font('Segoe UI', 14, [System.Drawing.FontStyle]::Bold)
$fontL = New-Object System.Drawing.Font('Segoe UI', 10, [System.Drawing.FontStyle]::Regular)
$white = [System.Drawing.Brushes]::White
$grey = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(200, 205, 215))
$g.DrawString($LeftLabel, $fontH, $white, $pad, $pad)
$g.DrawString($RightLabel, $fontH, $white, $pad + $labelW + $CellW + $pad, $pad)
for ($i = 0; $i -lt $rows; $i++) {
  $y = $pad + 34 + $i * ($CellH + $pad)
  $g.DrawString($left[$i].BaseName, $fontL, $grey, $pad, $y + $CellH / 2 - 10)
  foreach ($pair in @(@($left[$i], $pad + $labelW), @($rightByName[$left[$i].Name], $pad + $labelW + $CellW + $pad))) {
    $f = $pair[0]; $x = $pair[1]
    if ($f -and (Test-Path -LiteralPath $f.FullName)) {
      $img = [System.Drawing.Image]::FromFile($f.FullName)
      $g.DrawImage($img, $x, $y, $CellW, $CellH)
      $img.Dispose()
    } else {
      $g.DrawRectangle([System.Drawing.Pens]::DimGray, $x, $y, $CellW, $CellH)
      $g.DrawString('MISSING', $fontH, $white, $x + 10, $y + 10)
    }
  }
}
$dir = Split-Path -Parent $OutFile
if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
$bmp.Save($OutFile, [System.Drawing.Imaging.ImageFormat]::Png)
$g.Dispose(); $bmp.Dispose()
"saved=$OutFile size=${W}x${H} rows=$rows"
