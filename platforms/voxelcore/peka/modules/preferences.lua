-- Настройки игрока не попадают в образ гостевого диска или снимок ПК
local M = { 
    size = 100, 
    brightness = 100, 
    volume = 100, 
    host = jit.os == "OSX" and "right-alt" or "right-ctrl"
}

local path
local function read()
    path = pack.shared_file("peka", "display.json")
    if not file.isfile(path) or file.length(path) > 4096 then return end
    local saved = json.parse(file.read(path))
    for k, min in pairs({ size = 0, brightness = 20, volume = 0 }) do
        local n = saved[k]
        local max = k == "size" and 400 or 100
        if type(n) == "number" and n % 1 == 0 and n >= min and n <= max and (k ~= "size" or n == 0 or n >= 75) then
            M[k] = n
        end
    end
    if saved.host == "right-ctrl" or saved.host == "right-alt" then M.host = saved.host end
    M.integer = saved.integer == true
end

if vc.is_client() then pcall(read) end

function M.save()
    if not path then return end
    local ok, written = pcall(file.write, path, json.tostring({
        size = M.size, brightness = M.brightness, volume = M.volume, host = M.host, integer = M.integer == true
    }, true))
    if not ok or written == false then print("Peka", "Не удалось записать настройки монитора") end
end

return M
