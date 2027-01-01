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

## 5. Mods
- `src/common/mods.cpp`: a folder each in `mods/`, with an order and an optional `mod.toml`. Zips and folders are judged by the names in them (`Judge`): files for the Xbox version, pictures for the texture packs, models of the PS2 version. The launcher installs them (`src/launcher/addons/mod_install.cpp`); no name in a zip may leave the mod's folder (`Inside` in `source.cpp`).
- `sdk/runtime/kernel/files.cpp` keeps an index of the mods' files by name (`SetOverlays`, built once at start). `src/game/mod_vfs.cpp` makes the game ask for them on the disc instead of in its archives: `0x1A2280` and `0x2B3BD0` (see game-internals).
- With `XBE_VERBOSE=1` the log has `mods: D:\...` for every file taken from a mod.

### Scripts and models
The guide for creators is [MODDING.md](../../docs/MODDING.md): change it with the interface.
- `src/modding/runtime.cpp` runs every script once in each turn of the game's loop (`mod_world::Tick`, from `debug.cpp`), on the game's thread; all it holds is for that thread alone. What a script calls
  passes by `World` (`world.h`), whose only other end is `src/game/mod_world.cpp`. An error ends the event, never the game.
- Safety: Lua is built without `io`, `os`, `package` and `debug`, and takes no compiled code; names are kept inside the mod's folder; a hook stops what runs for a second; memory is counted. Keep new
  functions to this: nothing that reads, writes or opens anything outside the mod.
- `src/game/mod_objects.cpp` draws: for each part the guest draws one triangle of its own (`0x4176E0`), marked with `scene::kModPiece`, whose vertices, program and pictures are changed on the renderer's thread
  for the model's. So shadows, rays, motion and the light of the street see it as they see the game's.
- `src/modding/solids.cpp` is what is solid. Two ways meet there: `src/game/mod_ground.cpp` adds objects to the game's own searches, by which wheels, traffic and falling people find the ground, and
  `mod_solids.cpp` pushes the bodies of cars out of walls. What the wheels can climb is left to them, or a ramp would throw the car.

### Files of the PS2 version
`src/common/ps2/` makes a mod's files the Xbox's, kept in `mods/.converted/<mod>` with the number of the converter that made them (`kVersion` in `convert.cpp`: raise it when the output changes). `convert` picks the files and where they go, `vehicle` does whole cars, `mesh`, `material` and `picture` their parts, `shared` and `pages` the parts of all vehicles, `movie` the menus, `sounds` the engines, `texts` the tables of texts, `image` is the memory a file holds: what is freed is left out of the new file and every pointer follows.
- `original_files.inc` has a fingerprint (place and content) of each file of the PS2 version's disc: what a mod only repeats is left out, for the Xbox's disc has it better. The place counts, for mods give a car the parts of another.
- A car (`<car>.pck`, `_g` for the garage, `_o` for rivals) is version `0x38E030`, the Xbox's `0x38D030`. Both are the same objects in memory, with the classes' numbers of another build, which the game writes over at load. All 282 of the disc convert: same textures, 99% of the Xbox's vertices with the same place and texture coordinates.
- The vehicle has two groups of materials, `{class, pointer to pointers, count}`: the model's (vehicle `+0xD8`) and those of the glass and the rider (`+0x385C`, on the PS2 `+0x3868`). A material's kind is `[+4] & 0x7F`; the Xbox's has the number of its effect at `+8` and the effect's values, 0x44 bytes each, at `+0x10`. Kinds `0x05`, `0x22` and `0x23` hold others. `0x1BED30` makes one by name, `0x1BF910` rebuilds those of a file, `0x4FD30` is the common part.
- A texture on the Xbox points to a block of 0x80 bytes: notes of the tool's memory, Direct3D's header at `+0x20`, the pixels at `+0x80`. Pointing to the header itself makes the game free it on the first draw.
- A texture on the PS2: TEX0 at `+0x10`, a pointer to each level at `+0x48` and every 12 bytes, pixels 0x90 after it, the palette after the last level's pixels, count of levels at `+0x86`. 8-bit ones may be in the graphics chip's order (`+0x84`). The `vp_d_` cars come from another build of the tools, with other class numbers and with levels: textures are told by their shape, not by class.
- Mods may have what no car of the disc has: 90 packets in a mesh, files whose size is no multiple of 16.

