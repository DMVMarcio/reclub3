#!/bin/sh
# Puts ReClub 3 in the applications menu of this user, from the folder this file is in; run it again after moving the
# folder. To undo it, delete the file it names.
here=$(cd "$(dirname "$0")" && pwd)
to=${XDG_DATA_HOME:-$HOME/.local/share}/applications
mkdir -p "$to"
cat > "$to/ReClub3.desktop" <<END
[Desktop Entry]
Type=Application
Name=ReClub 3
Comment=Midnight Club 3: DUB Edition Remix, native
Exec="$here/ReClub3"
Path=$here
Icon=$here/lib/icon.png
Categories=Game;
StartupWMClass=ReClub3
END
echo "$to/ReClub3.desktop"
