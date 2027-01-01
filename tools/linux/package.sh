#!/bin/bash
# The Linux package, from the build in out/build/linux: one folder, ReClub3, in a .tar.gz. The launcher of a player's
# copy finds its updates by "linux" in the file's name. Nothing of the game goes in it: the first start builds its code.
#   tools/linux/package.sh <version> <folder with the small clang-20 and lld of tools/linux/toolchain.sh> [folder to write in]
set -e
version=$1 compiler=$2
root=$(cd "$(dirname "$0")/../.." && pwd)
build=$root/out/build/linux to=${3:-$root/out}
[ -x "$compiler/clang-20" ] && [ -x "$compiler/lld" ] || { echo "no compiler in $compiler: tools/linux/toolchain.sh makes it"; exit 1; }
# a library that a player's system may not have would stop the program before it can say so
for file in "$build/ReClub3" "$build/compiler/xbe_recomp" "$compiler/clang-20" "$compiler/lld"; do
    if ldd "$file" | grep -vqE 'linux-vdso|ld-linux|lib(c|m|dl|pthread|rt)\.so'; then echo "$file asks for more than the C library:"; ldd "$file"; exit 1; fi
done
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
folder=$work/ReClub3
mkdir -p "$folder/assets" "$folder/compiler" "$folder/lib"
strip -o "$folder/ReClub3" "$build/ReClub3"
strip -o "$folder/compiler/xbe_recomp" "$build/compiler/xbe_recomp"
cp "$compiler/clang-20" "$compiler/lld" "$build"/compiler/{ReClub3.exports,LLVM-LICENSE.txt} "$folder/compiler/"
cp -r "$build"/compiler/{config,include,xdk} "$folder/compiler/"
cp "$build/lib/libdxcompiler.so" "$build/lib/icon.png" "$folder/lib/"
# what DLSS is called through; NVIDIA's own libraries are for the launcher to get
[ ! -f "$build/lib/libReClub3-ngx.so" ] || strip -o "$folder/lib/libReClub3-ngx.so" "$build/lib/libReClub3-ngx.so"
if [ -f "$build/shaders.bin" ]; then cp "$build/shaders.bin" "$folder/"; else echo "without shaders.bin"; fi
cp "$root"/README.md "$root"/THIRD_PARTY.md "$root"/src/menu/fonts/OFL-Barlow.txt \
    "$root"/sdk/THIRD_PARTY.txt "$folder/"
cp "$root/tools/linux/add-to-menu.sh" "$folder/"
# sources copied from Windows have every file executable
chmod -R u=rwX,go=rX "$folder"
find "$folder" -type f ! -name '*.sh' ! -path "$folder/ReClub3" ! -path "$folder/compiler/*" -exec chmod 644 {} +
find "$folder/compiler" -type f ! -name clang-20 ! -name lld ! -name xbe_recomp -exec chmod 644 {} +
mkdir -p "$to"
name=ReClub3-v$version-Linux-x64.tar.gz
tar -C "$work" --owner=0 --group=0 --sort=name -czf "$to/$name" ReClub3
if tar -tzf "$to/$name" | grep -iE '\.(iso|xbe|so\.dbg)$|ReClub3\.so|/work/|generated|settings\.toml|/hdd/|/logs/|assets/.|libnvidia'; then
    rm "$to/$name"; echo "these do not belong in a package"; exit 1
fi
ls -la "$to/$name"
