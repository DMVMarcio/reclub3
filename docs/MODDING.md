# Making Mods for ReClub 3

A mod is a folder in `mods/`, beside `ReClub3.exe`. It can do any of these, alone or together:

- **Replace the game's files**: cars, parts, tuning, menus, texts, sounds. Put each with its own path (`tune/vehicle/...`); files of the
  PlayStation 2 version are converted.
- **Bring things of its own into the game**, with scripts: 3D models made in Blender, with animations, lights, sounds, things the cars crash into and
  drive on, text on the screen, a camera, rules and game modes of your own.

This guide is about the second. No programming tools are needed: a text editor is enough, and Blender for models.

## Try the example first

1. Copy [`examples/mods/colossus`](../examples/mods/colossus) into the `mods/` folder.
2. Turn it on in the launcher (**Addons > Mods**) and play until you drive in a city.
3. Press **G**: a giant comes for your car. **H** puts a crate before it, **J** a ramp.

Leave the game open, change `SPEED` in `scripts/main.lua`, and save: the mod starts again by itself.

## Your first mod

```
mods/
  my_mod/
    mod.toml            its name and who made it
    scripts/main.lua    what it does
    models/             .glb or .gltf
    sounds/             .wav, .mp3, .ogg or .flac
```

`mod.toml`:

```toml
name = "My mod"
author = "Me"
version = "1.0"
description = "Shown in the launcher."
```

`scripts/main.lua`:

```lua
function on_key(key)
    if key == "k" and world.driving then
        local car = cars.player()
        car:push(vec3(0, 8, 0))     -- up, at 8 metres a second
        tell("Jump!")
    end
end
```

Press K while driving and the car jumps. To share a mod, put its folder in a `.zip`: the launcher installs it.

Mistakes appear on the screen with the file and the line, and in `logs/mc3.log`. A script that fails 20 times is stopped until it is saved again.

## How it works

