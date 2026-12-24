-- Регистрация действует в пределах открытого мира
local api = { VERSION = 1 }
local drivers = {}
local shared = "peka:d2_usb"

local function name(s)
    return type(s) == "string" and s:match("^[a-z0-9_%-]+:[a-z0-9_%-]+$")
end

function api.register(spec)
    if type(spec) ~= "table" or not name(spec.item) or spec.item == shared then
        return nil, "Нужен предмет пака"
    end
    if not name(spec.protocol) or #spec.protocol > 31 then return nil, "Проверьте имя протокола USB" end
    if type(spec.version) ~= "number" or spec.version % 1 ~= 0 or spec.version < 1 or spec.version > 65535 then
        return nil, "Нужна версия протокола от 1 до 65535"
    end
    if type(spec.open) ~= "function" then return nil, "Нужна функция open" end
    if spec.model and (type(spec.model) ~= "string" or not spec.model:match("^[%w_%-]+$")) then
        return nil, "Нужно имя модели из preload.json"
    end
    local ok, id = pcall(item.index, spec.item)
    if not ok or not id or id == 0 or item.stack_size(id) ~= 1 then return nil, "Размер стопки USB должен быть 1" end
    if drivers[id] then return nil, "Предмет уже зарегистрирован   " .. spec.item end
    drivers[id] = { protocol = spec.protocol, version = spec.version, model = spec.model, open = spec.open }
    return true
end

function api.accepts(id)
    return drivers[id] ~= nil or id == item.index(shared)
end

function api.model(id)
    return drivers[id] and drivers[id].model or "peka_usb"
end

function api.prepare(id, bag, hand)
    if id == item.index(shared) then return require("peka:shared").prepare(bag, hand) end
    return drivers[id] ~= nil
end

function api.device(box, port)
    local slot = require("peka:usb").slot(port)
    local id = inventory.get(box.inv, slot)
    if id == item.index(shared) then
        local folder = require("peka:shared").open(box, port)
        if folder then return { folder = folder } end
        return
    end
    local spec = drivers[id]
    if not spec then return end
    local function open(emit, active)
        return spec.open({
            port = port,
            x = box.x,
            y = box.y,
            z = box.z,
            emit = emit,
            connected = function()
                return active() and block.get(box.x, box.y, box.z) == box.id and
                    inventory.get_block(box.x, box.y, box.z) == box.inv
                    and inventory.get(box.inv, slot) == id
            end
        })
    end
    return { protocol = spec.protocol, version = spec.version, open = open }
end

function api.clear()
    drivers = {}
end

return api
