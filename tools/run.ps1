# Test run: starts the port, takes window pictures at the given seconds, then shows the log and closes it.
#   ./tools/run.ps1 -Shots 5,15,30 -Out C:\some\folder [-Capture 40] [-Keep] [-Bin folder of the exe]
param([int[]]$Shots = @(5, 15, 30), [string]$Out = "$PSScriptRoot\..\out\shots", [int]$LogLines = 60, [int]$Capture = 0, [switch]$Keep, [string]$Bin = "$PSScriptRoot\..\out\build\release", [ValidateRange(0,8)][int]$Instance = 0, [ValidatePattern('^(host|[0-9.]+)$')][string]$Party)
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class Win { [StructLayout(LayoutKind.Sequential)] public struct R { public int l,t,r,b; }
[DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out R r);
[DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f);
[DllImport("user32.dll")] public static extern IntPtr GetDC(IntPtr h);
[DllImport("user32.dll")] public static extern int ReleaseDC(IntPtr h, IntPtr dc);
[DllImport("gdi32.dll")] public static extern IntPtr CreateCompatibleDC(IntPtr dc);
[DllImport("gdi32.dll")] public static extern IntPtr CreateCompatibleBitmap(IntPtr dc, int w, int h);
[DllImport("gdi32.dll")] public static extern IntPtr SelectObject(IntPtr dc, IntPtr o);
[DllImport("gdi32.dll")] public static extern bool DeleteObject(IntPtr o);
[DllImport("gdi32.dll")] public static extern bool DeleteDC(IntPtr dc);
[DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr v);
[DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l); }
"@
[Win]::SetProcessDpiAwarenessContext([IntPtr](-4)) | Out-Null
$bin = (Resolve-Path $Bin).Path
if (-not $env:MC3_VOLUME) { $env:MC3_VOLUME = 5 }  # percent: test runs are heard by whoever is at the computer
New-Item -ItemType Directory -Force $Out | Out-Null; Remove-Item "$Out\shot_*.png"
if (-not $env:MC3_LAUNCHER -and -not $env:MC3_INPUT) { $env:MC3_LAUNCHER = 0 }  # straight to the game
$launch = @{FilePath = "$bin\ReClub3.exe"; WorkingDirectory = $bin; PassThru = $true}
$arguments = @()
if ($Instance) { $arguments += @('--instance', $Instance) }
if ($Party -eq 'host') { $arguments += '--party-host' }
elseif ($Party) { $arguments += "--party-join=$Party" }
if ($arguments.Count) { $launch.ArgumentList = $arguments }
$p = Start-Process @launch
$sw = [Diagnostics.Stopwatch]::StartNew(); $cpu = 0
foreach ($s in ($Shots + $Capture | Where-Object { $_ } | Sort-Object -Unique)) {
    while ($sw.Elapsed.TotalSeconds -lt $s -and -not $p.HasExited) { Start-Sleep -Milliseconds 100 }
    $p.Refresh()
    if ($p.HasExited) { "exited after $([int]$sw.Elapsed.TotalSeconds) s, code $('{0:X8}' -f $p.ExitCode)"; break }
    $h = $p.MainWindowHandle; $r = New-Object Win+R
    $c = $p.TotalProcessorTime.TotalSeconds
    "t=$s s  window='$($p.MainWindowTitle)' responding=$($p.Responding) cpu=+$([math]::Round($c - $cpu,1))s mem=$([int]($p.WorkingSet64/1MB))MB"; $cpu = $c
    if ($s -eq $Capture) { [Win]::PostMessage($h, 0x100, [IntPtr]0x72, [IntPtr]1) | Out-Null }  # F3 saves the frame
    if ($h -ne 0 -and [Win]::GetClientRect($h, [ref]$r) -and $r.r -gt 0) {
        # plain GDI: a Graphics of GDI+ takes one dark colour for untouched and leaves black holes in night skies
        $screen = [Win]::GetDC(0); $dc = [Win]::CreateCompatibleDC($screen); $hb = [Win]::CreateCompatibleBitmap($screen, $r.r, $r.b)
        $old = [Win]::SelectObject($dc, $hb); [Win]::PrintWindow($h, $dc, 3) | Out-Null; [Win]::SelectObject($dc, $old) | Out-Null
        $b = [Drawing.Image]::FromHbitmap($hb); $b.Save("$Out\shot_$s.png"); $b.Dispose()
        [Win]::DeleteObject($hb) | Out-Null; [Win]::DeleteDC($dc) | Out-Null; [Win]::ReleaseDC(0, $screen) | Out-Null
    }
}
if (-not $Keep -and -not $p.HasExited) { $p.CloseMainWindow() | Out-Null; if (-not $p.WaitForExit(5000)) { $p.Kill(); "killed" } }
$suffix = if ($Instance -gt 1) { "-$Instance" } else { '' }
$log = Get-Item "$bin\logs\mc3$suffix.log"
"--- $($log.FullName) ($((Get-Content $log).Count) lines)"; Get-Content $log -Tail $LogLines
