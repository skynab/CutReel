Add-Type @"
using System; using System.Runtime.InteropServices; using System.Collections.Generic;
public class FW {
  public delegate bool EP(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EP cb, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out R r);
  public struct R { public int L, T, Rt, B; }
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, System.Text.StringBuilder b, int n);
  public static IntPtr ByTitle(uint pid, string t) {
    IntPtr best = IntPtr.Zero;
    EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p);
      if (p == pid && IsWindowVisible(h)) { var b = new System.Text.StringBuilder(256); GetWindowText(h, b, 256); if (b.ToString() == t) best = h; }
      return true; }, IntPtr.Zero);
    return best;
  }
  public static IntPtr Biggest(uint pid) {
    IntPtr best = IntPtr.Zero; long area = 0;
    EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p);
      if (p == pid && IsWindowVisible(h)) { R r; GetWindowRect(h, out r); long a = (long)(r.Rt - r.L) * (r.B - r.T); if (a > area) { area = a; best = h; } }
      return true; }, IntPtr.Zero);
    return best;
  }
}
"@
$cp = Get-Process cutreel | select -First 1
if ($WinTitle) { $script:TopHwnd = [FW]::ByTitle([uint32]$cp.Id, $WinTitle) } else { $script:TopHwnd = [FW]::Biggest([uint32]$cp.Id) }