Scripts are in [Lua 5.4](https://www.lua.org/manual/5.4/). Lengths are metres, angles degrees, times seconds. `y` is up.

**Headings**: 0 looks along +z and 90 along +x. `direction(heading)` gives the vector.

**Events** are functions with these names. `on("city", f)` adds more than one.

| Function | When |
| --- | --- |
| `on_start()` | the mod starts |
| `on_city()` | a city or a race can be driven in |
| `on_leave()` | it ends; the mod's objects, lights and sounds are gone |
| `on_stop()` | the mod is about to start again |
| `on_update(dt)` | each frame of play, `dt` seconds after the last; not in a pause |
| `on_frame(seconds)` | each frame, also in menus |
| `on_draw()` | each frame, to draw on the screen |
| `on_key(key)`, `on_key_up(key)` | a key, with its name in the settings (`"g"`, `"f5"`, `"space"`) |
| `on_hit(object, other, speed)` | one of the mod's solid objects and a car or a person met; `other.kind` tells which |

**Time.** Events other than `on_update`, `on_frame` and `on_draw` may wait:

```lua
function on_city()
    wait(5)
    tell("Three")  wait(1)
    tell("Go!")
    every(10, function() player.give(100) end)
end
```

`start(f)` runs something beside the rest, and `after(seconds, f)` and `every(seconds, f)` later; each returns a handle with `:cancel()`, and a
function of `every` that returns `false` ends. `wait_until(f, longest)` waits for a condition. `now()` is the mod's own clock.

**Vectors**: `vec3(x, y, z)`, with `+ - * /` and `:length()`, `:distance(to)`, `:normalized()`, `:dot(v)`, `:cross(v)`, `:lerp(to, share)`, `:flat()` (without
height), `:heading()`, `:turned(degrees)`. Where a place is asked for, anything with a position will do.

## Objects

```lua
local tower = world.object{
    model = "models/tower.glb", position = vec3(100, 0, 50), heading = 90, scale = 2,
    animation = "spin", solid = "mesh", color = "#ffcc88",
}
tower:to_ground()
```

| Field | |
| --- | --- |
| `position`, `heading`, `pitch`, `roll`, `scale` | `scale` is a number or a `vec3` |
| `color`, `alpha`, `glow` | a tint (`"#rrggbb"` or `{r, g, b}` from 0 to 1), 0 to 1, and light of its own |
| `visible`, `shadow`, `draw_distance` | |
| `solid` | see below |
| `push` | how hard it throws what it runs into, 1 by default |
| `animation`, `animation_time`, `animation_speed`, `finished` | `animation` is only read; see `:play` |
| `velocity`, `forward`, `low`, `high`, `alive` | only read |

`:play(name, {loop = true, fade = 0.25, speed = 1})`, `:stop()`, `:animations()`, `:bone(name)` (where it is now), `:look_at(place)`, `:walk_to(place, speed, dt, turning)`
(a step; true once there), `:to_ground(above)`, `:distance(to)`, `:remove()`. You may keep fields of your own in an object.

**Solid** objects stop cars, throw them when they move, and hold them up:

- `"box"`: the model's box. Turned with `pitch`, it is already a ramp.
- `"capsule"`: a pillar with round ends, for creatures.
- `"mesh"`: every triangle of the model, as it stands without an animation. For ramps, bridges, tracks and buildings to drive into.
- `{shape = "box", low = vec3(...), high = vec3(...)}`: a box or a capsule of your own size, in the model's metres.
- `false`: nothing.

Cars drive on anything that is solid, and what moves takes along what stands on it: a platform can be a lift. Keep the first edge of a ramp at or under the
road. For a big model, a second object of few triangles with `visible = false` and `solid = "mesh"` is lighter than the one that is seen.

**Lights**: `world.light{position = ..., color = "#ff8040", power = 1, range = 20}`; change its fields at any time, `:remove()`. With `follow = object, offset = vec3(...)`
it goes along.

### Models from Blender

Export with **File > Export > glTF 2.0 (.glb)** and leave **+Y Up** on. The front of a model is what looks along **-Y** in Blender. One unit is a metre.

- Read: base colour and its picture, emission, roughness, metallic, transparency (blend and mask), vertex colours, two-sided faces, bones with up to four to a vertex,
  and animations of bones and of objects. Apply modifiers as you export.
- Not read: normal maps, shape keys, and compressed files (Draco, Meshopt, KTX2, WebP).
- Each action is an animation with its own name; push it to the NLA track so that it is exported.
- Up to 2 million triangles. A hundred thousand on the screen is a sensible most for a modest computer; animated models are bent by the processor, so keep those lighter.
- Pictures up to 8192 x 8192.

## Cars

`cars.player()`, `cars.all()`, `cars.traffic()`, `cars.rivals()`, `cars.near(place, radius)` (nearest first).

- Read and write: `position`, `heading`, `velocity`, `spin` (radians a second). `visible` is only written, and not for traffic.
- Read: `speed` (km/h), `forward`, `right`, `up`, `kind` (`"player"`, `"rival"`, `"traffic"`, `"other"` for another player), `alive`.
- `:push(velocity, spin)`, `:teleport(place, heading)`, `:damage(dent, scratch)` (0 to 2, not traffic), `:distance(to)`, `:remove()` (traffic only).
- `cars.spawn{position = ..., heading = ..., model = n}` makes a car of the city's traffic (`model` from 1 to `cars.models()`, any without it), or returns `nil` when
  the game has no room. Nobody drives it once it was pushed.

`player.car`, `player.money`, `player.give(amount)`; `player.position` and the car's other fields can be read too.

## People and explosions

`people.all()`, `people.near(place, radius)`, and for each `position`, `forward`, `:knock(velocity)`, `:distance(to)`.

`explode(place, radius, power, {lift = 0.6, player = true})` throws every car and person around. It makes no flames or noise of its own.

## The city

`world.place` (`"menu"`, `"garage"`, `"city"`, `"race"`), `world.driving`, `world.city` (`"san diego"`, `"atlanta"`, `"detroit"`, `"tokyo"`), `world.hour` (`"dawn"`, `"midnight"`,
`"dusk"`), `world.weather` (`"clear"`, `"cloudy"`, `"rain"`), `world.time`, `world.paused`.

- `world.ground(place, above, ignore)`: the height of the street there, looked for from `above` metres over it (3), or `nil`.
- `world.ray(from, to, ignore)`: what is met first, with `position`, `normal`, `distance` and `object` when it is one of yours; or `nil`.
- `world.next_sky(hour, weather)`: for the cities loaded from now on; without values, as the game has it.
- `world.slow_motion(0.3)`, up to `4` for fast, and `1` for normal. Not while in a party.

## Sound

`sound.play("sounds/engine.ogg", {volume = 1, pitch = 1, loop = false, position = place, near = 8, far = 250})`. With `follow = object` it moves along; with neither it is heard
everywhere. The result has `:stop()`, `:set{volume = ..., pitch = ...}` and `playing`. Up to 12 minutes each, 64 at once.

## The screen

Inside `on_draw`. The screen is 720 high and `screen.width` wide.

`screen.text(text, x, y, {size, color, align = "left" | "center" | "right"})`, `screen.box(x, y, w, h, {color, filled, thickness})`, `screen.line(x1, y1, x2, y2, {...})`,
`screen.circle(x, y, radius, {...})`. `screen.project(place)` gives `x, y, distance` of a place of the city, `nil` behind the camera. `tell(text)` shows a message for a while.

## Camera and controls

- `camera.set{position = ..., target = ..., roll = 0}` (or `forward` for `target`) until `camera.release()`. Read `camera.position`, `forward`, `right`, `up`, `fov`.
- `input.down("g")` is whether a key is held. `input.control("right_trigger")` is from 0 to 1, whatever it is bound to.
- `input.press("x", 1, seconds)` holds a control of the game. Names: `a b x y black white left_trigger right_trigger dpad_up dpad_down dpad_left dpad_right left_stick_up
  left_stick_down left_stick_left left_stick_right right_stick_up ... start back left_thumb right_thumb`.
- `input.capture(true)` keeps the controls from the game, all but Start, for a mod that lets you move something else.

## Files and what is kept

- `require("enemies")` runs `scripts/enemies.lua` once. `mod.read("data/places.txt")` gives a file of the mod as text.
- `store` is a table that is kept between sessions: `store.best = 42`. Numbers, texts, `true` and `false`, vectors and tables of them. `mod.save()` writes at once.
- `log(...)` and `print(...)` write to `logs/mc3.log`.

## Limits

- **Safety.** Scripts have no access to your files, other programs or the network, and mods are never `.dll` or `.exe` files. One that runs for a second without an end is stopped,
  and each may use 256 MB.
- **The game's memory.** For those who know the game's own structures, `memory = true` in `mod.toml` allows `memory.read(address, "u8" | "u16" | "u32" | "i8" | "i16" | "i32" | "float")`
  and `memory.write(address, kind, value)`. The launcher tells the player, as a mistake there can close the game.
- **Multiplayer.** What a script does is seen only on the computer that runs it: objects, crates and giants are not sent to the others.
- Up to 2,000 objects and 200 lights, of all mods together. Of the lights, the nearest count.
- New *playable* cars are not made by scripts: they are files of the game.
- Share only what is yours to share: no files of the game, and no characters or songs of others without their permission.
