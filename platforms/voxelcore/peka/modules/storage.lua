-- Метка на предмете относится только к каталогу носителей открытого мира
local sectors = require("machine.sectors")
local media = require("peka:media_api")
local storage = {}
local field = "peka:medium"
local root, files, nextId
local locks = {}
local maxFiles = require("peka:config").volumeFiles

function storage.reset()
    root, files, nextId = nil, nil, nil
    locks = {}
end

-- Большие образы принадлежат паку. У каждого привода своя позиция в файле
local function openImage(path, capacity)
    if not file.isfile(path) then return nil, "Нет образа   " .. path end
    local size = file.length(path)
    if size < 512 or size % 512 ~= 0 or size > capacity * 512 then return nil, "Неверный размер   " .. path end
    local stream = file.open(path, "rb")
    local pos, digest = 0, nil
    local function read(offset, n)
        if offset >= size then return "" end
        n = math.min(n, size - offset)
        if pos ~= offset then stream:seek("begin", offset) end
        local data = Bytearray_as_string(stream:read(n))
        pos = offset + #data
        if #data == n then return data end
    end
    -- Снимок хранит прежние два числа. Содержимое считаем один раз до извлечения
    local function fingerprint(yield)
        if not digest then
            local sum = 1
            for offset = 0, size - 1, 65536 do
                sum = sectors.adler(assert(read(offset, 65536), "Обрыв образа"), sum)
                if yield then yield() end
            end
            digest = sum
        end
        return size, digest
    end
    return sectors.open({
        fresh = true,
        readonly = true,
        readPage = read,
        fingerprint = fingerprint,
        close = function() stream:close() end
    }, capacity)
end

local function readonly(path, capacity)
    local ok, disk, reason = pcall(openImage, path, capacity)
    if not ok then return nil, "Не удалось открыть   " .. path end
    return disk, reason
end

local function directory()
    if root then return end
    local path = pack.data_file("peka", "volumes")
    file.mkdirs(path)
    local list = file.list(path)
    local id = 0
    for _, name in ipairs(list) do
        local n = tonumber(file.name(name):match("^v(%d+)_"))
        if n and n > id then id = n end
    end
    root, files, nextId = path .. "/", #list, id + 1
end

function storage.mount(box, index, capacity)
    if not capacity then return end
    local slot = index - 1
    if index == 9 then
        local kind = inventory.get(box.inv, slot)
        local path = media.image(item.name(kind))
        if path then return readonly(path, capacity) end
        if kind == item.index("peka:d2_data") or kind == item.index("peka:d2_data32") then
            local default = capacity == 65536 and "data32" or "data"
            local source = inventory.get_data(box.inv, slot, "peka:source")
            if source then
                if type(source) ~= "number" or source % 1 ~= 0 or source < 1 or source > 8 then
                    return nil, "Неверный номер образа"
                end
                return readonly("peka:programs/data" .. source .. ".img", capacity)
            elseif not inventory.get_data(box.inv, slot, field) and file.isfile("peka:programs/" .. default .. ".img") then
                return readonly("peka:programs/" .. default .. ".img", capacity)
            end
        end
    end
    local id = inventory.get_data(box.inv, slot, field)
    if id ~= nil then
        if type(id) ~= "number" or id < 1 or id > 2147483647 or id % 1 ~= 0 then return nil, "Ошибка номера носителя" end
        if locks[id] then return nil, "Носитель занят другим ПК" end
    end
    local function path(name)
        directory()
        return root .. "v" .. id .. "_" .. name
    end
    local function read(name, size)
        local filename = path(name)
        if not file.isfile(filename) then return end
        if file.length(filename) ~= size then return "" end
        local bytes = Bytearray_as_string(file.read_bytes(filename))
        if #bytes ~= size then return nil, -6 end
        return bytes
    end
    local function write(name, data)
        directory()
        if not id then
            if nextId > 2147483647 then return -7 end
            id, nextId = nextId, nextId + 1
        end
        local filename = path(name)
        local new = not file.isfile(filename)
        if new and files >= maxFiles then return -15 end
        local ok = file.write_bytes(filename, Bytearray(data))
        if new and file.isfile(filename) then files = files + 1 end
        if not ok then return -6 end
        if not locks[id] then
            if read(name, #data) ~= data and read(name, #data) ~= data then return -6 end
            inventory.set_data(box.inv, slot, field, id)
            require("peka:chassis").changed(box)
            locks[id] = true
        end
        return 0
    end
    local function remove(name)
        local filename = path(name)
        if file.isfile(filename) and file.remove(filename) then files = files - 1 end
    end
    local store = {
        fresh = not id,
        read = read,
        write = write,
        remove = remove,
        identity = function() return id end,
        close = function()
            if id then locks[id] = nil end
        end
    }
    local ok, disk = pcall(sectors.open, store, capacity)
    if not ok or not disk then return nil, "Не удалось открыть носитель" end
    if id then locks[id] = true end
    return disk
end

return storage
