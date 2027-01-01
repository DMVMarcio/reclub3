# Test run: starts the port, takes window pictures at the given seconds, then shows the log and closes it.
#   ./tools/run.ps1 -Shots 5,15,30 -Out C:\some\folder [-Capture 40] [-Keep] [-Bin folder of the exe] [-Visible]
# It runs on a desktop of its own, which Windows never shows: whoever is at the computer sees nothing of it, and keeps the
# keyboard. -Visible opens it on the screen instead.
param([int[]]$Shots = @(5, 15, 30), [string]$Out = "$PSScriptRoot\..\out\shots", [int]$LogLines = 60, [int]$Capture = 0, [switch]$Keep, [switch]$Visible, [string]$Bin = "$PSScriptRoot\..\out\build\release", [ValidateRange(0,8)][int]$Instance = 0, [ValidatePattern('^(host|[0-9.]+)$')][string]$Party)
. "$PSScriptRoot\test_window.ps1"
$bin = (Resolve-Path $Bin).Path
if (-not $env:MC3_VOLUME) { $env:MC3_VOLUME = $Visible ? 5 : 0 }  # percent: test runs are heard by whoever is at the computer
New-Item -ItemType Directory -Force $Out | Out-Null; Remove-Item "$Out\shot_*.png", "$Out\shot_*.bmp"
if (-not $env:MC3_LAUNCHER -and -not $env:MC3_INPUT) { $env:MC3_LAUNCHER = 0 }  # straight to the game
$arguments = @()
if ($Instance) { $arguments += @('--instance', $Instance) }
if ($Party -eq 'host') { $arguments += '--party-host' }
elseif ($Party) { $arguments += "--party-join=$Party" }
if (-not $Visible) {
    # a change of the monitor's resolution would be seen from any desktop
    $set = Get-Content "$bin\settings.toml" -ErrorAction SilentlyContinue
    if ($set -match '^display_mode\s*=.*fullscreen' -and $set -match '^(width|height)\s*=\s*[1-9]') {
        throw "$bin\settings.toml asks for a full screen of another size: set display_mode = 'windowed' in the copy, or use -Visible"
    }
}
if (-not $Visible) {
    # nothing draws the windows of a desktop that is not shown: the game saves its pictures itself
    $env:XBE_SHOTS = $Shots -join ','; $env:XBE_SHOT_DIR = (Resolve-Path $Out).Path
}
$p = Get-Process -Id ([TestWindow]::Start("$bin\ReClub3.exe", ($arguments -join ' '), $bin, [bool]$Visible))
$p.Handle | Out-Null  # kept, for the exit code
$sw = [Diagnostics.Stopwatch]::StartNew(); $cpu = 0
foreach ($s in ($Shots + $Capture | Where-Object { $_ } | Sort-Object -Unique)) {
    while ($sw.Elapsed.TotalSeconds -lt $s -and -not $p.HasExited) { Start-Sleep -Milliseconds 100 }
    $p.Refresh()
    if ($p.HasExited) { "exited after $([int]$sw.Elapsed.TotalSeconds) s, code $('{0:X8}' -f $p.ExitCode)"; break }
    $h = [TestWindow]::Find($p.Id)
    $c = $p.TotalProcessorTime.TotalSeconds
    "t=$s s  window='$([TestWindow]::Title($h))' responding=$($p.Responding) cpu=+$([math]::Round($c - $cpu,1))s mem=$([int]($p.WorkingSet64/1MB))MB"; $cpu = $c
    if ($s -eq $Capture) { [TestWindow]::Post($h, 0x100, 0x72) }  # F3 saves the frame
    if ($Visible) { [TestWindow]::Picture($h, "$Out\shot_$s.png") }
}
if (-not $Visible) {
    for ($i = 0; $i -lt 30 -and -not $p.HasExited -and -not (Test-Path "$Out\shot_$($Shots[-1]).bmp"); $i++) { Start-Sleep -Milliseconds 100 }
}
if (-not $Keep -and -not $p.HasExited) { [TestWindow]::Post([TestWindow]::Find($p.Id), 0x10, 0); if (-not $p.WaitForExit(5000)) { $p.Kill(); "killed" } }
foreach ($bmp in Get-ChildItem $Out -Filter 'shot_*.bmp') {
    $b = [Drawing.Bitmap]::new($bmp.FullName); $b.Save([IO.Path]::ChangeExtension($bmp.FullName, 'png')); $b.Dispose(); Remove-Item $bmp
}
$suffix = if ($Instance -gt 1) { "-$Instance" } else { '' }
$log = Get-Item "$bin\logs\mc3$suffix.log"
"--- $($log.FullName) ($((Get-Content $log).Count) lines)"; Get-Content $log -Tail $LogLines
