# Diagnostic only: opens the installed app, sends the requested confirmations,
# and captures its frame without touching save data or project sources.
param([int]$Presses = 0, [int]$WaitSeconds = 1, [int]$HoldRightMs = 0, [int]$HoldLeftMs = 0, [int]$WhipUpgrade = 0, [int]$SecondCaptureAfterMs = 0, [switch]$Morningstar, [switch]$HolyWater, [switch]$Throw, [switch]$Attack, [string]$Tag = 'stage')
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class PreviewWindow
{
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hwnd, out Rect rect);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hwnd, IntPtr hdc, uint flags);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hwnd);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hwnd, int command);
    [DllImport("user32.dll")] public static extern void keybd_event(byte key, byte scan, uint flags, UIntPtr extra);
}
'@
$shell = New-Object -ComObject WScript.Shell
if (-not (Get-Process ReVamped -ErrorAction SilentlyContinue)) {
    Start-Process explorer.exe -ArgumentList 'shell:AppsFolder\ReVamped.NativePreview_8jb5k9x1eyymy!App'
    Start-Sleep -Seconds 3
}
$window = Get-Process ApplicationFrameHost | Where-Object { $_.MainWindowTitle -eq 'ReVamped Native Port' } | Select-Object -First 1
if (-not $window) { throw 'ReVamped window not found' }
[PreviewWindow]::ShowWindow($window.MainWindowHandle, 9) | Out-Null
[PreviewWindow]::SetForegroundWindow($window.MainWindowHandle) | Out-Null
for ($i = 0; $i -lt $Presses; $i++) {
    $shell.SendKeys('{ENTER}')
    Start-Sleep -Milliseconds 600
}
if ($HoldRightMs -gt 0) {
    [PreviewWindow]::keybd_event(0x44, 0, 0, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds $HoldRightMs
    [PreviewWindow]::keybd_event(0x44, 0, 2, [UIntPtr]::Zero)
}
if ($HoldLeftMs -gt 0) {
    [PreviewWindow]::keybd_event(0x41, 0, 0, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds $HoldLeftMs
    [PreviewWindow]::keybd_event(0x41, 0, 2, [UIntPtr]::Zero)
}
if ($Morningstar) { $shell.SendKeys('m'); Start-Sleep -Milliseconds 250 }
if ($WhipUpgrade -ge 1 -and $WhipUpgrade -le 4) { $shell.SendKeys("{F$WhipUpgrade}"); Start-Sleep -Milliseconds 250 }
if ($HolyWater) { $shell.SendKeys('{F5}'); Start-Sleep -Milliseconds 250 }
if ($Throw) { $shell.SendKeys('k'); Start-Sleep -Milliseconds 150 }
if ($Attack) { $shell.SendKeys('{ENTER}'); Start-Sleep -Milliseconds 250 }
function SaveFrame([string]$frameTag) {
    $window = Get-Process ApplicationFrameHost | Where-Object { $_.MainWindowTitle -eq 'ReVamped Native Port' } | Select-Object -First 1
    if (-not $window) { throw 'ReVamped window closed before screenshot' }
    $rect = New-Object PreviewWindow+Rect
    if (-not [PreviewWindow]::GetWindowRect($window.MainWindowHandle, [ref]$rect)) { throw 'Could not get window bounds' }
    $bitmap = New-Object System.Drawing.Bitmap ($rect.Right - $rect.Left), ($rect.Bottom - $rect.Top)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $hdc = $graphics.GetHdc()
    try {
        if (-not [PreviewWindow]::PrintWindow($window.MainWindowHandle, $hdc, 2)) { throw 'PrintWindow failed' }
    } finally {
        $graphics.ReleaseHdc($hdc)
        $graphics.Dispose()
    }
    $destination = Join-Path $PSScriptRoot ("build\smoke-$frameTag.png")
    $bitmap.Save($destination, [System.Drawing.Imaging.ImageFormat]::Png)
    $bitmap.Dispose()
    Write-Output $destination
}
Start-Sleep -Seconds $WaitSeconds
SaveFrame $Tag
if ($SecondCaptureAfterMs -gt 0) {
    Start-Sleep -Milliseconds $SecondCaptureAfterMs
    SaveFrame ($Tag + '-later')
}
