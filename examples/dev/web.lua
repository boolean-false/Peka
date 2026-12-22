-- lua web.lua URL. Адрес подтверждает игрок на мониторе или роутере
local net = require("net")
local url = assert(arg[1], "Укажите адрес http:// или https://")
local fd = assert(net.http("GET", url))
if net.wait(fd, net.ASK) == net.ASK then
    print("Подтвердите адрес на мониторе или роутере")
end
while assert(net.wait(fd, net.READY, 60000)) == 0 do end
print("HTTP", net.status(fd))
print(net.headers(fd))
local size = 0
while true do
    local part = assert(net.read(fd, 4096))
    if #part == 0 then break end
    size = size + #part
end
print("Байт", size)
net.close(fd)
