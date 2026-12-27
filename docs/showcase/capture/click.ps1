# Post a click to cutreel at (x,y) in shot coordinates (DWM frame origin), without touching the real cursor.
param([string]$WinTitle = "", [int]$X, [int]$Y, [switch]$Double, [switch]$Right, [int]$DragX = -1, [int]$DragY = -1, [int]$Mods = 0)
. (Join-Path $PSScriptRoot "findwin.ps1")
Add-Type @"
using System; using System.Runtime.InteropServices;
public class CK {
  [DllImport("user32.dll")] public static extern IntPtr ChildWindowFromPointEx(IntPtr h, POINT p, uint f);
  [DllImport("user32.dll")] public static extern bool ScreenToClient(IntPtr h, ref POINT p);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("dwmapi.dll")] public static extern int DwmGetWindowAttribute(IntPtr h, int a, out RECT r, int s);
  public struct POINT { public int X, Y; }
  public struct RECT { public int L, T, R, B; }
}
"@
$top = $TopHwnd
$f = New-Object CK+RECT; [void][CK]::DwmGetWindowAttribute($top, 9, [ref]$f, 16)
function Target($sx, $sy) {
  $h = $top
  while ($true) {
    $pt = New-Object CK+POINT; $pt.X = $sx; $pt.Y = $sy; [void][CK]::ScreenToClient($h, [ref]$pt)
    $c = [CK]::ChildWindowFromPointEx($h, $pt, 1)
    if ($c -eq [IntPtr]::Zero -or $c -eq $h) { return @($h, $pt) }
    $h = $c
  }
}
function L($pt) { [IntPtr](($pt.Y -shl 16) -bor ($pt.X -band 0xffff)) }
$sx = $f.L + $X; $sy = $f.T + $Y
$t = Target $sx $sy; $h = $t[0]; $pt = $t[1]
$down = 0x201; $up = 0x202; $btn = 1 -bor $Mods
if ($Right) { $down = 0x204; $up = 0x205; $btn = 2 -bor $Mods }
[void][CK]::PostMessage($h, 0x200, [IntPtr]$Mods, (L $pt)); Start-Sleep -Milliseconds 60
[void][CK]::PostMessage($h, $down, [IntPtr]$btn, (L $pt)); Start-Sleep -Milliseconds 60
if ($DragX -ge 0) {
  for ($i = 1; $i -le 12; $i++) {
    $q = New-Object CK+POINT; $q.X = $pt.X + [int](($DragX - $X) * $i / 12); $q.Y = $pt.Y + [int](($DragY - $Y) * $i / 12)
    [void][CK]::PostMessage($h, 0x200, [IntPtr]$btn, (L $q)); Start-Sleep -Milliseconds 30
  }
  $pt = $q
}
[void][CK]::PostMessage($h, $up, [IntPtr]$Mods, (L $pt))
if ($Double) { Start-Sleep -Milliseconds 40; [void][CK]::PostMessage($h, 0x203, [IntPtr]$btn, (L $pt)); Start-Sleep -Milliseconds 40; [void][CK]::PostMessage($h, $up, [IntPtr]$Mods, (L $pt)) }
"clicked $X,$Y on hwnd $h"
