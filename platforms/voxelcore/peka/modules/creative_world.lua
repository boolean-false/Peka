local blocks = require("peka:creative_blocks")
local M = {}
local spawned = {}

local function position(x, y, z)
    return block.get(math.floor(x), math.floor(y), math.floor(z)) >= 0
end

local function vector(v)
    if v then return v[1], v[2], v[3] end
end

local function list(ids)
    return #ids, unpack(ids, 1, math.min(31, #ids))
end

local function spawn(device, name, x, y, z, arg)
    if not position(x, y, z) then return nil, -19 end
    if name:match("^peka:") or name:match("^core:") or name == "base:player" then return nil, -13 end
    local args
    if name == "base:drop" then
        local id = item.index(arg or "base:stone.item")
        if id == 0 then return nil, -22 end
        args = { base__drop = { id = id, count = 1, pickup_delay = 1 } }
    elseif name == "base:falling_block" then
        arg = arg or "base:sand"
        local id = blocks.material(arg)
        if not id or id == 0 then return nil, -22 end
        args = { base__falling_block = { block = arg } }
    elseif arg then
        return nil, -22
    end
    -- Считаем и объекты, оставшиеся после извлечения других флешек
    local count = 0
    for uid in pairs(spawned) do
        if entities.exists(uid) then count = count + 1 else spawned[uid] = nil end
    end
    if count >= 64 then return nil, -28 end
    local e = entities.spawn(name, { x, y, z }, args)
    if not e then return nil, -5 end
    local uid = e:get_uid()
    spawned[uid] = device.owner
    return uid
end

local function own(device, uid)
    if spawned[uid] == device.owner and entities.exists(uid) then return entities.get(uid) end
end

function M.reset()
    spawned = {}
end

-- VoxelCore создаёт hud и gfx.weather после загрузки модулей мира
function M.hud(add)
    for _, key in ipairs({ "get_current", "get_fall_intensity", "is_transition" }) do
        if gfx and gfx.weather then add("weather." .. key, "", gfx.weather[key]) end
    end
    for _, key in ipairs({ "get_pos", "get_rot", "get_vel", "get_selected_block", "get_selected_entity",
        "get_spawnpoint", "get_entity", "is_flight", "is_noclip", "is_infinite_items",
        "is_instant_destruction", "get_interaction_distance" }) do
        local fn = player[key]
        if fn then add("player." .. key, "", function() return fn(hud.get_player()) end) end
    end
    add("player.get_dir", "", function() return vector(player.get_dir(hud.get_player())) end)
    add("inventory.size", "", function()
        local bag, hand = player.get_inventory(hud.get_player())
        return inventory.size(bag), hand
    end)
    add("inventory.get", "u", function(slot)
        local bag = player.get_inventory(hud.get_player())
        if slot >= inventory.size(bag) then return nil, -22 end
        local id, count = inventory.get(bag, slot)
        return item.name(id), count
    end)
end

function M.methods(add)
    for _, key in ipairs({ "get_total_time", "get_day_time", "get_day_time_speed", "is_day", "is_night",
        "get_generator", "get_seed" }) do
        if world[key] then add("world." .. key, "", world[key]) end
    end
    add("world.set_day_time", "n", function(t)
        if t < 0 or t > 1 then return nil, -22 end
        world.set_day_time(t)
        return true
    end)
    add("world.set_day_time_speed", "n", function(rate)
        if rate < 0 or rate > 1000 then return nil, -22 end
        world.set_day_time_speed(rate)
        return true
    end)
    add("item.index", "s", item.index)
    add("item.name", "u", item.name)
    add("item.defs_count", "", item.defs_count)
    for _, key in ipairs({ "stack_size", "placing_block", "uses", "model_name", "caption", "icon" }) do
        local fn = item[key]
        if fn then add("item." .. key, "s", function(name) return fn(item.index(name)) end) end
    end
    if item.emission then
        add("item.emission", "s", function(name) return unpack(item.emission(item.index(name))) end)
    end
    if item.has_tag then add("item.has_tag", "ss", function(name, tag) return item.has_tag(item.index(name), tag) end) end

    add("entities.defs_count", "", entities.defs_count)
    add("entities.def_index", "s", entities.def_index)
    add("entities.def_name", "u", entities.def_name)
    add("entities.def_solid", "u", entities.def_solid)
    if entities.def_hitbox then
        add("entities.def_hitbox", "u", function(id) return vector(entities.def_hitbox(id)) end)
    end
    add("entities.exists", "u", entities.exists)
    add("entities.get_def", "u", entities.get_def)
    add("entities.get_all_in_radius", "nnnn", function(x, y, z, r)
        if r <= 0 or r > 32 then return nil, -22 end
        return list(entities.get_all_in_radius({ x, y, z }, r))
    end)
    add("entities.get_all_in_box", "nnnnnn", function(x, y, z, w, h, d)
        if math.min(w, h, d) <= 0 or math.max(w, h, d) > 64 then return nil, -22 end
        return list(entities.get_all_in_box({ x, y, z }, { w, h, d }))
    end)
    add("entities.get_pos", "u", function(uid)
        local e = entities.get(uid)
        if e then return vector(e.transform:get_pos()) end
    end)
    add("entities.get_vel", "u", function(uid)
        local e = entities.get(uid)
        if e then return vector(e.rigidbody:get_vel()) end
    end)
    add("entities.spawn", "snnns?", spawn, true)
    add("entities.despawn", "u", function(device, uid)
        local e = own(device, uid)
        if not e then return nil, -13 end
        e:despawn()
        spawned[uid] = nil
        return true
    end, true)
    add("entities.set_pos", "unnn", function(device, uid, x, y, z)
        local e = own(device, uid)
        if not e then return nil, -13 end
        if not position(x, y, z) then return nil, -19 end
        e.transform:set_pos({ x, y, z })
        return true
    end, true)
    add("entities.set_vel", "unnn", function(device, uid, x, y, z)
        local e = own(device, uid)
        if not e then return nil, -13 end
        if math.max(math.abs(x), math.abs(y), math.abs(z)) > 32 then return nil, -22 end
        e.rigidbody:set_vel({ x, y, z })
        return true
    end, true)
end

return M
