param([int]$TargetPid = 0)
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class TerraFg {
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool BringWindowToTop(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int n);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
}
"@
if ($TargetPid -le 0) { $p = Get-Process UnrealEditor -ErrorAction SilentlyContinue | Select-Object -First 1; if ($p) { $TargetPid = $p.Id } }
if ($TargetPid -le 0) { Write-Output 'NO_EDITOR'; exit 1 }
$h = (Get-Process -Id $TargetPid).MainWindowHandle
[TerraFg]::ShowWindow($h, 9) | Out-Null
[TerraFg]::BringWindowToTop($h) | Out-Null
[TerraFg]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 250
Write-Output ("pid=" + $TargetPid + " target=" + $h + " foreground=" + [TerraFg]::GetForegroundWindow())
