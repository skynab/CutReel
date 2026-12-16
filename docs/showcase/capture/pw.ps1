param([string]$WinTitle = "", [string]$Out, [string]$ProcessName = "cutreel", [switch]$All)
. (Join-Path $PSScriptRoot "findwin.ps1")
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public class PW {
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint f);
  [DllImport("dwmapi.dll")] public static extern int DwmGetWindowAttribute(IntPtr h, int a, out RECT r, int s);
  public struct RECT { public int L, T, R, B; }
}
"@
$h = $TopHwnd
$r = New-Object PW+RECT
[void][PW]::GetWindowRect($h, [ref]$r)
$w = $r.R - $r.L; $hh = $r.B - $r.T
$bmp = New-Object System.Drawing.Bitmap $w, $hh
$g = [System.Drawing.Graphics]::FromImage($bmp)
$dc = $g.GetHdc()
[void][PW]::PrintWindow($h, $dc, 2)
$g.ReleaseHdc($dc); $g.Dispose()
# crop to DWM extended frame (drop invisible resize borders)
$f = New-Object PW+RECT
[void][PW]::DwmGetWindowAttribute($h, 9, [ref]$f, 16)
$cx = $f.L - $r.L; $cy = $f.T - $r.T; $cw = $f.R - $f.L; $ch = $f.B - $f.T
$crop = $bmp.Clone((New-Object System.Drawing.Rectangle $cx, $cy, $cw, $ch), $bmp.PixelFormat)
$crop.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
"saved $Out ($cw x $ch)"
