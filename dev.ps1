# Development build: finds Visual Studio, CMake, Ninja and Clang, then runs CMake.
#   ./dev.ps1                      configure and build everything
#   ./dev.ps1 -Target xbe_symbols  build one target
#   ./dev.ps1 -Exec "cmd line"     run a command inside the build environment
param([string]$Preset = "release", [string]$Target = "", [string]$Exec = "")
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$roots = & $vswhere -all -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -version "[17.0,19.0)" -property installationPath
$cm = "Common7\IDE\CommonExtensions\Microsoft\CMake"
$vs = $roots | Where-Object { Test-Path "$_\$cm\CMake\bin\cmake.exe" } | Select-Object -First 1
if (-not $vs) { throw "Visual Studio 2022 with the C++ and CMake components was not found" }
foreach ($line in cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set") {
    if ($line -match '^([^=]+)=(.*)$') { Set-Item "env:$($matches[1])" $matches[2] }
}
$llvm = Get-ChildItem "$PSScriptRoot\archives\tools\llvm\clang+llvm-*" -Directory -ErrorAction SilentlyContinue | Select-Object -First 1
$env:PATH = "$vs\$cm\CMake\bin;$vs\$cm\Ninja;$env:PATH"
if ($llvm) { $env:PATH = "$($llvm.FullName)\bin;$env:PATH" }
if (-not (Get-Command clang++ -ErrorAction SilentlyContinue)) { throw "clang++ was not found" }
if ($Exec) { cmd /c $Exec; exit $LASTEXITCODE }
cmake --preset $Preset; if ($LASTEXITCODE) { exit $LASTEXITCODE }
if ($Target) { cmake --build "out/build/$Preset" --target $Target } else { cmake --build "out/build/$Preset" }
exit $LASTEXITCODE
