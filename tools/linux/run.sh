#!/bin/bash
# A test run on Linux, on a screen of its own (Xvfb): pictures at the given seconds, then the log's end.
#   MC3_INPUT="..." tools/linux/run.sh <name> <seconds,seconds,...>
# It runs a copy in ~/reclub3-test/<name>, whose saves start as those of ~/reclub3-test/hdd. LOW=1 turns the effects off,
# which a card simulated by the processor needs to keep up; SCREEN=<wide>x<high> is 1280x720 otherwise. Pictures go to
# out/shots/<name>. MORE="key = value;..." are more lines of its settings, ARGS="--instance 2 ..." go to the program, MODS=<folder>
# is its folder of mods. MC3_LAUNCHER=0 leaves the launcher out, tools/paths.ps1 has the ways into the game.
set -e
name=$1 shots=$2
root=$(cd "$(dirname "$0")/../.." && pwd)
build=${BUILD:-$([[ $root == /mnt/* ]] && echo "$HOME/reclub3" || echo "$root")/out/build/linux}
pictures=$root/out/shots/$name copy=$HOME/reclub3-test/$name
mkdir -p "$pictures" "$copy"
rm -f "$pictures"/shot_*.png
cp "$build/ReClub3" "$build/ReClub3.so" "$copy/"
for each in assets compiler lib; do ln -sfn "$build/$each" "$copy/$each"; done
[ -e "$build/assets" ] || ln -sfn "$(cd "$build/../../.." && pwd)/assets" "$copy/assets"
[ -d "$copy/hdd" ] || ! [ -d "$HOME/reclub3-test/hdd" ] || cp -r "$HOME/reclub3-test/hdd" "$copy/"
if [ -n "$LOW" ]; then
    printf '%s\n' "msaa = 1" "anisotropic_filtering = 1" "colour_style = 0" "hdr_lighting = false" "natural_glow = false" \
        "draw_distance = 100" "car_detail = 100" "people_distance = 100" "people_many = 100" "picture_sharp = false" \
        "vsync = false" > "$copy/settings.toml"
    grep -oE 'effect_[a-z_]+' "$root/src/common/game_info.cpp" | sort -u | sed 's/$/ = false/' >> "$copy/settings.toml"
fi
[ -z "$MORE" ] || echo "$MORE" | tr ';' '\n' >> "$copy/settings.toml"
[ -z "$MODS" ] || ln -sfn "$(realpath "$MODS")" "$copy/mods"
display=:$((90 + RANDOM % 900))
Xvfb $display -screen 0 "${SCREEN:-1280x720}x24" > /dev/null 2>&1 &
screen=$!
sleep 1
cd "$copy"
unset WAYLAND_DISPLAY
DISPLAY=$display SDL_VIDEODRIVER=x11 MC3_VOLUME=${MC3_VOLUME:-5} ./ReClub3 $ARGS > said.txt 2>&1 &
game=$!
trap 'kill $game $screen 2> /dev/null' EXIT
start=$SECONDS
for at in ${shots//,/ }; do
    while ((SECONDS - start < at)) && kill -0 $game 2> /dev/null; do sleep 0.1; done
    kill -0 $game 2> /dev/null || break
    DISPLAY=$display import -window root "$pictures/shot_$at.png"
done
kill $game 2> /dev/null || echo "it ended by itself"
code=0
wait $game || code=$?
echo "code $code"
tail -n "${LINES_OF_LOG:-20}" "$(ls -t logs/mc3*.log | head -1)"
