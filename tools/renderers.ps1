# Runs the same scripted input on every renderer at once, each in its own copy of the port under out/test, and prints
# their frame times. Pictures land in out/shots/<renderer>.
#   $env:MC3_INPUT = "..."; ./tools/renderers.ps1 -Shots 60,64 [-Renderers d3d12,vulkan]
param([int[]]$Shots = @(60, 64), [string[]]$Renderers = @("d3d12", "d3d11", "vulkan"))
$root = (Resolve-Path "$PSScriptRoot\..").Path
$env:XBE_PERF = 5
$Renderers | ForEach-Object -ThrottleLimit 3 -Parallel {
    $r = $_; $from = "$using:root\out\build\release"; $to = "$using:root\out\test\$r"
    New-Item -ItemType Directory -Force "$to\hdd" | Out-Null
    Copy-Item "$from\ReClub3.exe", "$from\ReClub3.dll", "$from\dxcompiler.dll", "$from\dxil.dll" $to -Force
    Copy-Item "$from\amd_fidelityfx_dx12.dll", "$from\nvngx_dlss*.dll", "$from\sl.*.dll" $to -Force -ErrorAction SilentlyContinue
    Copy-Item "$from\hdd\*" "$to\hdd" -Recurse -Force
    @("renderer = `"$r`"", 'display_mode = "windowed"', 'width = 1280', 'height = 720', 'pause_on_focus_loss = false') | Set-Content "$to\settings.toml"
    $o = & "$using:root\tools\run.ps1" -Bin $to -Shots $using:Shots -Out "$using:root\out\shots\$r" -LogLines 1
    $log = Get-Content "$to\logs\mc3.log"
    "=== $r"; $o | Select-String "exited|killed|Exit"; $log | Select-String "perf:|error|adapter|failed" | ForEach-Object Line
}
