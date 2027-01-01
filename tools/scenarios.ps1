# Runs several scripted inputs at once, each in its own copy of the port under out/test. Pictures land in
# out/shots/<name>; tools/sheet.py puts them side by side.
#   ./tools/scenarios.ps1 -Inputs @{ arcade = "3:start ..."; garage = "..." } -Shots 42,50
# -Settings changes lines of settings.toml in one copy: -Settings @{ garage = "language = 3", "fps_cap = 60" }
# -Instances assigns the runtime's loopback addresses to test copies, using separate guest disks and logs.
# -Party starts a party for a copy ('host') or joins a host at the given IPv4 address.
param([hashtable]$Inputs, [int[]]$Shots = @(60), [hashtable]$Settings = @{}, [hashtable]$Instances = @{}, [hashtable]$Party = @{})
$root = (Resolve-Path "$PSScriptRoot\..").Path
$Inputs.GetEnumerator() | ForEach-Object -ThrottleLimit 4 -Parallel {
    $n = $_.Key; $script = $_.Value; $from = "$using:root\out\build\release"; $to = "$using:root\out\test\$n"
    $instance = [int]($using:Instances)[$n]
    if ($instance -lt 0 -or $instance -gt 8) { throw "Invalid instance for ${n}. Expected 0 through 8." }
    $partyRole = ($using:Party)[$n]
    if ($partyRole -and $partyRole -notmatch '^(host|[0-9.]+)$') { throw "Invalid party role for ${n}. Expected host or IPv4." }
    $suffix = if ($instance -gt 1) { "-$instance" } else { '' }
    $disk = if ($instance -gt 1) { "hdd$instance" } else { 'hdd' }
    New-Item -ItemType Directory -Force "$to\$disk" | Out-Null
    Copy-Item "$from\ReClub3.exe", "$from\ReClub3.dll", "$from\dxcompiler.dll", "$from\dxil.dll", "$from\settings.toml" $to -Force
    Copy-Item "$from\amd_fidelityfx_dx12.dll", "$from\nvngx_dlss*.dll", "$from\sl.*.dll" $to -Force -ErrorAction SilentlyContinue
    Copy-Item "$from\hdd\*" "$to\$disk" -Recurse -Force
    # never the player's own full screen, which changes the monitor's resolution for a copy of another size
    foreach ($line in @("display_mode = 'windowed'") + ($using:Settings)[$n]) {
        if (-not $line) { continue }
        $key = ($line -split "=")[0].Trim()
        $kept = @(Get-Content "$to\settings.toml" | Where-Object { $_ -notmatch "^$key\s*=" })
        @($line) + $kept | Set-Content "$to\settings.toml"
    }
    # a process of its own: the environment is shared between the threads of this one
    $cmd = "`$env:MC3_INPUT = '$script'; `$env:XBE_PERF = 5; & '$using:root\tools\run.ps1' -Bin '$to' -Shots $($using:Shots -join ',') -Out '$using:root\out\shots\$n' -LogLines 1 -Instance $instance"
    if ($partyRole) { $cmd += " -Party '$partyRole'" }
    $o = pwsh -NoProfile -Command $cmd
    "=== $n"; $o | Select-String "exited|killed|Exit"; Get-Content "$to\logs\mc3$suffix.log" | Select-String "perf:|error" | Select-Object -Last 6 | ForEach-Object Line
}
