-- Список сетей этого мира. PekOS хранит подключения на системном диске
local net = require("net")
if arg[1] == "--leave" then
    assert(net.leave())
elseif arg[1] == "--saved" then
    for _, name in ipairs(assert(net.saved())) do print(name) end
    return
elseif arg[1] == "--forget" then
    assert(net.forget(assert(arg[2], "Укажите имя сети")))
elseif arg[1] then
    local ok, err = net.join(arg[1], arg[2])
    if not ok then
        print(err == -13 and "Неверный пароль" or "Ошибка Wi-Fi " .. err)
        return
    end
end
local list = assert(net.wifi())
if #list == 0 then print("Поставьте роутер") end
for _, ap in ipairs(list) do
    local status = ap.active and "Подключено" or ap.saved and "Сохранено" or ""
    print(ap.ssid .. "   " .. (ap.locked and "Пароль" or "Открытая") .. "   " .. status)
end
