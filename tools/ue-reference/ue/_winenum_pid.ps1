param([uint32]$TargetPid = 0)
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
Add-Type @"
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
public class WinEnumPid {
  delegate bool EnumProc(IntPtr hWnd, IntPtr lParam);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr lParam);
  [DllImport("user32.dll")] static extern int GetWindowText(IntPtr hWnd, StringBuilder sb, int n);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr hWnd);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint pid);
  [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr hWnd, out RECT r);
  [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  public static List<string> List(uint target) {
    var outp = new List<string>();
    outp.Add("foreground=" + GetForegroundWindow());
    EnumWindows((h, l) => {
      uint pid; GetWindowThreadProcessId(h, out pid);
      if (target == 0 || pid == target) {
        var sb = new StringBuilder(512); GetWindowText(h, sb, 512);
        RECT r; GetWindowRect(h, out r);
        if (sb.Length > 0 || IsWindowVisible(h)) {
          var codes = new StringBuilder();
          foreach (char c in sb.ToString()) codes.Append(((int)c).ToString("X4") + " ");
          outp.Add(string.Format("pid={0} hwnd={1} vis={2} rect=({3},{4},{5},{6}) title={7}", pid, h, IsWindowVisible(h), r.L, r.T, r.R, r.B, sb));
          outp.Add("  codes=" + codes.ToString());
        }
      }
      return true;
    }, IntPtr.Zero);
    return outp;
  }
}
"@
[WinEnumPid]::List($TargetPid) | ForEach-Object { $_ }
