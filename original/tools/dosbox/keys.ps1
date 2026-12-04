# usage: keys.ps1 "d:{ENTER}install{ENTER}" [delayMs]
# Sends scancode key events (SDL ignores virtual-key-only input). Tokens: {ENTER} {ESC} {UP} {DOWN} {LEFT} {RIGHT} {TAB} {SPACE} {F1}..{F10} {Y} etc, plain chars a-z 0-9 : \ . space
param([string]$Keys, [int]$Delay = 60)
Add-Type @"
using System; using System.Runtime.InteropServices;
public class KS {
 [StructLayout(LayoutKind.Sequential)] public struct KI { public ushort vk; public ushort scan; public uint flags; public uint time; public IntPtr extra; }
 [StructLayout(LayoutKind.Explicit, Size=40)] public struct IN { [FieldOffset(0)] public uint type; [FieldOffset(8)] public KI ki; }
 [DllImport("user32.dll")] public static extern uint SendInput(uint n, IN[] i, int size);
 [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
 [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
 public static void Key(ushort sc, bool ext, bool up) {
   var a = new IN[1]; a[0].type = 1; a[0].ki.scan = sc; a[0].ki.flags = 8u | (ext?1u:0u) | (up?2u:0u);
   SendInput(1, a, Marshal.SizeOf(typeof(IN))); }
}
"@
$sc = @{ 'ESC'=1; 'ENTER'=0x1c; 'TAB'=0x0f; 'SPACE'=0x39; 'BKSP'=0x0e; 'UP'=0x148; 'DOWN'=0x150; 'LEFT'=0x14b; 'RIGHT'=0x14d;
 'F1'=0x3b;'F2'=0x3c;'F3'=0x3d;'F4'=0x3e;'F5'=0x3f;'F6'=0x40;'F7'=0x41;'F8'=0x42;'F9'=0x43;'F10'=0x44; 'CTRL'=0x1d; 'ALT'=0x38; 'SHIFT'=0x2a;
 '1'=2;'2'=3;'3'=4;'4'=5;'5'=6;'6'=7;'7'=8;'8'=9;'9'=10;'0'=11; 'q'=0x10;'w'=0x11;'e'=0x12;'r'=0x13;'t'=0x14;'y'=0x15;'u'=0x16;'i'=0x17;'o'=0x18;'p'=0x19;
 'a'=0x1e;'s'=0x1f;'d'=0x20;'f'=0x21;'g'=0x22;'h'=0x23;'j'=0x24;'k'=0x25;'l'=0x26;'z'=0x2c;'x'=0x2d;'c'=0x2e;'v'=0x2f;'b'=0x30;'n'=0x31;'m'=0x32;
 '.'=0x34; ' '=0x39; '-'=0x35; '/'=0x08 }
# German keyboard layout in DOSBox defaults to US unless configured; y/z per US layout. ':' = shift+; (0x27), '\' = 0x2b
$p = Get-Process dosbox* | Where-Object MainWindowHandle -ne 0 | Select-Object -First 1
if (-not $p) { "no dosbox window"; exit 1 }
Add-Type @"
using System; using System.Runtime.InteropServices;
public class FG { [DllImport("user32.dll")] public static extern void keybd_event(byte v, byte s, uint f, IntPtr e);
[DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
[DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h); }
"@
if ([FG]::GetForegroundWindow() -ne $p.MainWindowHandle) { [FG]::keybd_event(0x12,0,0,[IntPtr]::Zero); [FG]::SetForegroundWindow($p.MainWindowHandle) | Out-Null; [FG]::keybd_event(0x12,0,2,[IntPtr]::Zero); Start-Sleep -Milliseconds 300 }
[KS]::ShowWindow($p.MainWindowHandle, 9) | Out-Null; [KS]::SetForegroundWindow($p.MainWindowHandle) | Out-Null; Start-Sleep -Milliseconds 400
function Press([int]$code, [bool]$shift=$false) {
  $ext = $code -ge 0x100; $c = [uint16]($code -band 0xff)
  if ($shift) { [KS]::Key(0x2a,$false,$false) }
  [KS]::Key($c,$ext,$false); Start-Sleep -Milliseconds 30; [KS]::Key($c,$ext,$true)
  if ($shift) { [KS]::Key(0x2a,$false,$true) }
  Start-Sleep -Milliseconds $Delay }
foreach ($m in [regex]::Matches($Keys, '\{([^}]+)\}|.')) {
  if ($m.Groups[1].Success) { $n = $m.Groups[1].Value
    if ($n -match '^CTRL\+(.+)$') { [KS]::Key(0x1d,$false,$false); Press $sc[$Matches[1]]; [KS]::Key(0x1d,$false,$true); continue }
    if ($n -match '^ALT\+(.+)$') { [KS]::Key(0x38,$false,$false); Press $sc[$Matches[1]]; [KS]::Key(0x38,$false,$true); continue }
    if ($n -match '^WAIT(\d+)$') { Start-Sleep -Milliseconds ([int]$Matches[1]); continue }
    Press $sc[$n]; continue }
  $ch = $m.Value
  switch -CaseSensitive ($ch) {
    ':' { Press 0x27 $true } '\' { Press 0x2b } '_' { Press 0x0c $true }
    default { if ($ch -cmatch '[A-Z]') { Press $sc[$ch.ToLower()] $true } else { Press $sc[$ch] } } } }
