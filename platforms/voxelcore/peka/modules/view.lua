-- Камера принадлежит игроку за клавиатурой. Поворот и зум персонажа не меняем
local view = {}
local playerId, previous, camera
local eye, yaw, pitch, fov, zoom
local avatar, visible
local preferences = {}
local key, baseYaw, basePitch, fit

function view.recover()
    -- Мир могли сохранить, пока игрок настраивал вид
    local pid = hud.get_player()
    if player.get_camera(pid) == cameras.index("peka:keyboard") then
        player.set_camera(pid, cameras.index("core:first-person"))
    end
end

function view.close()
    if not camera then return end
    if avatar and entities.exists(avatar) then
        entities.get(avatar).skeleton:set_visible(visible)
    end
    avatar, visible = nil, nil
    if player.get_camera(playerId) == camera.cid then player.set_camera(playerId, previous) end
    playerId, previous, camera, eye, key = nil, nil, nil, nil, nil
end

function view.adjust(dx, dy, wheel)
    if wheel ~= 0 then zoom = math.max(1, math.min(6, zoom * 1.12 ^ wheel)) end
    -- Масштаб в пикселях остаётся линейным даже при широком угле обзора
    local half = math.atan(math.tan(math.rad(fov) * .5) / zoom)
    local step = 2 * half / math.max(1, gui.get_viewport()[2])
    yaw = yaw + dx * step
    pitch = math.max(-1.562, math.min(1.562, pitch - dy * step))
    local radius = math.cos(pitch) * 16
    camera:look_at({ eye[1] + radius * math.sin(yaw), eye[2] + 16 * math.sin(pitch), eye[3] - radius * math.cos(yaw) })
    camera:set_zoom(2 * math.deg(half) / fov)
    return zoom
end

-- Масштаб подбирается по четырём углам стекла. Даже сбоку ближний край
-- не должен уходить за рамку. Считаем один раз при посадке за клавиатуру
local function scale(g)
    local size = gui.get_viewport()
    local aspect = size[1] / math.max(size[2], 1)
    local cx, sx, cy, sy = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch)
    local extent = 0
    for i = -1, 1, 2 do
        for j = -1, 1, 2 do
            local u = i * g.w * g.glass.w * .5
            local v = j * g.h * g.glass.h * .5 + g.glass.y
            local function offset(k)
                return g.center[k] - eye[k] + u * g.u[k] + v * g.v[k] + g.glass.z * g.normal[k]
            end
            local x, y, z = offset(1), offset(2), offset(3)
            local a = x * sx - z * cx
            local d = cy * a + sy * y
            if d < .04 then return 1 end
            extent = math.max(extent, math.abs(x * cx + z * sx) / d / aspect, math.abs(y * cy - sy * a) / d)
        end
    end
    return math.max(1, math.min(6, .78 * math.tan(math.rad(fov) * .5) / extent))
end

function view.remember()
    if key then preferences[key] = { yaw - baseYaw, pitch - basePitch, zoom / fit } end
end

function view.reset()
    view.close()
    preferences = {}
end

function view.open(pid, target, screen, keyboard)
    view.close()
    playerId, previous = pid, player.get_camera(pid)
    camera = cameras.get("peka:keyboard")
    local first = cameras.get("core:first-person")
    eye, fov, zoom = first:get_pos(), first:get_fov(), 1
    local d = first:get_front()
    if target then d = { target[1] - eye[1], target[2] - eye[2], target[3] - eye[3] } end
    yaw = math.atan2(d[1], -d[3])
    pitch = math.atan2(d[2], math.sqrt(d[1] ^ 2 + d[3] ^ 2))
    if screen and target then
        key = pid .. "/" .. keyboard .. "/" .. screen.id .. "/" .. screen.glass.mode
        baseYaw, basePitch, fit = yaw, pitch, scale(screen)
        local pos = preferences[key]
        if pos then
            yaw, pitch = yaw + pos[1], pitch + pos[2]
            zoom = math.max(1, math.min(6, fit * pos[3]))
        else
            zoom = fit
        end
    end
    camera:set_fov(fov)
    camera:set_pos(eye)
    view.adjust(0, 0, 0)
    -- У своей камеры движок рисует даже голову игрока. Сохраняем видимость
    -- конкретной модели, чтобы не показать скрытого персонажа при выходе
    local id = player.get_entity(pid)
    if id and entities.exists(id) then
        local rig = entities.get(id).skeleton
        avatar, visible = id, rig:is_visible()
        rig:set_visible(false)
    end
    player.set_camera(pid, camera.cid)
end

function view.zoom()
    return camera and zoom
end

return view
