param([int]$X=0,[int]$Y=0,[int]$W=0,[int]$H=0,[string]$Out="C:\Temp\ue-runs\cap.png")
Add-Type -AssemblyName System.Drawing
if ($W -le 0 -or $H -le 0) {
  $b = [System.Windows.Forms.SystemInformation]::VirtualScreen
  $X=$b.X; $Y=$b.Y; $W=$b.Width; $H=$b.Height
}
$bmp = New-Object System.Drawing.Bitmap $W, $H
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.CopyFromScreen($X, $Y, 0, 0, (New-Object System.Drawing.Size($W, $H)))
$bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
$g.Dispose(); $bmp.Dispose()
"saved=$Out size=${W}x${H}"
