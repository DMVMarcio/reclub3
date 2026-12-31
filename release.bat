@echo off
set "GAME_EXE=ReClub3"
set "RELEASE_NAME=ReClub3-v1.0.3-Windows-x64"
if not "%~1"=="" set "RELEASE_NAME=%~1"
cd /d "%~dp0"
set "OUT=out\build\release"
set "D3DCOMPILER=%ProgramFiles(x86)%\Windows Kits\10\Redist\D3D\x64\d3dcompiler_47.dll"
if not exist "%D3DCOMPILER%" (echo d3dcompiler_47.dll not found: install the Windows SDK from the Visual Studio Installer & exit /b 1)
rem the Visual C++ runtime beside the executable, so a fresh Windows install needs nothing more
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VSDIR=%%i"
for /d %%v in ("%VSDIR%\VC\Redist\MSVC\1*") do for /d %%c in ("%%v\x64\Microsoft.VC*.CRT") do set "VCRUNTIME=%%c"
if not exist "%VCRUNTIME%\vcruntime140.dll" (echo Visual C++ runtime not found: install Visual Studio with the C++ workload & exit /b 1)
if not exist "%OUT%\%GAME_EXE%.exe" call build.bat || exit /b 1
rem the configure step writes where the SDK is
if not exist "%OUT%\sdk_dir.txt" cmake --preset release >nul || exit /b 1
if not exist "%OUT%\sdk_dir.txt" echo %OUT%\sdk_dir.txt was not written, update the SDK. && exit /b 1
set /p SDK=<out\build\release\sdk_dir.txt
set "SEVENZIP="
for /f "delims=" %%z in ('where 7z 2^>nul') do if not defined SEVENZIP set "SEVENZIP=%%z"
if not defined SEVENZIP if exist "%USERPROFILE%\scoop\shims\7z.exe" set "SEVENZIP=%USERPROFILE%\scoop\shims\7z.exe"
if not defined SEVENZIP if exist "%ProgramFiles%\7-Zip\7z.exe" set "SEVENZIP=%ProgramFiles%\7-Zip\7z.exe"
if not defined SEVENZIP if exist "%ProgramFiles(x86)%\7-Zip\7z.exe" set "SEVENZIP=%ProgramFiles(x86)%\7-Zip\7z.exe"
if not defined SEVENZIP (echo 7z.exe not found in PATH, Scoop, or Program Files: install 7-Zip & exit /b 1)
del /q "%RELEASE_NAME%.zip" 2>nul
rem an empty assets folder beside the exe, where the game (files or .iso) goes
rd /s /q "%OUT%\release" 2>nul
mkdir "%OUT%\release\assets"
rem only the runtime DLLs the executables import; xbe_recomp.exe needs its own copy, Windows only looks beside the
rem exe it starts
del /q "%OUT%\compiler\*.dll" 2>nul
for %%f in (msvcp140 vcruntime140) do copy /y "%VCRUNTIME%\%%f.dll" "%OUT%\compiler\" >nul
rem AMD's FSR 3 may go along; NVIDIA's DLSS stays out, the launcher downloads it for the player (see THIRD_PARTY.md)
set "UPSCALER="
if exist "%OUT%\amd_fidelityfx_dx12.dll" set "UPSCALER=".\%OUT%\amd_fidelityfx_dx12.dll""
rem the compiled shaders of our own passes, which spare a player's first run from compiling them
set "SHADERS="
if exist "%OUT%\shaders.bin" (set "SHADERS=".\%OUT%\shaders.bin"") else echo without shaders.bin: tools\shader_pack.ps1 makes it
rem the compiler folder without its work folder: no game code goes in the zip, the first start builds it
"%SEVENZIP%" a "%RELEASE_NAME%.zip" ".\%OUT%\%GAME_EXE%.exe" ".\%OUT%\release\assets" ".\%OUT%\compiler" ".\%OUT%\dxcompiler.dll" ".\%OUT%\dxil.dll" .\recomplauncher.json .\README.md .\THIRD_PARTY.md .\src\menu\fonts\OFL-Barlow.txt %UPSCALER% %SHADERS% "%SDK%\THIRD_PARTY.txt" "%D3DCOMPILER%" "%VCRUNTIME%\msvcp140.dll" "%VCRUNTIME%\msvcp140_atomic_wait.dll" "%VCRUNTIME%\msvcp140_2.dll" "%VCRUNTIME%\vcruntime140.dll" "%VCRUNTIME%\vcruntime140_1.dll" -xr!work
