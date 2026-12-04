# usage: mouse.ps1 x y [-Gx g] [-Gy g] [-NoClick] [-Right]
# x,y = target in DOS pixels (640x480). Homes the pointer to (0,0) with big relative moves, then moves x*Gx, y*Gy mickeys.
param([int]$X, [int]$Y, [double]$Gx = 1.0, [double]$Gy = 1.0, [switch]$NoClick, [switch]$Right)
Add-Type @"
using System; using System.Runtime.InteropServices;
public class MR { [DllImport("user32.dll")] public static extern void mouse_event(uint f,int dx,int dy,uint d,IntPtr e);
[DllImport("user32.dll")] public static extern void keybd_event(byte v, byte s, uint f, IntPtr e);
[DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
[DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h); }
"@
$p = Get-Process dosbox* | Where-Object MainWindowHandle -ne 0 | Select-Object -First 1
if ([MR]::GetForegroundWindow() -ne $p.MainWindowHandle) { [MR]::keybd_event(0x12,0,0,[IntPtr]::Zero); [MR]::SetForegroundWindow($p.MainWindowHandle) | Out-Null; [MR]::keybd_event(0x12,0,2,[IntPtr]::Zero); Start-Sleep -Milliseconds 300 }
for ($i=0; $i -lt 40; $i++) { [MR]::mouse_event(1,-60,-60,0,[IntPtr]::Zero); Start-Sleep -Milliseconds 5 }
Start-Sleep -Milliseconds 100
$tx = [int]($X*$Gx); $ty = [int]($Y*$Gy); $n = [Math]::Max(1,[int]([Math]::Max([Math]::Abs($tx),[Math]::Abs($ty))/10))
$dx=0;$dy=0
for ($i=1; $i -le $n; $i++) { $nx=[int]($tx*$i/$n); $ny=[int]($ty*$i/$n); [MR]::mouse_event(1,$nx-$dx,$ny-$dy,0,[IntPtr]::Zero); $dx=$nx;$dy=$ny; Start-Sleep -Milliseconds 8 }
Start-Sleep -Milliseconds 200
if (-not $NoClick) { if ($Right) {$d=8;$u=16} else {$d=2;$u=4}; [MR]::mouse_event($d,0,0,0,[IntPtr]::Zero); Start-Sleep -Milliseconds 100; [MR]::mouse_event($u,0,0,0,[IntPtr]::Zero) }
