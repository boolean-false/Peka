-- Длинный прогон без окна. Считываем из нативного эталона по одному кадру
local lab = require("platforms.standalone.peka")
local image, frames = ...
local file = assert(io.open(image, "rb"))
local binary = file:read("*a")
file:close()
local native = assert(io.open(frames, "rb"))
local machine = lab.computer.new(lab.vm.prepare(binary, "auto"))
local lo, hi = math.huge, 0
for i = 1, 256 do
    local prev = machine.cpu.steps
    local status
    repeat
        status = machine:run(32768, i == 256)
        assert(status == "frame" or status == "budget", status)
        assert(machine.cpu.steps - prev < 50000000, "Зависание кадра " .. i)
    until status == "frame"
    local cost = machine.cpu.steps - prev
    lo, hi = math.min(lo, cost), math.max(hi, cost)
    assert(native:read(256000) == machine.frame, "Не совпал кадр " .. i)
end
assert(native:read(1) == nil)
native:close()
assert(machine:run(32768) == "halt" and machine.cpu.value == 0 and machine.serial == "D2\n")
print("Сверены 256 кадров острова, команд на кадр", lo, hi)
