param([uint32]$TargetPid = 0)
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
Add-Type @"
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
public class WinDlg {
  delegate bool EnumProc(IntPtr hWnd, IntPtr lParam);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr lParam);
  [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr hWnd, EnumProc cb, IntPtr lParam);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr hWnd, StringBuilder sb, int n);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr hWnd, StringBuilder sb, int n);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr hWnd);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint pid);
  [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr hWnd, out RECT r);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  static string Txt(IntPtr h){ var sb=new StringBuilder(512); GetWindowText(h,sb,512); return sb.ToString(); }
  static string Cls(IntPtr h){ var sb=new StringBuilder(256); GetClassName(h,sb,256); return sb.ToString(); }
  public static List<string> List(uint target) {
    var outp = new List<string>();
    EnumWindows((h, l) => {
      uint pid; GetWindowThreadProcessId(h, out pid);
      if ((target == 0 || pid == target) && IsWindowVisible(h) && Txt(h).Length > 0) {
        RECT r; GetWindowRect(h, out r);
        outp.Add(string.Format("TOP hwnd={0} rect=({1},{2},{3},{4}) class={5} title={6}", h, r.L, r.T, r.R, r.B, Cls(h), Txt(h)));
        EnumChildWindows(h, (c, cl) => {
          RECT cr; GetWindowRect(c, out cr);
          string t = Txt(c);
          if (t.Length > 0 || Cls(c) == "Button")
            outp.Add(string.Format("   CHILD hwnd={0} rect=({1},{2},{3},{4}) class={5} text={6}", c, cr.L, cr.T, cr.R, cr.B, Cls(c), t));
          return true;
        }, IntPtr.Zero);
      }
      return true;
    }, IntPtr.Zero);
    return outp;
  }
}
"@
[WinDlg]::List($TargetPid) | ForEach-Object { $_ }
