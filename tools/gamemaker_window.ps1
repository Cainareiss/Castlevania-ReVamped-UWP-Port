param(
    [int]$ProcessId = 0,
    [string]$Keys = '',
    [int]$ClickX = -1,
    [int]$ClickY = -1,
    [int]$WaitMs = 700,
    [string]$Capture = (Join-Path $PSScriptRoot 'gamemaker-window.png')
)
$ErrorActionPreference = 'Stop'
$env:TEMP = Join-Path ([IO.Path]::GetTempPath()) 'GameMakerCapture'
$env:TMP = $env:TEMP
New-Item -ItemType Directory -Path $env:TEMP -Force | Out-Null
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class GmWindowTools {
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hwnd, out Rect rect);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hwnd);
    [DllImport("user32.dll")] public static extern bool BringWindowToTop(IntPtr hwnd);
    [DllImport("user32.dll")] public static extern bool AttachThreadInput(uint from, uint to, bool attach);
    [DllImport("kernel32.dll")] public static extern uint GetCurrentThreadId();
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hwnd, IntPtr hdc, uint flags);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint processId);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hwnd, int command);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint flags, uint dx, uint dy, uint data, UIntPtr extra);
}
'@
if ($ProcessId) {
    $process = Get-Process -Id $ProcessId -ErrorAction Stop
} else {
    $process = Get-Process -Name 'GameMaker-LTS2026' -ErrorAction Stop |
        Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
}
if (-not $process -or -not $process.MainWindowHandle) { throw 'GameMaker window not found.' }
if ($process.ProcessName -ne 'GameMaker-LTS2026') { throw 'Only GameMaker IDE windows are allowed.' }
$windowHandle = $process.MainWindowHandle
[GmWindowTools]::ShowWindow($windowHandle, 9) | Out-Null
[GmWindowTools]::SetForegroundWindow($windowHandle) | Out-Null
$shell = New-Object -ComObject WScript.Shell
$shell.AppActivate($process.Id) | Out-Null
Start-Sleep -Milliseconds 250
$foregroundHandle = [GmWindowTools]::GetForegroundWindow()
[uint32]$foregroundProcess = 0
[uint32]$foregroundThread = [GmWindowTools]::GetWindowThreadProcessId($foregroundHandle, [ref]$foregroundProcess)
if ($foregroundProcess -ne $process.Id -and ($Keys -or $ClickX -ge 0)) {
    $currentThread = [GmWindowTools]::GetCurrentThreadId()
    $attached = [GmWindowTools]::AttachThreadInput($currentThread, $foregroundThread, $true)
    try {
        [GmWindowTools]::BringWindowToTop($windowHandle) | Out-Null
        [GmWindowTools]::SetForegroundWindow($windowHandle) | Out-Null
    } finally {
        if ($attached) { [GmWindowTools]::AttachThreadInput($currentThread, $foregroundThread, $false) | Out-Null }
    }
    Start-Sleep -Milliseconds 250
    $foregroundHandle = [GmWindowTools]::GetForegroundWindow()
    [GmWindowTools]::GetWindowThreadProcessId($foregroundHandle, [ref]$foregroundProcess) | Out-Null
}
if ($foregroundProcess -ne $process.Id -and ($Keys -or $ClickX -ge 0)) { throw 'GameMaker did not gain foreground focus; no input sent.' }
$rect = New-Object GmWindowTools+Rect
if (-not [GmWindowTools]::GetWindowRect($windowHandle, [ref]$rect)) { throw 'Cannot read GameMaker bounds.' }
if ($ClickX -ge 0 -and $ClickY -ge 0) {
    if ($ClickX -ge ($rect.Right - $rect.Left) -or $ClickY -ge ($rect.Bottom - $rect.Top)) { throw 'Click is outside the GameMaker window.' }
    [GmWindowTools]::SetCursorPos($rect.Left + $ClickX, $rect.Top + $ClickY) | Out-Null
    [GmWindowTools]::mouse_event(0x0002, 0, 0, 0, [UIntPtr]::Zero)
    [GmWindowTools]::mouse_event(0x0004, 0, 0, 0, [UIntPtr]::Zero)
}
if ($Keys) { $shell.SendKeys($Keys) }
Start-Sleep -Milliseconds $WaitMs
$foregroundHandle = [GmWindowTools]::GetForegroundWindow()
[GmWindowTools]::GetWindowThreadProcessId($foregroundHandle, [ref]$foregroundProcess) | Out-Null
if ($foregroundProcess -ne $process.Id) {
    if ($Keys -or $ClickX -ge 0) {
        Write-Output 'Focus moved outside GameMaker; external window was not captured.'
        exit 0
    }
    $foregroundHandle = $windowHandle
}
if (-not [GmWindowTools]::GetWindowRect($foregroundHandle, [ref]$rect)) { throw 'Cannot read current window bounds.' }
$bitmap = New-Object System.Drawing.Bitmap ($rect.Right - $rect.Left), ($rect.Bottom - $rect.Top)
$graphics = [System.Drawing.Graphics]::FromImage($bitmap)
try {
    $hdc = $graphics.GetHdc()
    try {
        if (-not [GmWindowTools]::PrintWindow($foregroundHandle, $hdc, 2)) { throw 'GameMaker capture failed.' }
    } finally { $graphics.ReleaseHdc($hdc) }
    $bitmap.Save($Capture, [System.Drawing.Imaging.ImageFormat]::Png)
} finally {
    $graphics.Dispose()
    $bitmap.Dispose()
}
Write-Output $Capture
