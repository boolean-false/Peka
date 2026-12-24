-- Источником состава служит инвентарь блока, в том числе у готового ПК
local config = require("peka:config")
local hardware = require("machine.hardware")
local interior = require("peka:interior")
local mechanics = require("peka:mechanics")
local M = { hardware = hardware, factory = { unpack(hardware.factory) } }
M.factory[9] = require("peka:media_api").boot
local lights = {}
local usb = require("peka:usb")
local devices = require("peka:usb_api")
local capacity = #hardware.slots + usb.count

local function model(id)
    if id == 0 then return false end
    local name = item.name(id)
    return name:match("^peka:(d2_%w+)$") or (hardware.parts[name] and name) or "unknown"
end

function M.choice(inv, slot)
    if not slot or slot < 0 or slot >= inventory.size(inv) then return end
    local id, count = inventory.get(inv, slot)
    if id ~= 0 then return { part = model(id), slot = slot, count = count, id = id } end
end

function M.key(x, y, z)
    return x .. "/" .. y .. "/" .. z
end

function M.valid(box)
    return block.get(box.x, box.y, box.z) == box.id and inventory.get_block(box.x, box.y, box.z) == box.inv
end

-- inventory.set меняет предмет, но не отмечает чанк для записи. Запись поля
-- нужна и при замене деталей, которые не меняют внешний вид закрытого корпуса
function M.changed(box)
    block.set_field(box.x, box.y, box.z, "installed", 1)
end

-- Настройки хранятся на плате и переезжают вместе с ней
local setupKey = "peka:bios"

function M.settings(box)
    local n = inventory.get_data(box.inv, 0, setupKey)
    if type(n) == "number" and n >= 0 and n <= 3 and n % 1 == 0 then return n end
    return 0
end

local function writeBoard(box, key, n)
    if not M.valid(box) or model(inventory.get(box.inv, 0)) ~= box.parts[1] then return false end
    if not pcall(inventory.set_data, box.inv, 0, key, n) or inventory.get_data(box.inv, 0, key) ~= n then
        return false
    end
    M.changed(box)
    return true
end

function M.saveSettings(box, n)
    return writeBoard(box, setupKey, n)
end

-- 0 - обычный фон, 1 - свободное время кадра, 2 - пауза после закрытия
function M.background(box, mode)
    local key = "peka:background"
    if mode ~= nil then return mode >= 0 and mode <= 2 and mode % 1 == 0 and writeBoard(box, key, mode) end
    local n = inventory.get_data(box.inv, 0, key)
    return (n == 1 or n == 2) and n or 0
end

local function refresh(box)
    for i = 1, #hardware.slots do
        box.parts[i] = model(inventory.get(box.inv, i - 1))
    end
    return box
end

-- Варианты отличаются только оболочкой и начальным заполнением инвентаря
local models = {
    ["peka:computer"] = { factory = true },
    ["peka:chassis"] = {},
    ["peka:t40"] = { factory = true, t40 = true },
    ["peka:t40_empty"] = { t40 = true }
}

function M.style(id)
    return id >= 0 and models[block.name(id)]
end

function M.get(x, y, z)
    local id = block.get(x, y, z)
    local style = M.style(id)
    if not style then return end
    local inv = inventory.get_block(x, y, z)
    if inv == 0 then
        -- В мире предыдущей версии у блока ещё не было инвентаря
        inv = inventory.create(capacity)
        inventory.bind_block(x, y, z, inv)
        if inventory.get_block(x, y, z) ~= inv then return end
    end
    if inventory.size(inv) ~= capacity then return end
    -- У готового ПК исходная модель закрыта, у пустого корпуса крышка снята
    local opened = style.factory and 1 or 0
    local box = {
        id = id,
        x = x,
        y = y,
        z = z,
        inv = inv,
        key = M.key(x, y, z),
        parts = {},
        t40 = style.t40,
        opened = opened,
        open = block.get_variant(x, y, z) % 2 == opened
    }
    if block.get_field(x, y, z, "installed") ~= 1 then
        local factory = style.factory
        for i = 1, #hardware.slots do
            if inventory.get(inv, i - 1) ~= 0 then
                factory = false
                break
            end
        end
        if factory then
            for i, part in ipairs(M.factory) do
                if part then inventory.set(inv, i - 1, assert(item.index("peka:" .. part)), 1) end
            end
        end
        M.changed(box)
    end
    return refresh(box)
end

local function appearance(box)
    local variant = box.open and box.opened or 1 - box.opened
    -- Нулевая модель готового ПК уже содержит дисковод
    local hasDrive = not not box.parts[8]
    local factory = box.opened == 1
    variant = variant + (box.parts[9] and 4 or hasDrive ~= factory and 2 or 0)
    local on = lights[box.key] == box.inv
    if on then variant = variant + 6 end
    if block.get_variant(box.x, box.y, box.z) ~= variant then
        block.set_variant(box.x, box.y, box.z, variant)
    end
    return interior.update(box, on)
end

function M.power(box, on)
    lights[box.key] = on and box.inv or nil
    -- Крышку могли снять уже после включения
    if M.valid(box) then M.present(box.x, box.y, box.z) end
end

function M.present(x, y, z)
    local box = M.get(x, y, z)
    if box then return appearance(box) end
