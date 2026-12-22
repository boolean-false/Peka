-- Эхо-сервер должен вернуть те же байты. Адрес и порт задаёте вы
local net = require("net")
local protocol, host, port = arg[1], arg[2], tonumber(arg[3])
assert(host and port and (protocol == "tcp" or protocol == "udp"),
       "lua echo.lua tcp|udp адрес порт")
local connect = protocol == "tcp" and net.tcp_connect or net.udp_connect
local fd = assert(connect(host, port))
if net.wait(fd, net.ASK) == net.ASK then
    print("Подтвердите адрес на мониторе или роутере")
end
while assert(net.wait(fd, net.READY, 60000)) == 0 do end
local data = "Peka\0D2"
local pos = 1
while pos <= #data do
    assert(net.wait(fd, net.OUT, 5000) == net.OUT, "Сервер не готов")
    local sent = assert(net.write(fd, data:sub(pos)))
    assert(sent > 0, "Нет передачи")
    pos = pos + sent
end
local received = ""
repeat
    assert(net.wait(fd, net.IN, 5000) == net.IN, "Нет ответа")
    local part = assert(net.read(fd, 1024))
    assert(#part > 0, "Соединение закрыто")
    received = received .. part
until protocol == "udp" or #received >= #data
net.close(fd)
assert(received == data, "Ответ отличается")
print(protocol:upper() .. "   Ответ совпал")
