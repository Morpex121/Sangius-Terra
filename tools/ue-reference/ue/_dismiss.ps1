param([long]$Hwnd = 0, [string]$Keys = "{ENTER}")
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class Fg {
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int n);
  [DllImport("user32.dll")] public static extern bool BringWindowToTop(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
}
"@
$h = [IntPtr]$Hwnd
[Fg]::ShowWindow($h, 9) | Out-Null   # SW_RESTORE
[Fg]::BringWindowToTop($h) | Out-Null
[Fg]::SetForegroundWindow($h) | Out-Null
Start-Sleep -Milliseconds 400
"foreground_before=" + [Fg]::GetForegroundWindow()
$wsh = New-Object -ComObject WScript.Shell
$wsh.SendKeys($Keys)
Start-Sleep -Milliseconds 300
"sent=" + $Keys
