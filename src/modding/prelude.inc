R"lua(
local native = ...
local G = _G
local sin, cos, rad, deg, atan, sqrt, max, min = math.sin, math.cos, math.rad, math.deg, math.atan, math.sqrt, math.max, math.min

mod = {}
mod.name, mod.folder = native.mod()

-- words for the log and the screen
local function join(...)
    local out = {}
    for i = 1, select("#", ...) do out[i] = tostring((select(i, ...))) end
    return table.concat(out, " ")
end
function log(...) native.log(join(...)) end
function print(...) native.log(join(...)) end
function tell(...) native.tell(join(...)) end

-- vectors: metres, y is up
local vec = {}
local function new(x, y, z) return setmetatable({x = x, y = y, z = z}, vec) end
local function is_vec(v) return getmetatable(v) == vec end
-- a vector, a table with x, y and z, or anything that has a position
local function place(v, what, level)
    if type(v) == "table" then
        if not is_vec(v) then v = rawget(v, "x") and v or v.position end
        if type(v) == "table" and type(v.x) == "number" and type(v.y) == "number" and type(v.z) == "number" then return v end
    end
    error((what or "this") .. " must be a vec3 or a thing with a position", (level or 2) + 1)
end
local function three(v, what, level)
    v = place(v, what, (level or 2) + 1)
    return v.x, v.y, v.z
end
function vec3(x, y, z)
    if type(x) == "table" then return new(x.x or x[1] or 0, x.y or x[2] or 0, x.z or x[3] or 0) end
    return new(x or 0, y or 0, z or 0)
end
local methods = {}
vec.__index = methods
vec.__add = function(a, b) return new(a.x + b.x, a.y + b.y, a.z + b.z) end
vec.__sub = function(a, b) return new(a.x - b.x, a.y - b.y, a.z - b.z) end
vec.__unm = function(a) return new(-a.x, -a.y, -a.z) end
vec.__mul = function(a, b)
    if type(a) == "number" then return new(a * b.x, a * b.y, a * b.z) end
    if type(b) == "number" then return new(a.x * b, a.y * b, a.z * b) end
    return new(a.x * b.x, a.y * b.y, a.z * b.z)
end
vec.__div = function(a, b) return new(a.x / b, a.y / b, a.z / b) end
vec.__eq = function(a, b) return a.x == b.x and a.y == b.y and a.z == b.z end
vec.__tostring = function(a) return string.format("(%.2f, %.2f, %.2f)", a.x, a.y, a.z) end
function methods.length(a) return sqrt(a.x * a.x + a.y * a.y + a.z * a.z) end
function methods.dot(a, b) return a.x * b.x + a.y * b.y + a.z * b.z end
function methods.cross(a, b) return new(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x) end
function methods.normalized(a)
    local l = a:length()
    return l > 1e-9 and new(a.x / l, a.y / l, a.z / l) or new(0, 0, 0)
end
function methods.distance(a, b) return (a - place(b, "the other place")):length() end
function methods.lerp(a, b, t) return new(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t) end
function methods.flat(a) return new(a.x, 0, a.z) end
function methods.heading(a) return deg(atan(a.x, a.z)) end
function methods.turned(a, degrees)
    local s, c = sin(rad(degrees)), cos(rad(degrees))
    return new(a.x * c + a.z * s, a.y, a.z * c - a.x * s)
end
-- the way something looks that is turned so many degrees
function direction(heading, pitch)
    local h, p = rad(heading or 0), rad(pitch or 0)
    return new(sin(h) * cos(p), sin(p), cos(h) * cos(p))
end
-- the shorter way around from one heading to another, and a step of it
function angle_between(from, to) return (to - from + 180) % 360 - 180 end
function turn_towards(from, to, most)
    return from + max(-most, min(most, angle_between(from, to)))
end