end

function M.cover(box, open)
    if not M.valid(box) then return nil, "Корпус недоступен" end
    if box.open == open then return true end
    box.open = open
    mechanics.play(box, "latch", open and 1.06 or 0.94)
    appearance(refresh(box))
    return true
end

function M.available(pid, index)
    local inv = player.get_inventory(pid)
    local items = {}
    for slot = 0, inventory.size(inv) - 1 do
        local id, count = inventory.get(inv, slot)
        local part = model(id)
        if count == 1 and hardware.fits(index, part) then
            items[#items + 1] = { slot = slot, part = part }
        end
    end
    return items
end

local function put(inv, slot, id, data)
    if data then
        inventory.set(inv, slot, id, 1, data)
    else
        inventory.set(inv, slot, id, id == 0 and 0 or 1)
    end
end

-- Выбранная деталь и содержимое слота могли измениться, пока игрок смотрел на панель
function M.exchange(box, pid, index, choice, pc, hand)
    if not M.valid(box) or not hardware.slots[index] then return nil, "Корпус недоступен" end
    if pc and pc.stalled then pc = nil end
    if pc and index == 9 and not pc.bus.drive then return nil, "Дисковод недоступен" end
    local bag = player.get_inventory(pid)
    local inv = hand or bag
    local before = box.parts[index]
    refresh(box)
    if before ~= box.parts[index] then return nil, "Состав изменился" end
    local allowed, why = hardware.change(box.parts, index, choice and choice.part)
    if not allowed then return nil, why end
    local from = choice and choice.slot or inventory.find_by_item(inv, 0)
    if not from or from < 0 or from >= inventory.size(inv) then return nil, "Нет свободного места" end
    -- VoxelCore при закрытии возвращает предмет с курсора в свободную ячейку
    if hand and before then
        local free = inventory.find_by_item(bag, 0)
        if not free or free < 0 then return nil, "Освободите место в инвентаре" end
    end
    local new, n = inventory.get(inv, from)
    local old, m = inventory.get(box.inv, index - 1)
    if old ~= 0 and m ~= 1 then return nil, "Проверьте количество деталей" end
    if choice then
        if n ~= 1 or model(new) ~= choice.part or not hardware.fits(index, choice.part) then
            return nil, "Проверьте выбранную деталь"
        end
    elseif old == 0 or new ~= 0 then
        return nil, "Слот пуст"
    end
    local saved = inventory.get_all_data(box.inv, index - 1)
    local incoming = inventory.get_all_data(inv, from)
    put(box.inv, index - 1, new, incoming)
    local ok = pcall(put, inv, from, old, saved)
    if not ok then
        put(box.inv, index - 1, old, saved)
        return nil, "Не удалось обменять предметы"
    end
    if pc and (index == 7 or index == 9) then
        local disk, reason
        if choice then
            disk, reason = require("peka:storage").mount(box, index, hardware.parts[choice.part][3])
            if not disk then
                put(inv, from, new, incoming)
                put(box.inv, index - 1, old, saved)
                return nil, reason
            end
        end
        hardware.replace(pc, index, choice and choice.part, disk)
    end
    M.changed(box)
    mechanics.play(box, index == 9 and (choice and "insert" or "eject") or "socket", choice and 1 or 0.93)
    appearance(refresh(box))
    return true
end

-- Передние разъёмы не входят в состав платы и не зависят от дисковода
function M.flash(box, pid, port, insert, pc)
    local slot = usb.slot(port)
    if not slot or not M.valid(box) then return false end
    local bag, hand = player.get_inventory(pid)
    local src, from, dst, to = bag, hand, box.inv, slot
    if not insert then src, from, dst, to = dst, to, src, from end
    local id, n = inventory.get(src, from)
    if id == 0 or n ~= 1 or inventory.get(dst, to) ~= 0 then return false end
    if insert and not devices.prepare(id, bag, hand) then return false end
    inventory.move(src, from, dst, to)
    if inventory.get(dst, to) ~= id then return false end
    M.changed(box)
    if pc and pc.bus and pc.bus.usb then
        pc.bus:plug(port, devices.device(box, port))
    end
    mechanics.play(box, "socket", insert and 1.32 or 1.1, .72)
    interior.flash(box, port, insert, lights[box.key] == box.inv, id)
    return true
end

function M.broken(x, y, z)
    if not config.dropOnBreak then return M.remove(x, y, z) end
    local box = M.get(x, y, z)
    if not box then return end
    local drop = require("base:util").drop
    for i = 1, capacity do
        local id, count = inventory.get(box.inv, i - 1)
        if id ~= 0 then
            local data = inventory.get_all_data(box.inv, i - 1)
            drop({ x + 0.5, y + 0.5, z + 0.5 }, id, count, data)
            inventory.set(box.inv, i - 1, 0, 0)
        end
    end
    -- Корпус не должен выдавать заводской комплект при повторной установке
    drop({ x + 0.5, y + 0.5, z + 0.5 },
        block.get_picking_item(block.index(box.t40 and "peka:t40_empty" or "peka:chassis")), 1)
    interior.remove(box.key)
end

function M.remove(x, y, z)
    interior.remove(M.key(x, y, z))
end

function M.clear()
    lights = {}
    interior.clear()
end

return M
