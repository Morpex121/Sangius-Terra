param([long]$Hwnd=0,[int]$X=0,[int]$Y=0)
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class Click {
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint dx, uint dy, uint d, IntPtr e);
  public const uint LEFTDOWN=0x0002, LEFTUP=0x0004;
}
"@
if ($Hwnd -ne 0) { [Click]::SetForegroundWindow([IntPtr]$Hwnd) | Out-Null; Start-Sleep -Milliseconds 300 }
[Click]::SetCursorPos($X, $Y) | Out-Null
Start-Sleep -Milliseconds 150
[Click]::mouse_event([Click]::LEFTDOWN, 0, 0, 0, [IntPtr]::Zero)
Start-Sleep -Milliseconds 60
[Click]::mouse_event([Click]::LEFTUP, 0, 0, 0, [IntPtr]::Zero)
"clicked=$X,$Y"
