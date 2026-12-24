-- Общие папки находятся внутри сохранения мира
local limits = require("machine.shared")
local usb = require("peka:usb")
local Store = require("peka:shared_store")
local Shared = {}
local Folder = {}
Folder.__index = Folder
local mounted = {}
local key = "peka:shared"
local function label(id) return string.format("USB-%04d", id) end

local function prepare(inv, slot)
    local root = pack.data_file("peka", "shared")
    file.mkdirs(root)
    local id = inventory.get_data(inv, slot, key)
    if id == nil then
        local seq = root .. "/.next"
        id = file.isfile(seq) and tonumber(file.read(seq)) or 1
        if not id or id % 1 ~= 0 or id < 1 then return end
        while id <= 999999 and file.exists(root .. "/" .. label(id)) do id = id + 1 end
        if id > 999999 then return end
        file.write(seq, tostring(id + 1))
        if tonumber(file.read(seq)) ~= id + 1 then return end
    end
    if type(id) ~= "number" or id % 1 ~= 0 or id < 1 or id > 999999 or mounted[id] then return end
    local path = root .. "/" .. label(id)
    if not file.isdir(path) and not file.mkdir(path) then return end
    inventory.set_data(inv, slot, key, id)
    inventory.set_caption(inv, slot, "Shared " .. label(id))
    inventory.set_description(inv, slot, file.path(path))
    return id, path
end

function Shared.prepare(inv, slot)
    local ok, id, path = pcall(prepare, inv, slot)
    if ok then return id, path end
end

-- Допускаем только один компонент пути, переносимый между macOS и Windows
local function valid(name)
    if #name < 1 or #name > 47 or name:sub(1, 1) == "." or name:find('[%z\1-\31/:\\*?"<>|]')
        or name:find("[ .]$") then
        return false
    end
    local base = name:lower():match("^[^.]*"):gsub(" +$", "")
    return base ~= "aux" and base ~= "con" and base ~= "nul" and base ~= "prn"
        and not base:match("^com%d$") and not base:match("^lpt%d$")
end

function Shared.open(box, port)
    local slot = usb.slot(port)
    if inventory.get(box.inv, slot) ~= item.index("peka:d2_usb") then return end
    local id, path = Shared.prepare(box.inv, slot)
    if not id then return end
    local journal = pack.data_file("peka", "recovery") .. "/" .. label(id) .. "/"
    local f = setmetatable({ id = id, root = path, journal = journal, revision = 0, files = {} }, Folder)
    if not pcall(Store.recover, f, valid) then return end
    mounted[id] = true
    return f
end

function Folder:cancel()
    Store.cancel(self)
    self.pending, self.staged = nil, 0
end

function Folder:close()
    self:cancel()
    mounted[self.id] = nil
end

