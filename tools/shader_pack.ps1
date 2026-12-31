# Writes out/build/release/shaders.bin: the compiled shaders of the port's own passes, for release.bat to put in the
# package, so that a player's first run does not compile them. It drives with every ready profile, dry and in rain, on the
# three renderers, about seven minutes. XBE_KEEP_PASSES leaves out the shaders made of the game's own programs, which are
# not ours to hand out.
#   ./tools/shader_pack.ps1
$root = (Resolve-Path "$PSScriptRoot\..").Path
$from = "$root\out\build\release"
$cards = @(145, 367, 590, 812, 1035)  # the launcher's ready profiles, from Original to Ultra
$parts = 'd3d12', 'd3d11', 'vulkan' | ForEach-Object -Parallel {
    $renderer = $_; $to = "$using:root\out\test\pack_$renderer"
    New-Item -ItemType Directory -Force "$to\hdd" | Out-Null
    Remove-Item "$to\shaders.bin", "$to\shadercache" -Recurse -Force -ErrorAction SilentlyContinue
    Copy-Item "$using:from\ReClub3.exe", "$using:from\ReClub3.dll", "$using:from\dxcompiler.dll", "$using:from\dxil.dll" $to -Force
    Copy-Item "$using:from\amd_fidelityfx_dx12.dll", "$using:from\nvngx_dlss.dll" $to -Force -ErrorAction SilentlyContinue
    Copy-Item "$using:from\hdd\*" "$to\hdd" -Recurse -Force
    # Ultra needs Direct3D 12 and would change to it
    $cards = if ($renderer -eq 'd3d12') { $using:cards } else { ($using:cards)[0..3] }
    foreach ($card in $cards) {
        foreach ($way in 'career', 'rain') {
            @("renderer = '$renderer'", 'width = 1280', 'height = 720', "display_mode = 'windowed'", 'pause_on_focus_loss = false',
                'launcher_dlss_told = true', 'language = 1') | Set-Content "$to\settings.toml"
            # a process of its own: the environment is shared between the threads of this one
            $cmd = ". '$using:root\tools\paths.ps1'; `$env:XBE_KEEP_PASSES = 1; `$env:MC3_LAUNCHER = '3:$card,500 5:play'; " +
                "`$env:MC3_INPUT = `"`$$way city+1:right_trigger:12`"; " +
                "& '$using:root\tools\run.ps1' -Bin '$to' -Shots 42 -Out '$using:root\out\shots\pack_${renderer}_${card}_$way' -LogLines 1"
            $said = pwsh -NoProfile -Command $cmd | Select-String 'exited|killed'
            if ($said) { Write-Warning "$renderer, card at $card, ${way}: $said" }
        }
    }
    "$to\shaders.bin"
} | Sort-Object

# each file: its magic number, 8 bytes, then the records
$out = [IO.File]::Create("$from\shaders.bin")
$first = $true
foreach ($part in $parts) {
    $bytes = [IO.File]::ReadAllBytes($part)
    $skip = $first ? 0 : 8; $first = $false
    $out.Write($bytes, $skip, $bytes.Length - $skip)
    "{0,6:N1} MB  {1}" -f ($bytes.Length / 1MB), (Split-Path (Split-Path $part) -Leaf)
}
$out.Close()
"{0,6:N1} MB  $from\shaders.bin" -f ((Get-Item "$from\shaders.bin").Length / 1MB)
