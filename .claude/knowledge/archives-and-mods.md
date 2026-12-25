# Subsystem Deep Dive: Game Archives & Mods

## 1. Asset Layout (`assets/`)
| Archive | Contents (verified by listing) |
| :--- | :--- |
| `assets_x.dat` | Cutscenes, all tuning (`tune/`), animations, fonts and texts, shader libraries |
| `assets_x.dat_1` | Pedestrians, shared vehicle textures, service vehicles, city data, font textures |
| `assets_x.dat_2` | Ready-made player vehicles: `resources/vehicle/*.xbck` |
| `assets_x.dat_3`, `_4`, `_5` | San Diego, Atlanta, Detroit props and city resources |
| `banks.dat` | Magic `DAVE`, plain names: sound banks only (`.xwb`, `.td`) |

Loose folders: `audio/XStreams`, `flash/` (menu backgrounds and vehicle pictures, `.xbck`), `media/`, `resources/`, `video/`.

Entries of `assets_x.dat` that matter for the roadmap:
- `tune/ui/<variant>/<language>/*.ui`: menu and HUD layouts, **plain text**. Variants include `xbox`, `xboxws` (widescreen) and `ingame`; languages `en`, `de`, `fr`, `it`, `jp`…
- `fonts/mcstrings.txt`: every text of the game, a tab-separated UTF-16LE table (`identifier`, `font`, `lan…`); `.strtbl` files are the compiled tables.
- `tune/vehicle/`: per-vehicle files (`customdata/<vehicle>.carcfg`, `.damage`, `.mccarcustom`, `.vehaudio`, `.vehcamshake`…). `tune/camera/<vehicle>_*.camtrackcs`: chase cameras. Vehicles are named `vp_<maker>_<model>_<year>`.

## 2. Archive Format (`tools/dave.py`)
- Header: magic (`Dave` or `DAVE`), entry count, table bytes, name bytes, all little-endian `u32`. The table starts at `0x800`, the names follow it.
- Entry, 16 bytes: name offset, data offset, size, stored size. Stored smaller than size means raw deflate.
- `Dave` names are packed in 6-bit codes, least significant bits first, alphabet `\0 #$()-./?0-9_a-z~`.
- A first code `c >= 0x38` means a shared prefix with the **previous entry in table order**: length = `(second - 32) * 8 + (c - 0x38)`.
- Verified: no duplicate names in the six archives; extracted files are readable. Code 48 is unknown (6 cutscene names).

`src/common/archive.cpp` reads the same format inside the port, from the folder or from the disc image.

### Fonts
- `fonts/<name>.fonttex` (`assets_x.dat`): glyph count at 44, then 10 bytes a glyph: `u32` character, `u8` x, y, width, height, `s8` top, `s8` narrowing; then the page count and the last glyph of each page.
- `fonts/texture_x/<name>_0N.tex` (`assets_x.dat_1`), one a page, and the outline with an `s` at the end: 14-byte header with width, height and format (14 = 8-bit, 16 = 4-bit palette), BGRA palette, pixels.
- `smallspace` is the menus' and has the controller's buttons among its characters; `bigstencil` is the titles'. Reader: `src/menu/game_font.cpp`.

## 3. Textures of the PS2 Version
- PCSX2 names a texture `<hash of its data>-<hash of its palette>-<bits>`, without the middle part when it has no palette. In the bits: format 0-5, width 6-9 and height 10-13 as powers of two. `src/common/pcsx2_names.inc` maps the two hashes, folded into one number, to our keys (`tools/pcsx2_names.py`).
- An `.xbck` holds D3D texture headers (20 bytes: common, data, lock, format, size) and pixels by address: the first texture's lie right after its header, aligned to 128, the others' at the same distance from their address.
- An `.xbpf` (`resources/vehicle`) is a file of pages of one size, `pageno,offset,name,type,size` in the `.xbpmap` beside it; pixels follow each header, aligned to 128. `decal` and `decal_g` hold `gfxImage` instead, 8-bit with a palette.

## 4. The Player's Add-ons
- A folder of add-ons (`addons` beside the exe, and the player's own) has a subfolder for each kind: `textures`, `music`.
- In `music` each folder is a station with all songs under it, and the songs beside them are one more, `.` in the settings. A station takes 500 songs, the list of every kind 1000: the game keeps each name in its memory. Settings: `[[music]]` with `folder`, `on`, `linked`, `left_out`.
- `.installing` in either is a copy under way, cleaned at the launcher's start.

## 5. Mods (planned, roadmap item 8)
- Goal: a `mods/` folder where a loose file with the same path wins over the archive, which is also the basis for `.hostfs`-style mods.
- The place to intercept is the game's own file layer, above the kernel's file calls: compressed entries never reach the kernel by name. That layer is **not mapped yet**.
- Models and textures made for the PS2 or PSP versions use other formats; only format-neutral files can be shared.