-- time and things that take some of it
local clock, threads = 0, {}
local function resume(co, ...)
    local ok, wakes = coroutine.resume(co, ...)
    if not ok then return native.fail(tostring(wakes)) end
    if coroutine.status(co) == "suspended" then
        threads[#threads + 1] = {co = co, wakes = type(wakes) == "number" and wakes or clock}
    end
end
local task = {}
task.__index = task
function task:cancel() self.stopped = true end
function start(f, ...)
    if type(f) ~= "function" then error("start() needs a function", 2) end
    local handle = setmetatable({}, task)
    local co = coroutine.create(f)
    resume(co, ...)
    for _, t in ipairs(threads) do if t.co == co then t.handle = handle end end
    return handle
end
function wait(seconds)
    if not coroutine.isyieldable() then
        error("wait() works in start(function() ... end) and in events, but not in on_update, on_frame and on_draw", 2)
    end
    coroutine.yield(clock + (seconds or 0))
end
function wait_until(f, longest)
    local last = clock + (longest or math.huge)
    while not f() and clock < last do wait(0) end
    return clock < last
end
function after(seconds, f) return start(function() wait(seconds) f() end) end
function every(seconds, f)
    return start(function() while true do wait(seconds) if f() == false then return end end end)
end
function now() return clock end

-- events: a function on_<event>, and any number given with on()
local listeners = {}
function on(event, f)
    if type(f) ~= "function" then error("on() needs the name of an event and a function", 2) end
    listeners[event] = listeners[event] or {}
    table.insert(listeners[event], f)
end
local function guarded(f, ...)
    local ok, what = pcall(f, ...)
    if not ok then native.fail(tostring(what)) end
end
-- those of each frame have to be done at once, the others may wait
local function fire(event, at_once, ...)
    local call = at_once and guarded or start
    local own = rawget(G, "on_" .. event)
    if type(own) == "function" then call(own, ...) end
    for _, f in ipairs(listeners[event] or {}) do call(f, ...) end
end

-- a kind of thing with fields: what `get` and `set` know goes to the game, anything else a mod may keep in it
local function class(methods_, get, set)
    local meta = {}
    meta.__index = function(self, key)
        local m = methods_[key]
        if m then return m end
        local g = get[key]
        if g then return g(self, key) end
    end
    meta.__newindex = function(self, key, value)
        local s = set[key]
        if s then return s(self, value, key) end
        if get[key] then error(tostring(key) .. " can only be read", 2) end
        rawset(self, key, value)
    end
    local known = setmetatable({}, {__mode = "v"})
    meta.__eq = function(a, b) return rawget(a, "id") == rawget(b, "id") end
    return function(id)
        local thing = known[id]
        if not thing then
            thing = setmetatable({id = id}, meta)
            known[id] = thing
        end
        return thing
    end, meta
end
local function vec_of(x, y, z) if x then return new(x, y, z) end end
local function getter(f) return function(self, key) return f(self.id, key) end end
local function vec_getter(f) return function(self, key) return vec_of(f(self.id, key)) end end
local function yes(f) return function(self, key) return f(self.id, key) or false end end

-- colours: "#rrggbb", "#rrggbbaa" or {red, green, blue[, alpha]} from 0 to 1
local function colour(c, what)
    if c == nil then return 1, 1, 1, 1 end
    if type(c) == "string" then
        local r, g, b, a = c:match("^#(%x%x)(%x%x)(%x%x)(%x?%x?)$")
        if r then
            return tonumber(r, 16) / 255, tonumber(g, 16) / 255, tonumber(b, 16) / 255, a ~= "" and tonumber(a, 16) / 255 or 1
        end
    elseif type(c) == "table" then
        return c[1] or c.x or 1, c[2] or c.y or 1, c[3] or c.z or 1, c[4] or 1
    end
    error((what or "color") .. " must be \"#rrggbb\" or {red, green, blue}", 3)
end

-- objects
local object_methods, followers = {}, setmetatable({}, {__mode = "k"})
local oget, oset = native.object_get, native.object_set
local function onum(self, value, key) oset(self.id, key, value) end
local function angle(at)
    return function(self) return (select(at, oget(self.id, "angles"))) end, function(self, value)
        local a = {oget(self.id, "angles")}
        if not a[1] then return end
        a[at] = value
        oset(self.id, "angles", a[1], a[2], a[3])
    end
end
local heading_get, heading_set = angle(1)
local pitch_get, pitch_set = angle(2)
local roll_get, roll_set = angle(3)
local function solid_set(self, value)
    if not value then return native.object_solid(self.id, "none") end
    if value == true then value = "box" end
    if type(value) == "string" then return native.object_solid(self.id, value) end
    local lx, ly, lz = three(value.low, "solid.low")
    local hx, hy, hz = three(value.high, "solid.high")
    native.object_solid(self.id, value.shape or "box", lx, ly, lz, hx, hy, hz)
end
local object = class(object_methods, {
    position = vec_getter(oget), velocity = vec_getter(oget), low = vec_getter(oget), high = vec_getter(oget),
    scale = vec_getter(oget), color = vec_getter(oget), alpha = getter(oget), glow = getter(oget), push = getter(oget),
    draw_distance = getter(oget), visible = yes(oget), shadow = yes(oget), alive = yes(oget), finished = yes(oget),
    animation = getter(oget), animation_time = getter(oget), animation_speed = getter(oget),
    heading = heading_get, pitch = pitch_get, roll = roll_get,
    forward = function(self) return direction(self.heading, self.pitch) end,
    kind = function() return "object" end,
}, {
    position = function(self, v) oset(self.id, "position", three(v, "position", 3)) end,
    scale = function(self, v)
        if type(v) == "number" then oset(self.id, "scale", v, v, v) else oset(self.id, "scale", three(v, "scale", 3)) end
    end,
    color = function(self, c)
        local r, g, b, a = colour(c)
        oset(self.id, "color", r, g, b)
        if a < 1 then oset(self.id, "alpha", a) end
    end,
    alpha = onum, glow = onum, push = onum, draw_distance = onum, visible = onum, shadow = onum,
    animation_time = onum, animation_speed = onum, heading = heading_set, pitch = pitch_set, roll = roll_set,
    solid = solid_set,
})
function object_methods:play(name, options)
    options = options or {}
    native.object_play(self.id, name, options.fade or 0.25, options.loop ~= false, options.speed or 1)
    return self
end
function object_methods:stop() native.object_play(self.id, nil, 0.25) end
function object_methods:animations() return native.object_clips(self.id) end
function object_methods:bone(name) return vec_of(native.object_bone(self.id, name)) end
function object_methods:remove() native.object_remove(self.id) end
function object_methods:distance(to) return self.position:distance(to) end
function object_methods:look_at(to)
    local way = place(to, "the place to look at") - self.position
    self.heading = way:heading()
    return self
end
-- a step towards a place, turning on the way; true once it is there
function object_methods:walk_to(to, speed, dt, turning)
    local at = self.position
    local way = (place(to, "the place to walk to") - at):flat()
    local far = way:length()
    if far < 0.05 then return true end
    self.heading = turn_towards(self.heading, way:heading(), (turning or 120) * dt)
    local step = min(far, speed * dt)
    local facing = max(0, direction(self.heading):dot(way / far))
    self.position = at + way / far * step * facing
    return far <= step
end
-- onto the street or whatever is under it
function object_methods:to_ground(above)
    local at = self.position
    local y = world.ground(at, above, self)
    if y then self.position = new(at.x, y, at.z) end
    return y ~= nil
end

-- lights
local light_known = setmetatable({}, {__mode = "k"})
local light = {}
light.__index = light
local function shine(l)
    local x, y, z = three(l.position, "position", 3)
    local r, g, b = colour(l.color)
    local p = l.power or 1
    native.light_set(l.id, x, y, z, r * p, g * p, b * p, l.range or 20)
end
function light:remove()
    native.light_remove(self.id)
    light_known[self] = nil
end

-- the city
local places = {}
world = setmetatable({}, {__index = function(_, key)
    local where, city, seconds, paused, hour, weather = native.state()
    if key == "place" then return where end
    if key == "city" then return ({[0] = "san diego", "atlanta", "detroit", "tokyo"})[city] end
    if key == "time" then return seconds end
    if key == "paused" then return paused end
    if key == "hour" then return ({[0] = "dawn", "midnight", "dusk"})[hour] end
    if key == "weather" then return ({[0] = "clear", "cloudy", "rain"})[weather] end
    if key == "driving" then return where == "city" or where == "race" end
end})
local hours, weathers = {dawn = 0, midnight = 1, dusk = 2}, {clear = 0, cloudy = 1, rain = 2}
-- of the cities loaded from now on; nothing leaves them as the game has them
function world.next_sky(hour, weather) native.next_sky(hours[hour] or -1, weathers[weather] or -1) end
function world.object(options)
    if type(options) == "string" then options = {model = options} end
    if type(options) ~= "table" or type(options.model) ~= "string" then
        error("world.object needs the model's file: world.object{model = \"models/thing.glb\"}", 2)
    end
    local o = object(native.object_new(options.model))
    places[o.id] = o  -- those in the city are kept, or their own fields would be lost
    for key, value in pairs(options) do
        if key ~= "model" and key ~= "animation" then o[key] = value end
    end
    if options.animation then o:play(options.animation, {fade = 0}) end
    return o
end
function world.objects()
    local out = {}
    for id, o in pairs(places) do
        if o.alive then out[#out + 1] = o else places[id] = nil end
    end
    return out
end
function world.light(options)
    local l = setmetatable({id = native.light_new()}, light)
    for key, value in pairs(options or {}) do l[key] = value end
    light_known[l] = true
    return l
end
function world.ray(from, to, ignore)
    local a, b = place(from, "from"), place(to, "to")
    local x, y, z, nx, ny, nz, id = native.ray(a.x, a.y, a.z, b.x, b.y, b.z, ignore and ignore.id or 0)
    if not x then return nil end
    local at = new(x, y, z)
    return {position = at, normal = new(nx, ny, nz), distance = (at - a):length(), object = id ~= 0 and places[id] or nil}
end
-- how high the street is under a place, looked for from `above` metres over it; the object to ignore is
-- most often the one that is to stand there
function world.ground(at, above, ignore)
    at = place(at, "the place")
    local _, y = native.ray(at.x, at.y + (above or 3), at.z, at.x, at.y - 200, at.z, ignore and ignore.id or 0)
    return y
end
function world.slow_motion(pace) G.world_pace = pace ~= 1 and pace or nil end

-- cars
local car_methods, cget = {}, native.car_get
local function put(self, at, forward, up)
    native.car_put(self.id, at.x, at.y, at.z, forward.x, forward.y, forward.z, up.x, up.y, up.z)
end
local car = class(car_methods, {
    position = vec_getter(cget), velocity = vec_getter(cget), spin = vec_getter(cget), forward = vec_getter(cget),
    up = vec_getter(cget), right = vec_getter(cget), low = vec_getter(cget), high = vec_getter(cget),
    kind = getter(cget), alive = yes(cget),
    heading = function(self) local f = self.forward return f and f:heading() end,
    speed = function(self) local v = self.velocity return v and v:length() * 3.6 end,
}, {
    position = function(self, v)
        local f = self.forward
        if f then put(self, place(v, "position", 3), f, self.up) end
    end,
    heading = function(self, h)
        local at = self.position
        if at then put(self, at, direction(h), new(0, 1, 0)) end
    end,
    velocity = function(self, v)
        local s = self.spin
        if s then native.car_move(self.id, v.x, v.y, v.z, s.x, s.y, s.z) end
    end,
    spin = function(self, s)
        local v = self.velocity
        if v then native.car_move(self.id, v.x, v.y, v.z, s.x, s.y, s.z) end
    end,
    visible = function(self, shown) native.car_show(self.id, shown and true or false) end,
})
-- throws it: metres a second on top of those it has, and how it turns over, in radians a second
function car_methods:push(velocity, spin)
    local v, s = self.velocity, self.spin
    if not v then return end
    v = v + place(velocity, "the push")
    if spin then s = s + place(spin, "the spin") end
    native.car_move(self.id, v.x, v.y, v.z, s.x, s.y, s.z)
end
function car_methods:teleport(at, heading)
    if not self.alive then return end
    put(self, place(at, "the place"), heading and direction(heading) or self.forward, new(0, 1, 0))
end
function car_methods:damage(dent, scratch) native.car_hurt(self.id, dent or 1, scratch or dent or 1) end
function car_methods:remove() return native.car_remove(self.id) end
function car_methods:distance(to) return self.position:distance(to) end

local function all_of(list, wrap, keep)
    local out = {}
    for _, id in ipairs(list) do
        local it = wrap(id)
        if not keep or keep(it) then out[#out + 1] = it end
    end
    return out
end
local function near(list, at, radius)
    local out = {}
    for _, it in ipairs(list) do
        local p = it.position
        local far = p and (p - at):length()
        if far and far <= radius then out[#out + 1] = {it, far} end
    end
    table.sort(out, function(a, b) return a[2] < b[2] end)
    for i, pair in ipairs(out) do out[i] = pair[1] end
    return out
end
cars = {}
function cars.all(kind)
    return all_of(native.cars(), car, kind and function(c) return c.kind == kind end)
end
function cars.player() return cars.all("player")[1] end
function cars.traffic() return cars.all("traffic") end
function cars.rivals() return cars.all("rival") end
function cars.near(at, radius) return near(cars.all(), place(at, "the place"), radius or 20) end
function cars.models() return native.car_models() end
-- a car of traffic out of nothing, or nil when the game has no room for another
function cars.spawn(options)
    local at, f = place(options.position, "position"), direction(options.heading or 0)
    local id = native.car_spawn(options.model or 0, at.x, at.y, at.z, f.x, f.y, f.z)
    return id and car(id)
end
player = setmetatable({}, {__index = function(_, key)
    if key == "car" then return cars.player() end
    if key == "money" then return native.money() end
    local c = cars.player()
    return c and c[key]
end})
function player.give(money) native.give(money) end

-- people
local person_methods, pget = {}, native.person_get
local person = class(person_methods, {position = vec_getter(pget), forward = vec_getter(pget), alive = yes(pget),
                                      kind = function() return "person" end}, {})
function person_methods:knock(velocity)
    local v = velocity and place(velocity, "the push") or new(0, 2, 0)
    native.person_knock(self.id, v.x, v.y, v.z)
end
function person_methods:distance(to) return self.position:distance(to) end
people = {}
function people.all() return all_of(native.people(), person) end
function people.near(at, radius) return near(people.all(), place(at, "the place"), radius or 20) end

-- everything around a place is thrown away from it
function explode(at, radius, power, options)
    at, radius, power, options = place(at, "the place"), radius or 15, power or 20, options or {}
    local function away(p)
        local way = p - at
        local far = way:length()
        return (way:normalized() + new(0, options.lift or 0.6, 0)) * (power * max(0, 1 - far / radius))
    end
    for _, c in ipairs(cars.near(at, radius)) do
        if c.kind ~= "player" or options.player ~= false then
            local v = away(c.position)
            c:push(v, new(v.z, v.y * (math.random() - 0.5), -v.x) * 0.25)
        end
    end
    for _, p in ipairs(people.near(at, radius)) do p:knock(away(p.position)) end
end

-- sounds
local sound_methods, sounding = {}, setmetatable({}, {__mode = "k"})
local function loudness(s)
    local p = rawget(s, "follow") and s.follow.position or s.at
    if p then return s.volume, s.pitch, s.near, s.far, p.x, p.y, p.z end
    return s.volume, s.pitch, s.near, s.far
end
local sound_meta = {__index = function(s, key)
    if key == "playing" then return native.sound_playing(s.id) end
    if key == "position" then return s.at end
    return sound_methods[key]
end}
function sound_methods:stop() native.sound_stop(self.id) end
-- after its volume, pitch or place were set
function sound_methods:update() native.sound_change(self.id, loudness(self)) end
function sound_methods:set(options)
    for key, value in pairs(options) do
        if key == "position" then self.at = place(value, "position") else self[key] = value end
    end
    self:update()
end
sound = {}
function sound.play(file, options)
    options = options or {}
    local s = setmetatable({volume = options.volume or 1, pitch = options.pitch or 1, near = options.near or 8,
                            far = options.far or 250, follow = options.follow}, sound_meta)
    if options.position then s.at = place(options.position, "position") end
    s.id = native.sound_play(file, options.loop or false, loudness(s))
    if s.follow then sounding[s] = true end
    return s
end

-- the screen is 720 high, and as wide as its shape makes it
screen = setmetatable({height = 720}, {__index = function(_, key) if key == "width" then return native.width() end end})
function screen.text(text, x, y, options)
    options = options or {}
    local align = ({left = 0, center = 0.5, right = 1})[options.align or "left"] or 0
    native.text(tostring(text), x, y, options.size or 24, align, colour(options.color))
end
function screen.box(x, y, w, h, options)
    options = options or {}
    native.shape("box", x, y, w, h, options.filled ~= false, options.thickness or 2, colour(options.color))
end
function screen.line(x1, y1, x2, y2, options)
    options = options or {}
    native.shape("line", x1, y1, x2, y2, false, options.thickness or 2, colour(options.color))
end
function screen.circle(x, y, radius, options)
    options = options or {}
    native.shape("circle", x, y, radius, 0, options.filled ~= false, options.thickness or 2, colour(options.color))
end
-- where a place of the city is on the screen, and how far ahead; nothing for one behind the camera
function screen.project(at)
    local to = place(at, "the place") - camera.position
    local far = to:dot(camera.forward)
    if far <= 0.1 then return nil end
    local slope = math.tan(rad(camera.fov / 2))
    return native.width() / 2 + to:dot(camera.right) / far / slope * 360, 360 - to:dot(camera.up) / far / slope * 360, far
end

-- the camera
local camera_fields = {position = 1, forward = 4, up = 7, right = 10}
camera = setmetatable({}, {__index = function(_, key)
    local all = {native.camera_get()}
    if key == "fov" then return all[13] end
    local i = camera_fields[key]
    if i then return new(all[i], all[i + 1], all[i + 2]) end
end})
-- stays until camera.release()
function camera.set(options)
    local at = place(options.position, "position")
    local f = options.target and place(options.target, "target") - at or options.forward or camera.forward
    native.camera_set(at.x, at.y, at.z, f.x, f.y, f.z, options.roll or 0)
end
function camera.release() native.camera_set() end

-- keys by their names in the settings, and the controller's controls
input = {down = native.key_down, control = native.control}
-- holds a control for so many seconds, or for this frame
function input.press(name, value, seconds)
    native.push(name, value or 1)
    if seconds then
        start(function()
            local last = clock + seconds
            while clock < last do
                native.push(name, value or 1)
                coroutine.yield(clock)
            end
        end)
    end
end
-- the game sees nothing of the controls while this is on, all but Start
local held = false
function input.capture(on) held = on and true or false end

-- the game's own memory, for mods with  memory = true  in mod.toml
memory = {}
function memory.read(address, kind) return native.peek(address, kind or "u32") end
function memory.write(address, kind, value) return native.poke(address, kind, value) end

-- the mod's own files
function mod.read(file) return native.read(file, false) end
local modules = {}
function require(name)
    if modules[name] ~= nil then return modules[name] end
    local file = "scripts/" .. name:gsub("%.lua$", ""):gsub("%.", "/") .. ".lua"
    local text = native.read(file, true)
    if not text then error("there is no " .. file .. " in this mod", 2) end
    local f, why = load(text, "@" .. file, "t")
    if not f then error(why, 0) end
    local out = f(name)
    modules[name] = out == nil and true or out
    return modules[name]
end
local load_text = load
-- only text: compiled code is not checked by Lua
function load(text, name, _, env)
    if type(text) ~= "string" then error("load() needs a text", 2) end
    return load_text(text, name or "=load", "t", env or G)
end

-- what a mod keeps from one day to the next
local function written(value, depth)
    local kind = type(value)
    if kind == "string" then return string.format("%q", value) end
    if kind == "number" or kind == "boolean" then return string.format("%q", value) end
    if is_vec(value) then return string.format("V(%q,%q,%q)", value.x, value.y, value.z) end
    if kind ~= "table" or getmetatable(value) then return nil end
    if depth > 20 then error("what is kept in store holds itself", 0) end
    local out = {}
    for k, v in pairs(value) do
        local key, text = written(k, depth + 1), written(v, depth + 1)
        if key and text then out[#out + 1] = "[" .. key .. "]=" .. text end
    end
    return "{" .. table.concat(out, ",") .. "}"
end
store = {}
do
    local text = native.stored()
    local f = text ~= "" and load_text("return " .. text, "=store", "t", {V = new, math = {huge = math.huge}})
    local ok, kept = pcall(f or function() end)
    if ok and type(kept) == "table" then store = kept end
end
local kept_at = 0
local function keep()
    kept_at = clock
    guarded(function() native.store(written(store, 0) or "{}") end)
end
mod.save = keep

-- from the game
local events = {}
function events.turn(dt, real, playing)
    clock = clock + dt
    if dt > 0 then
        local ready = {}
        for i = #threads, 1, -1 do
            local t = threads[i]
            if t.handle and t.handle.stopped then
                table.remove(threads, i)
            elseif t.wakes <= clock then
                table.remove(threads, i)
                table.insert(ready, 1, t)
            end
        end
        for _, t in ipairs(ready) do
            local before = #threads
            resume(t.co)
            if #threads > before then threads[#threads].handle = t.handle end
        end
        if playing then fire("update", true, dt) end
    end
    fire("frame", true, real)
    for l in pairs(light_known) do
        if l.follow and l.follow.alive then l.position = l.follow.position + (l.offset or new(0, 0, 0)) end
        guarded(shine, l)
    end
    for s in pairs(sounding) do
        if s.follow.alive and s.playing then s:update() else sounding[s] = nil end
    end
    if held then native.hold(true) end
    if G.world_pace then native.pace(G.world_pace) end
    if clock - kept_at > 5 then keep() end
end
function events.draw() fire("draw", true) end
function events.key(name, down) fire(down and "key" or "key_up", false, name) end
function events.hit(id, kind, other, speed)
    local o = places[id]
    if o then fire("hit", false, o, kind == "person" and person(other) or car(other), speed) end
end
function events.leave()
    fire("leave", true)
    for l in pairs(light_known) do light_known[l] = nil end
    places = {}
    held, G.world_pace = false, nil
    native.camera_set()
    keep()
end
function events.stop()
    fire("stop", true)
    keep()
end
return function(event, ...)
    local f = events[event]
    if f then return f(...) end
    fire(event, false, ...)
end
)lua"
