-- На втором ПК запустите hello_net.c
local net = require("net")
local fd = assert(net.udp(7420))
print("Ожидаю приветствие")
while assert(net.wait(fd, net.IN, 60000)) == 0 do end
local msg, host, port = assert(net.recvfrom(fd))
if msg == "Привет из C!\0" then
    print(host, msg:sub(1, -2))
    assert(net.sendto(fd, host, port, "Ответ из Lua!"))
end
net.close(fd)
