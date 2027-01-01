#!/bin/bash
# Builds the Linux version, on Linux or in a WSL distribution. From a folder of Windows (/mnt/...) the sources are first
# copied to the distribution's own disk, where building is several times quicker.
#   tools/linux/build.sh [targets of ninja]   CFG=1 configures again   COPY=<folder> says where the copy goes
# Needs clang and lld 20, CMake 3.25, ninja, rsync and the X11, Wayland, PulseAudio and ALSA headers
# (.claude/knowledge/linux-port.md has the list).
set -e
root=$(cd "$(dirname "$0")/../.." && pwd)
if [[ $root == /mnt/* ]]; then
    copy=${COPY:-$HOME/reclub3}
    mkdir -p "$copy"
    rsync -a --delete "$root"/{src,sdk,cmake,config,third_party,tools,CMakeLists.txt,CMakePresets.json,README.md,THIRD_PARTY.md} "$copy/"
    [ -e "$copy/assets" ] || ln -s "$root/assets" "$copy/assets"
    # the compiled shaders for the package, made on Windows by tools/shader_pack.ps1, have the same keys here
    mkdir -p "$copy/out/build/linux"
    [ ! -f "$root/out/build/release/shaders.bin" ] || cp -u "$root/out/build/release/shaders.bin" "$copy/out/build/linux/"
    root=$copy
fi
PATH=/opt/llvm/bin:$PATH  # where a compiler of LLVM's own build stands, if there is one
cd "$root"
[ -f out/build/linux/build.ninja ] && [ -z "$CFG" ] || cmake --preset linux
ninja -C out/build/linux "$@"
