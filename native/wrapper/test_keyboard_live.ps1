param(
    [switch]$Launch,
    [string]$AppId = 'ReVamped.Butterscotch.Dev_jjy7gn7famjh8!App',
    [string]$WindowTitle = 'ReVamped Wrapper - Desenvolvimento',
    [ValidateSet('', 'Left', 'Right', 'Up', 'Down', 'Enter', 'Space', 'Escape', 'Tab', 'Z', 'C', 'E', 'LeftShift', 'RightShift', 'F7', 'F8', 'F9')]
    [string]$Key = '',
    [int]$HoldMs = 100,
    [int]$WaitMs = 1000,
    [string]$Capture = ''
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class ReVampedLive {
    public delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern IntPtr GetAncestor(IntPtr h, uint flags);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
    [DllImport("kernel32.dll")] public static extern uint GetCurrentThreadId();
    [DllImport("user32.dll")] public static extern bool AttachThreadInput(uint a, uint b, bool attach);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int n);
    [DllImport("user32.dll")] public static extern void keybd_event(byte k, byte scan, uint flags, UIntPtr x);
    [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint k, uint kind);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    public struct RECT { public int L,T,R,B; }
}
'@
if ($Launch) {
    Start-Process -FilePath 'explorer.exe' -ArgumentList ('shell:AppsFolder\' + $AppId)
    Start-Sleep -Seconds 8
}
$windows = [System.Collections.Generic.List[IntPtr]]::new()
[void][ReVampedLive]::EnumWindows({
    param($handle, $unused)
    $title = New-Object Text.StringBuilder 256
    [void][ReVampedLive]::GetWindowText($handle, $title, 256)
    if ($title.ToString() -eq $WindowTitle) { $windows.Add($handle) }
    return $true
}, [IntPtr]::Zero)
if ($windows.Count -ne 1) { throw "Expected exactly one ReVamped development window; found $($windows.Count)." }
$targetWindow = $windows[0]
$foreground = [ReVampedLive]::GetForegroundWindow()
[uint32]$foregroundProcess = 0
$foregroundThread = [ReVampedLive]::GetWindowThreadProcessId($foreground, [ref]$foregroundProcess)
$selfThread = [ReVampedLive]::GetCurrentThreadId()
[void][ReVampedLive]::AttachThreadInput($selfThread, $foregroundThread, $true)
try {
    [void][ReVampedLive]::ShowWindow($targetWindow, 9)
    [void][ReVampedLive]::SetForegroundWindow($targetWindow)
} finally {
    [void][ReVampedLive]::AttachThreadInput($selfThread, $foregroundThread, $false)
}
Start-Sleep -Milliseconds 250
$activeWindow = [ReVampedLive]::GetForegroundWindow()
if ($activeWindow -ne $targetWindow -and [ReVampedLive]::GetAncestor($activeWindow, 2) -ne $targetWindow) {
    throw 'ReVamped did not acquire focus; no test key was sent.'
}
if ($Key) {
    $codes = @{Left=37; Right=39; Up=38; Down=40; Enter=13; Space=32; Escape=27; Tab=9; Z=90; C=67; E=69; LeftShift=160; RightShift=161; F7=118; F8=119; F9=120}
    [byte]$code = $codes[$Key]
    [byte]$scan = [ReVampedLive]::MapVirtualKey($code, 0)
    [uint32]$extended = 0
    if ($code -ge 37 -and $code -le 40) { $extended = 1 }
    [ReVampedLive]::keybd_event($code, $scan, $extended, [UIntPtr]::Zero)
    try { Start-Sleep -Milliseconds $HoldMs }
    finally { [ReVampedLive]::keybd_event($code, $scan, ($extended -bor 2), [UIntPtr]::Zero) }
}
if ($WaitMs -gt 0) { Start-Sleep -Milliseconds $WaitMs }
if ($Capture) {
    $rect = New-Object ReVampedLive+RECT
    [void][ReVampedLive]::GetWindowRect($targetWindow, [ref]$rect)
    $bitmap = New-Object Drawing.Bitmap(($rect.R - $rect.L), ($rect.B - $rect.T))
    $graphics = [Drawing.Graphics]::FromImage($bitmap)
    try {
        $graphics.CopyFromScreen($rect.L, $rect.T, 0, 0, $bitmap.Size)
        $bitmap.Save($Capture, [Drawing.Imaging.ImageFormat]::Png)
    } finally { $graphics.Dispose(); $bitmap.Dispose() }
    Write-Output "Captured: $Capture"
}
Write-Output "ReVamped keyboard test: key=$Key hold=${HoldMs}ms wait=${WaitMs}ms"
