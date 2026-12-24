-- Оригиналы живут за пределами общей папки, пока не проверена вся запись
local Store = {}
local block = 65536
local limit = require("machine.shared").bytes

local function stream(f, path, mode, fn)
    local s = file.open(path, mode)
    f.stream = s
    local ok, result = pcall(fn, s)
    f.stream = nil
    s:close()
    if not ok then error(result, 0) end
    return result
end

local function inspect(f, path, parts, charge)
    if file.isdir(path) then return { size = -1 } end
    if not file.isfile(path) then return end
    local size = file.length(path)
    assert(size >= 0 and size <= limit)
    local sum = 0
    local function take(data, n)
        assert(#data == n)
        if parts then parts[#parts + 1] = data end
        sum = crc32(data, sum)
        if charge then charge(n) end
    end
    if size <= block then
        take(Bytearray_as_string(file.read_bytes(path)), size)
    else
        stream(f, path, "rb", function(s)
            for i = 0, size - 1, block do
                local n = math.min(size - i, block)
                take(Bytearray_as_string(s:read(n)), n)
            end
        end)
    end
    return { size = size, sum = sum }
end

local function same(a, b)
    return a == b or (a and b and a.size == b.size and a.sum == b.sum)
end

local function write(f, path, data, meta, charge, active)
    if meta.size <= block then
        local ok, result = pcall(file.write_bytes, path, Bytearray(table.concat(data)))
        if not ok or not result then
            if active then active.state = inspect(f, path) end
            error(-5, 0)
        end
    else
        stream(f, path, "wb", function(s)
            local partial = { size = 0, sum = 0 }
            if active then active.state = partial end
            for _, part in ipairs(data) do
                s:write(Bytearray(part))
                partial.size, partial.sum = partial.size + #part, crc32(part, partial.sum)
                if charge then charge(#part) end
            end
        end)
    end
    local check = inspect(f, path, nil, charge)
    if same(check, meta) then return end
    -- Движок может подтвердить короткую запись. Чужую правку за неё не принимаем
    if active and check and check.size >= 0 and check.size < meta.size then
        local left, sum = check.size, 0
        for _, part in ipairs(data) do
            if left == 0 then break end
            local n = math.min(left, #part)
            sum = crc32(part:sub(1, n), sum)
            left = left - n
            if charge then charge(n) end
        end
        if sum == check.sum then active.state = check end
    end
    error(-5, 0)
end

local function slice(out, old, start, stop)
    while start < stop do
        local data = old[math.floor(start / block) + 1]
        local n = math.min(stop - start, block - start % block)
        local part = data and data:sub(start % block + 1, start % block + n) or ""
        out[#out + 1] = #part == n and part or part .. string.rep("\0", n - #part)
        start = start + n
    end
end

local function update(old, size, part)
    if not part then return old end
    local data = {}
    slice(data, part.replace and {} or old, 0, part.offset)
    for _, bytes in ipairs(part) do data[#data + 1] = bytes end
    if not part.replace then slice(data, old, part.offset + part.bytes, size) end
    return data
end

local function save(path, value)
    local data = json.tostring(value, true)
    local bytes = tostring(crc32(data)) .. "\n" .. data
    assert(file.write(path, bytes) and file.read(path) == bytes)
end

local function load(path)
    local sum, bytes = file.read(path):match("^(%d+)\n(.*)$")
    assert(sum and crc32(bytes) == tonumber(sum))
    return json.parse(bytes)
end

local function clean(f)
    local dir = f.journal
    if file.isdir(dir:sub(1, -2)) then
        for _, path in ipairs(file.list(dir:sub(1, -2))) do
            local name = path:sub(#dir + 1)
            if name == "index" or name == "failed" or name:match("^b%d+$") then pcall(file.remove, path) end
        end
        if #file.list(dir:sub(1, -2)) == 0 then pcall(file.remove, dir:sub(1, -2)) end
    end
end

local function finish(f)
    local marker = f.journal .. "pending"
    file.remove(marker)
    assert(not file.exists(marker))
    -- После снятия метки даже при сбое очистки откатывать запись нельзя
    f.active = nil
    pcall(clean, f)
end

local function undo(f, ops, failed, charge)
    for i = failed and failed.index or #ops, 1, -1 do
        local op = ops[i]
        local path = f.root .. "/" .. op.path
        local cur = inspect(f, path, nil, charge)
        if not same(cur, op.before) then
            local ours = same(cur, op.after) or failed and i == failed.index and same(cur, failed.state)
            if not op.before then
                if ours and cur then
                    if cur.size ~= -1 or #file.list(path) == 0 then assert(file.remove(path)) end
                end
            elseif op.before.size == -1 then
                if not cur then assert(file.mkdir(path)) end
            else
                if cur and not ours then
                    -- Во время отключения владелец мог отредактировать файл на хосте
                    local name = f.root .. "/restored-" .. i
                    local ext = op.path:match("(%.[%w]+)$") or ""
                    path = name .. ext
                    local n = 0
                    while file.exists(path) and not same(inspect(f, path, nil, charge), op.before) do
                        n = n + 1
                        path = name .. "-" .. n .. ext
                    end
                end
                local data = {}
                assert(same(inspect(f, f.journal .. "b" .. i, data, charge), op.before))
                write(f, path, data, op.before, charge)
            end
        end
    end
    finish(f)
end

function Store.recover(f, valid)
    local dir = f.journal
    if not file.isdir(dir:sub(1, -2)) then return end
    if not file.exists(dir .. "pending") then
        pcall(clean, f)
        return
    end
    local ops = load(dir .. "index")
    for _, op in ipairs(ops) do
        assert(#op.path > 0 and #op.path <= 250 and not op.path:match("^/") and not op.path:find("//", 1, true))
        assert(op.path:sub(-1) ~= "/")
        for name in op.path:gmatch("[^/]+") do assert(valid(name)) end
    end
    local failed
    if file.isfile(dir .. "failed") then
        local ok, value = pcall(load, dir .. "failed")
        if ok and type(value) == "table" and type(value.index) == "number"
            and value.index % 1 == 0 and value.index >= 0 and value.index <= #ops then
            failed = value
        end
    end
    undo(f, ops, failed)
end

-- При извлечении закрываем открытый файл. Повторное подключение продолжит откат
function Store.cancel(f)
    if f.stream then
        pcall(f.stream.close, f.stream)
        f.stream = nil
    end
    if f.active then
        pcall(save, f.journal .. "failed", f.active)
        f.active = nil
        f.failed = true
    end
end

local function conflict(f, id)
    local old = f.files[id]
    f.revision = f.revision + 1
    if old then old.revision, old.sum = f.revision, nil end
    f.checked = nil
    return -116
end

local function apply(f, ops, backup, payload, charge)
    local dir = f.journal
    file.mkdirs(dir:sub(1, -2))
    if file.exists(dir .. "failed") then
        file.remove(dir .. "failed")
        assert(not file.exists(dir .. "failed"))
    end
    save(dir .. "index", ops)
    for i, op in ipairs(ops) do
        if backup[op] then write(f, dir .. "b" .. i, backup[op], op.before, charge) end
    end
    assert(file.write(dir .. "pending", "1") and file.read(dir .. "pending") == "1")
    f.active = { index = 0 }
    for i, op in ipairs(ops) do
        local path = f.root .. "/" .. op.path
        if not same(inspect(f, path, nil, charge), op.before) then error(conflict(f, op.id), 0) end
        f.active = { index = i }
        if not op.after then
            if op.before.size == -1 then assert(#file.list(path) == 0) end
            assert(file.remove(path))
        elseif op.after.size == -1 then
            assert(file.mkdir(path))
        else
            write(f, path, payload[op], op.after, charge, f.active)
        end
    end
    finish(f)
end

function Store.publish(f, rows, parts, charge)
    local ops, remove, source, payload, backup = {}, {}, {}, {}, {}
    for id in pairs(parts) do if not rows[id] then return -22 end end
    for id, old in pairs(f.files) do
        local e = rows[id]
        local moved = not e or old.path ~= e.path
        if moved or parts[id] then
            local data = old.type == 1 and {} or nil
            local before = inspect(f, old.path, data, charge)
            if not before or before.size ~= (data and old.size or -1) or old.sum and old.sum ~= before.sum then
                return conflict(f, id)
            end
            source[id] = { before = before, data = data }
            if moved then
                local op = { id = id, path = old.path:sub(#f.root + 2), before = before }
                remove[#remove + 1] = op
                backup[op] = data
            end
        end
    end
    for id, e in pairs(rows) do
        local old, part = f.files[id], parts[id]
        local moved = not old or e.path ~= old.path
        if moved or part then
            if moved and file.exists(e.path) then return -17 end
            local prior = source[id]
            local op = { id = id, path = e.path:sub(#f.root + 2) }
            if not moved then op.before, backup[op] = prior.before, prior.data end
            if e.type == 1 then
                local data = update(prior and prior.data or {}, old and old.size or 0, part)
                local size, sum = 0, 0
                for _, bytes in ipairs(data) do
                    size, sum = size + #bytes, crc32(bytes, sum)
                    if charge then charge(#bytes) end
                end
                if size ~= e.size then return -22 end
                if e == old then
                    e = { path = e.path, type = e.type, size = e.size, name = e.name, parent = e.parent, id = id }
                    rows[id] = e
                end
                e.sum, e.offset, e.partial = sum, nil, nil
                op.after, payload[op] = { size = size, sum = sum }, data
            elseif part then
                return -22
            else
                op.after = { size = -1 }
            end
            e.revision = f.revision + 1
            ops[#ops + 1] = op
        elseif old.size ~= e.size then
            return -22
        end
    end
    if #ops == 0 and #remove == 0 then return 0 end
    -- Сначала копируем под новые имена, затем убираем старые, начиная с потомков
    table.sort(ops, function(a, b) return #a.path < #b.path end)
    table.sort(remove, function(a, b) return #a.path > #b.path end)
    for _, op in ipairs(remove) do ops[#ops + 1] = op end
    local ok, err = pcall(apply, f, ops, backup, payload, charge)
    if ok then return 0 end
    f.checked = nil
    if f.active then
        local failed = f.active
        f.active = nil
        pcall(save, f.journal .. "failed", failed)
        if not pcall(undo, f, ops, failed, charge) then f.failed = true end
    elseif file.isfile(f.journal .. "pending") then
        f.failed = true
    else
        pcall(clean, f)
    end
    return err == -116 and err or -5
end

return Store