Parts of all vehicles (rims, tires, exhausts, brakes, decals, plates), `resources/vehicle/decal.pck` and `decal_g.pck` with their `.ppf`:
- A page file (`.ppf`, `.xbpf`): `pf05`, count, page size, then for each page a word: low 19 bits its sector, top 12 bits its size, both times 0x800. Pages start at `0x10000`; an item has a header of 0x20 bytes.
- A catalog is tables of rows `{class, 0, offset, file << 23 | page}`: 2 and 3 decals, 4, 5, 6 and 9 textures, 7 and 8 plates, 10 rims, 11 a list of tables, 12 bike tires, 13 brakes, 14 exhausts, 15 shared models, 16 structs (PS2 0xC0 bytes, Xbox 0xB0). Counts are at `+4`; 2, 3, 7 and 8 have a map of repeated rows at `+8`.
- A texture's levels are a piece each, its palette in the last one. Rims are four times larger on the PS2. The mod's parts are added to the disc's by `src/game/more_parts.cpp`; of two mods with a catalog, the first in the list counts.

Menus (`flash/*.pck`), Flash movies, header of 0x80 bytes, version 6:
- Same structures, but the class word last on the PS2. Symbols by kind: 1 shape, 2 clip, 3 button, 4 bitmap, 5 font, 6 text, 7 field. Red and blue are swapped in colours. The Xbox's pixels lie at multiples of 0x80 of the address.
- Font pages are 4-bit in the graphics chip's order (`Shuffled4`). A picture that is the disc's own takes the Xbox's bytes (`disc_pictures`), so that packs and our sharp icons still know it.

Texts (`fonts/*.strtbl`): word 10, ten offsets by language, 0x200, keys; for each language records `{hash, menus' bits, font, UTF-16 text, 10 bytes}` found by their hash. Languages 5 and 6 share a block. `src/common/mod_texts.cpp` joins what mods changed in `mcstrings01/02/04/08(_pal)` to `mcstrings_x` at the start, into `mods/.converted/.joined`.

Engines (`audio/banks/e_*.bnk` and `cycle_*.bnk` with a `.td`), to `audio/xbanks/<name>.xsb`, `.xwb`, `.td`:
- The PS2's bank is of Sony's sound library (`SBlk`, version 3): sounds of 12 bytes, grains of 8 (1 a tone, 4 a wobble), tones of 24 with volume, note, turn and place. Played as note 60: a note below zero is of 48 kHz, else of 44.1.
- The Xbox's are XACT's: `SDBK` 11 with cues, sounds and tracks of 88 bytes (volume at each of eight outputs), checked by CRC-16/X.25 from byte 8 on; `WBND` 3 with ADPCM in blocks of 64 samples. The game asks for a sound by its place in the `.td`. A car names its engine in its own file.
- The other banks are made of chances and steps, which XACT does in another way: not converted, nor the ten choppers' (`cycle_eld*`, `cycle_coors*`, `cycle_chopper`).
- The PS2's `.pnach` patch its executable: of no use here.

The meshes:
- A packet is a list of commands for the PS2's VIF, in batches of up to 42 vertices that end with `MSCAL` (`0x14`). `0x6C`: size of a step of the positions (2^-13 or 2^-14, by the part), then the bounds. `0x69` positions, `0x6A` normals, `0x6E` colors, `0x65` texture coordinates in 1/4096.
- The lowest bit of a normal's x cuts the strip: no triangle ends in that vertex.
- Texture coordinates may be written as steps from the one before (`0x66`, 8 bits, after `STROW` with the first and `STMOD 2`), mixed with whole ones in the same batch.
- `STCYCL` (`0x01`) with more written than read, and `STMASK` (`0x20`): one colour for a whole batch comes from the row register (`0x7E`).
