-- Colossus: a giant that hunts the player's car. Everything it uses is explained in docs/MODDING.md.
--   G  calls the giant, or sends it away
--   H  puts a crate before the car, J a ramp

local KEY_GIANT, KEY_CRATE, KEY_RAMP = "g", "h", "j"
local SPEED = 7.5        -- metres a second
local STRIDE = 2.4       -- seconds of its walk, as the animation in the model has it
local ROARS_EVERY = 14   -- seconds

local beast, glow

-- A heavy foot has come down: whoever is near is thrown, and the street sounds
local function stomp(side)
    local foot = beast:bone("foot_" .. side)
    if not foot then return end
    sound.play("sounds/step.wav", {position = foot, near = 25, far = 400, pitch = 0.9 + math.random() * 0.2})
    explode(foot, 11, 9, {lift = 0.9})
    for _, car in ipairs(cars.near(foot, 5)) do car:damage(0.6, 0.8) end
end

local function roar()
    beast:play("roar", {loop = false})
    sound.play("sounds/roar.wav", {follow = beast, near = 60, far = 900})
    beast.glow = 0.25
    glow.power = 2
    wait(3)
    if not beast then return end
    beast.glow = 0
    glow.power = 0.8
    beast:play("walk")
end

local function call()
    local car = cars.player()
    if not car then return end
    local at = car.position + car.forward:flat():normalized() * 70
    beast = world.object{model = "models/colossus.glb", position = at, heading = car.heading + 180}
    beast:to_ground(40)
    beast.solid = {shape = "capsule", low = vec3(-4, 0, -4), high = vec3(4, 29, 4)}
    beast.push = 8
    glow = world.light{follow = beast, offset = vec3(0, 20, -6), color = "#20d8ff", power = 0.8, range = 40}
    tell("Something is coming...")
    start(roar)
end

local function send_away()
    beast:remove()
    glow:remove()
    beast, glow = nil, nil
end

function on_key(key)
    if key == KEY_GIANT and world.driving then
        if beast then send_away() else call() end
    elseif key == KEY_CRATE and world.driving then
        local car = cars.player()
        local crate = world.object{model = "models/crate.glb", position = car.position + car.forward * 12, heading = car.heading}
        crate:to_ground()
        crate.solid = "box"
    elseif key == KEY_RAMP and world.driving then
        local car = cars.player()
        local ramp = world.object{model = "models/ramp.glb", position = car.position + car.forward * 20, heading = car.heading}
        ramp:to_ground()
        ramp.solid = "mesh"  -- as it is drawn, so wheels climb it
    end
end

local last_roar, last_phase = 0, 0
function on_update(dt)
    local car = cars.player()
    if not beast or not car or beast.animation == "roar" then return end
    local wanted = beast:distance(car) > (beast.animation == "walk" and 9 or 14) and "walk" or "idle"
    if beast.animation ~= wanted then beast:play(wanted, {fade = 0.5}) end
    if wanted == "walk" then
        beast:walk_to(car, SPEED, dt, 40)
        beast:to_ground(40)
        -- its feet come down a quarter and three quarters into the stride
        local phase = beast.animation_time / STRIDE % 1
        if last_phase < 0.25 and phase >= 0.25 then stomp("l") end
        if last_phase < 0.75 and phase >= 0.75 then stomp("r") end
        last_phase = phase
    end
    if now() - last_roar > ROARS_EVERY then
        last_roar = now()
        start(roar)
    end
end

-- an arrow over the car's head when it is close, and how far it is
function on_draw()
    local car = cars.player()
    if not beast or not car or world.paused then return end
    local far = beast:distance(car)
    local x, y = screen.project(beast.position + vec3(0, 33, 0))
    if x then screen.text(string.format("%.0f m", far), x, y, {size = 22, align = "center", color = "#20d8ff"}) end
end

function on_city() last_roar = 0 end
function on_leave() beast, glow = nil, nil end
