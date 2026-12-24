# Test run: starts the port, takes window pictures at the given seconds, then shows the log and closes it.
#   ./tools/run.ps1 -Shots 5,15,30 -Out C:\some\folder [-Capture 40] [-Keep] [-Bin folder of the exe]
param([int[]]$Shots = @(5, 15, 30), [string]$Out = "$PSScriptRoot\..\out\shots", [int]$LogLines = 60, [int]$Capture = 0, [switch]$Keep, [string]$Bin = "$PSScriptRoot\..\out\build\release")
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class Win { [StructLayout(LayoutKind.Sequential)] public struct R { public int l,t,r,b; }
[DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out R r);
[DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f);
[DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr v);
[DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l); }
"@
[Win]::SetProcessDpiAwarenessContext([IntPtr](-4)) | Out-Null
$bin = (Resolve-Path $Bin).Path
if (-not $env:MC3_VOLUME) { $env:MC3_VOLUME = 5 }  # percent: test runs are heard by whoever is at the computer
New-Item -ItemType Directory -Force $Out | Out-Null; Remove-Item "$Out\shot_*.png"
$p = Start-Process "$bin\MC3.exe" -WorkingDirectory $bin -PassThru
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
        $b = New-Object Drawing.Bitmap $r.r, $r.b; $g = [Drawing.Graphics]::FromImage($b); $dc = $g.GetHdc()
        [Win]::PrintWindow($h, $dc, 3) | Out-Null; $g.ReleaseHdc($dc); $b.Save("$Out\shot_$s.png"); $g.Dispose(); $b.Dispose()
    }
}
if (-not $Keep -and -not $p.HasExited) { $p.CloseMainWindow() | Out-Null; if (-not $p.WaitForExit(5000)) { $p.Kill(); "killed" } }
$log = Get-ChildItem "$bin\logs\*.log" | Sort-Object LastWriteTime | Select-Object -Last 1
"--- $($log.FullName) ($((Get-Content $log).Count) lines)"; Get-Content $log -Tail $LogLines
