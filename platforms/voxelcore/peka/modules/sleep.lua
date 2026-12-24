-- Снимок принадлежит корпусу в конкретном мире. Данные HDD остаются в volumes
local H = require("machine.hibernate")
local publication = require("peka:publication")
local M = {}
local root = "world:data/peka/hibernate/"
local limit = 512 * 1024 * 1024
local unreadable = {}
local used

local function path(p)
    return root .. "pc_" .. p.x .. "_" .. p.y .. "_" .. p.z .. ".d2h"
end

function M.reset()
    used = nil
end

function M.exists(p)
    return file.isfile(publication.active(path(p)))
end

function M.discard(p)
    used = nil
    publication.remove(path(p))
end

local function write(pc, pool)
    if not used then
        file.mkdirs(root)
        local total = 0
        for _, name in ipairs(file.list(root)) do
            if file.isfile(name) and not name:match("%.b$") then total = total + file.length(name) end
        end
        used = total
    end
    local name = publication.active(path(pc.box))
    local bytes = H.save(pc, pool, crc32)
    local size = used - (file.isfile(name) and file.length(name) or 0) + #bytes
    assert(size <= limit, "Снимки ПК заняли 512 МиБ")
    used = publication.write(path(pc.box), bytes) and size or nil
    pc.saved = not pc.clock
    pc.saveError = nil
    return #bytes
end

function M.save(pc, pool)
    if pc.saved or pc.waking or not H.canSave(pc) then return end
    local ok, result = pcall(write, pc, pool)
    if not ok then
        used = nil
        local message = tostring(result):match("([^:]+)$") or "Ошибка записи"
        if pc.saveError ~= message then print("Peka", "Состояние ПК не сохранено", pc.box.key, result) end
        pc.saveError = message
        return nil, message
    end
    return result
end

local function read(name, n)
    local bytes = Bytearray_as_string(file.read_bytes(name))
    assert(#bytes == n)
    return bytes
end

-- Проверку большой программы можно растянуть на несколько кадров
function M.wake(pc, pool, loader)
    if H.diskError(pc) then return end
    local name = publication.active(path(pc.box))
    if not file.isfile(name) then return end
    return coroutine.create(function()
        local ok, n = pcall(file.length, name)
        if not ok or not n or n < 0 then error(unreadable, 0) end
        assert(n > 0 and n <= H.limit, "Неверный размер снимка")
        local loaded, bytes = pcall(read, name, n)
        if not loaded then error(unreadable, 0) end
        H.restore(bytes, pc, pool, loader, coroutine.yield, crc32)
    end)
end

function M.step(pc, deadline)
    repeat
        local ok, reason = coroutine.resume(pc.waking)
        if not ok then
            if reason == H.capacity or reason == unreadable then
                pc.waking = nil
                if reason == unreadable then return nil, "Ошибка чтения снимка. Повторите запуск" end
                return nil, "Лимит ОЗУ мира. Снимок сохранён"
            end
            pc.wakeError = tostring(reason):match("([^:]+)$") or "Ошибка восстановления"
            print("Peka", "Обычная загрузка", pc.box.key, pc.wakeError)
            M.discard(pc.box)
        end
        if not ok or coroutine.status(pc.waking) == "dead" then
            pc.waking = nil
            return true
        end
    until time.precise_time() >= deadline
end

return M
