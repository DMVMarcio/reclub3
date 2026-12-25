# Runs several scripted inputs at once, each in its own copy of the port under out/test. Pictures land in
# out/shots/<name>; tools/sheet.py puts them side by side.
#   ./tools/scenarios.ps1 -Inputs @{ arcade = "3:start ..."; garage = "..." } -Shots 42,50
# -Settings changes lines of settings.toml in one copy: -Settings @{ garage = "language = 3", "fps_cap = 60" }
param([hashtable]$Inputs, [int[]]$Shots = @(60), [hashtable]$Settings = @{})
$root = (Resolve-Path "$PSScriptRoot\..").Path
$Inputs.GetEnumerator() | ForEach-Object -ThrottleLimit 4 -Parallel {
    $n = $_.Key; $script = $_.Value; $from = "$using:root\out\build\release"; $to = "$using:root\out\test\$n"
    New-Item -ItemType Directory -Force "$to\hdd" | Out-Null
    Copy-Item "$from\MC3.exe", "$from\MC3.dll", "$from\dxcompiler.dll", "$from\dxil.dll", "$from\settings.toml" $to -Force
    Copy-Item "$from\amd_fidelityfx_dx12.dll", "$from\nvngx_dlss.dll" $to -Force -ErrorAction SilentlyContinue
    Copy-Item "$from\hdd\*" "$to\hdd" -Recurse -Force
    foreach ($line in ($using:Settings)[$n]) {
        $key = ($line -split "=")[0].Trim()
        $kept = @(Get-Content "$to\settings.toml" | Where-Object { $_ -notmatch "^$key\s*=" })
        @($line) + $kept | Set-Content "$to\settings.toml"
    }
    # a process of its own: the environment is shared between the threads of this one
    $cmd = "`$env:MC3_INPUT = '$script'; `$env:XBE_PERF = 5; & '$using:root\tools\run.ps1' -Bin '$to' -Shots $($using:Shots -join ',') -Out '$using:root\out\shots\$n' -LogLines 1"
    $o = pwsh -NoProfile -Command $cmd
    "=== $n"; $o | Select-String "exited|killed|Exit"; Get-Content "$to\logs\mc3.log" | Select-String "perf:|error" | Select-Object -Last 6 | ForEach-Object Line
}