local function collect(root, old)
    local index, used, rows, existing = {}, {}, {}, {}
    for id, e in pairs(old) do existing[e.path] = id end
    local bytes = 0
    local function visit(path, parent, depth)
        if depth > 16 then return -36 end
        local names = file.list(path)
        table.sort(names)
        for _, p in ipairs(names) do
            local name = p:sub(#path + 2)
            if p:sub(1, #path + 1) ~= path .. "/" then return -5 end
            if name:sub(1, 1) ~= "." then
                if not valid(name) or #p - #root > 250 then return -36 end
                local lower = p:lower()
                if index[lower] then return -17 end
                index[lower] = true
                if #rows >= limits.entries then return -23 end
                local dir = file.isdir(p)
                if not dir and not file.isfile(p) then return -5 end
                local size = dir and 0 or file.length(p)
                bytes = bytes + size
                if size < 0 or bytes > limits.bytes then return -28 end
                local id = existing[p]
                local e = { id = id, path = p, name = name, type = dir and 2 or 1, size = size, up = parent }
                if id then used[id] = true end
                rows[#rows + 1] = e
                if dir then
                    local err = visit(p, e, depth + 1)
                    if err then return err end
                end
            end
        end
    end
    local err = visit(root, nil, 0)
    if err then return nil, err end
    local nextId, out = limits.entries, {}
    for _, e in ipairs(rows) do
        if not e.id then
            while used[nextId] do nextId = nextId - 1 end
            e.id = nextId
            nextId = nextId - 1
        end
        e.parent = e.up and e.up.id or 0
        e.up = nil
        out[e.id] = e
    end
    return out
end

-- Опрашиваем каталог только по обращению гостя, содержимое файлов не загружаем
function Folder:scan(force)
    if self.failed then return -5 end
    local now = time.precise_time()
    if not force and self.checked and now - self.checked < .5 then return self.revision end
    local rows, err = collect(self.root, self.files)
    if not rows then return err end
    local changed = self.revision == 0
    for id, e in pairs(rows) do
        local old = self.files[id]
        if old and e.path == old.path and e.type == old.type and e.size == old.size and e.parent == old.parent then
            rows[id] = old
        else
            e.revision = self.revision + 1
            changed = true
        end
    end
    for id in pairs(self.files) do if not rows[id] then
            changed = true
            break
        end end
    if changed then
        self.files = rows
        self.revision = self.revision + 1
        self:cancel()
    end
    self.checked = now
    return self.revision
end

local function readPart(stream, pos, n)
    if pos > 0 then stream:seek("begin", pos) end
    return Bytearray_as_string(stream:read(n))
end

function Folder:read(id, pos, n)
    if self.failed then return nil, -5 end
    local e = self.files[id]
    if not e or e.type ~= 1 then return nil, -2 end
    if not file.isfile(e.path) or file.length(e.path) ~= e.size then
        self.checked = nil
        return nil, -116
    end
    n = math.min(n, e.size - pos)
    if n <= 0 then return "" end
    local stream = file.open(e.path, "rb")
    local ok, data = pcall(readPart, stream, pos, n)
    stream:close()
    if not ok or #data ~= n then return nil, -5 end
    -- У VoxelCore нет времени изменения. Для прочитанного документа запоминаем
    -- содержимое контрольной суммой, в том числе при замене на файл той же длины
    if pos == 0 then e.offset, e.partial = 0, 0 end
    if pos == e.offset then
        e.partial = crc32(data, e.partial)
        e.offset = pos + n
        if e.offset == e.size then
            if e.sum and e.sum ~= e.partial then
                self.revision = self.revision + 1
                e.revision = self.revision
                self:cancel()
            end
            e.sum = e.partial
        end
    end
    return data
end

function Folder:stage(id, pos, data, replace)
    if self.failed then return -5 end
    if not self.pending then self.pending, self.staged = {}, 0 end
    local part = self.pending[id]
    if not part then
        part = { offset = pos, replace = replace, bytes = 0 }
        self.pending[id] = part
    elseif replace or pos ~= part.offset + part.bytes then
        return -22
    end
    if self.staged + #data > limits.bytes then return -28 end
    if #data > 0 then
        part[#part + 1] = data
        part.bytes = part.bytes + #data
        self.staged = self.staged + #data
    end
    return 0
end

local function resolve(root, rows, id, depth)
    if id == 0 then return root end
    local e = rows[id]
    if not e or depth >= 16 or (depth > 0 and e.type ~= 2) then return end
    local parent = resolve(root, rows, e.parent, depth + 1)
    if parent then return parent .. "/" .. e.name end
end

local function layout(folder, changes)
    local rows, paths = {}, {}
    for id, e in pairs(folder.files) do rows[id] = e end
    for id, e in pairs(changes) do
        if e.type == 0 then
            if not rows[id] then return nil, -2 end
            rows[id] = nil
        else
            if not valid(e.name) or (e.type ~= 1 and e.type ~= 2) or (e.type == 2 and e.size ~= 0)
                or (rows[id] and rows[id].type ~= e.type) then
                return nil, -22
            end
            e.revision = folder.revision + 1
            rows[id] = e
        end
    end
    local total = 0
    for id, e in pairs(rows) do
        local path = resolve(folder.root, rows, id, 0)
        if not path or #path - #folder.root > 250 then return nil, -36 end
        if paths[path:lower()] then return nil, -17 end
        paths[path:lower()] = true
        total = total + e.size
        if total > limits.bytes then return nil, -28 end
        if e.path and e.path ~= path then
            -- Перенос родительской папки меняет и путь каждого потомка
            local copy = {}
            for k, v in pairs(e) do copy[k] = v end
            rows[id], e = copy, copy
        end
        e.path = path
    end
    return rows
end

function Folder:commit(changes, charge)
    local before = self.revision
    local parts = self.pending or {}
    self:cancel()
    local current = self:scan(true)
    if current < 0 then return current end
    if current ~= before then return -116 end
    local rows, err = layout(self, changes)
    if not rows then return err end
    err = Store.publish(self, rows, parts, charge)
    if err ~= 0 then return err end
    self.files, self.revision = rows, before + 1
    return 0
end

return Shared
