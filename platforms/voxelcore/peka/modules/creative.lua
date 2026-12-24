local config = require("peka:config")
local blocks = require("peka:creative_blocks")
local scene = require("peka:creative_world")
local Creative = {}
local Device = {}
Device.__index = Device
local methods, names = {}, {}
local active = {}
local cells, requests, spawns = 64, 256, 2

local function allowed(ctx)
    -- Стандартное правило появляется при открытии HUD. В headless его может не быть
    local cheats = rules.get("allow-cheats")
    return config.creative and (cheats == true or cheats == nil and vc.is_headless()) and ctx.connected()
end

local function unschedule(device)
    for i, d in ipairs(active) do
        if d == device then
            table.remove(active, i)
            break
        end
    end
end

function Device:close()
    unschedule(self)
    self.jobs, self.recent, self.pending = {}, {}, 0
end

local function finish(device, i, status)
    local job = table.remove(device.jobs, i)
    device.pending = device.pending - job.total
    job.status = status
    if #device.recent == 16 then table.remove(device.recent, 1) end
    table.insert(device.recent, job)
    device.ctx.emit(table.concat({ "job", job.number, status, job.index, job.changed }, "\t"))
end

-- Общий бюджет на мир. Внутри тика даём каждому занятому разъёму по восемь блоков
function Creative.tick()
    cells, requests, spawns = 64, 256, 2
    if #active == 0 then return end
    local untilTime = time.precise_time() + .001
    while #active > 0 and cells > 0 do
        local device = table.remove(active, 1)
        if allowed(device.ctx) then
            local job = device.jobs[1]
            for i = 1, math.min(8, cells) do
                cells = cells - 1
                local ok, err = pcall(blocks.step, job)
                if not ok or err or job.index == job.total then
                    finish(device, 1, ok and (err or 0) or -5)
                    break
                end
            end
            if #device.jobs > 0 then table.insert(active, device) end
        else
            device:close()
        end
        if time.precise_time() >= untilTime then break end
    end
end

function Creative.clear()
    active = {}
    scene.reset()
end

local function enqueue(d, ...)
    local job, err = blocks.plan(...)
    if not job then return nil, err end
    if #d.jobs >= 16 or d.pending + job.total > 65536 then return nil, -28 end
    if #d.jobs == 0 then table.insert(active, d) end
    d.pending = d.pending + job.total
    d.serial = d.serial + 1
    job.number = d.serial
    table.insert(d.jobs, job)
    return job.number
end

-- Сигнатуры задают число аргументов. s - имя, i - координата блока, u - номер, n - число
local function add(name, args, fn, device)
    if not fn then return end
    local optional = args:sub(-1) == "?"
    if optional then args = args:sub(1, -2) end
    names[#names + 1] = name
    methods[name] = { args = args, min = #args - (optional and 1 or 0), fn = fn, device = device }
end

blocks.methods(add)
scene.methods(add)
add("origin", "", function(d) return d.ctx.x, d.ctx.y, d.ctx.z end, true)
add("api.count", "", function() return #names end)
add("api.method", "u", function(i)
    local name = names[i]
    if name then
        local m = methods[name]
        return name, m.min, #m.args
    end
end)
add("block.set", "iiisu?", function(d, x, y, z, name, rotation)
    if #d.jobs > 0 then return nil, -16 end
    if cells == 0 then return nil, -11 end
    local id, err = blocks.material(name, rotation)
    if not id then return nil, err end
    cells = cells - 1
    return blocks.write(x, y, z, id, nil, rotation)
end, true)
add("block.fill", "iiiiiisu?", enqueue, true)
add("block.replace", "iiiiiissu?", function(d, x, y, z, u, v, w, from, to, rotation)
    return enqueue(d, x, y, z, u, v, w, to, rotation, from)
end, true)
add("job.status", "u", function(d, id)
    for _, job in ipairs(d.jobs) do
        if job.number == id then return "pending", job.index, job.total, job.changed end
    end
    for _, job in ipairs(d.recent) do
        if job.number == id then return job.status, job.index, job.total, job.changed end
    end
    return nil, -2
end, true)
add("job.cancel", "u", function(d, id)
    for i, job in ipairs(d.jobs) do
        if job.number == id then
            finish(d, i, -125)
            if #d.jobs == 0 then unschedule(d) end
            return true
        end
    end
    return nil, -2
end, true)
table.sort(names)

function Creative.hud()
    if methods["player.get_dir"] then return end
    scene.hud(add)
    table.sort(names)
end

local function invoke(m, device, args)
    if m.device then return m.fn(device, unpack(args)) end
    return m.fn(unpack(args))
end

function Device:request(op, data, cap)
    if op ~= 1 then return nil, -38 end
    if not allowed(self.ctx) then
        if #self.jobs > 0 then self:close() end
        return nil, -13
    end
    if requests <= 0 then return nil, -11 end
    requests = requests - 1
    if #data > 1024 or data:find("[%z\1-\8\10-\31]") or data:find("\t\t", 1, true)
        or data:sub(-1) == "\t" or data:sub(1, 1) == "\t" then
        return nil, -22
    end
    local parts = data:gmatch("[^\t]+")
    local name = parts()
    local m = methods[name]
    if not m then return nil, -38 end
    local args = {}
    for s in parts do
        local i = #args + 1
        if i > #m.args or #s > 128 then return nil, -22 end
        local kind = m.args:sub(i, i)
        if kind == "s" then
            if not s:match("^[%w_%.:%-]+$") then return nil, -22 end
            args[i] = s
        else
            local n = tonumber(s)
            local limit = kind == "u" and 2147483647 or 16777216
            if not n or not (math.abs(n) <= limit) or kind == "u" and n < 0 or kind ~= "n" and n % 1 ~= 0 then
                return nil, -22
            end
            args[i] = n
        end
    end
    if #args < m.min then return nil, -22 end
    -- До изменения мира проверяем, что номер задания или сущности поместится в ответ
    if cap == 0 or (name == "block.fill" or name == "block.replace") and cap < #tostring(self.serial + 1) then
        return nil, -90
    end
    if name == "entities.spawn" then
        if cap < 20 then return nil, -90 end
        if spawns <= 0 then return nil, -11 end
        spawns = spawns - 1
    end
    local result = { pcall(invoke, m, self, args) }
    if not result[1] then return nil, -22 end
    if result[2] == nil then return nil, result[3] or -2 end
    for i = 2, #result do
        local v = result[i]
        if type(v) == "boolean" then
            result[i] = v and 1 or 0
        elseif type(v) == "string" then
            result[i] = v:gsub("[%z\t\r\n]", " ")
        elseif type(v) ~= "number" then
            return nil, -5
        end
    end
    return table.concat(result, "\t", 2)
end

Creative.device = {
    item = "peka:d2_creative",
    protocol = "peka:creative",
    version = 1,
    model = "peka_creative",
    open = function(ctx)
        return setmetatable({ ctx = ctx, owner = {}, jobs = {}, recent = {}, serial = 0, pending = 0 }, Device)
    end
}

return Creative
