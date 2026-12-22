-- Запуск готового образа. Содержимое serial отправляем в stdout
local platform=dofile((arg[0]:match("^(.*[/\\])") or "./").."peka.lua")
local clock=require("standalone.clock")
local path,max_frames,limit,mode,picture,keys,resource=...
assert(path,"Укажите путь к образу D2IR")
max_frames=tonumber(max_frames) or 1
limit=tonumber(limit) or 50000000
assert(max_frames>=1 and max_frames%1==0 and limit>=1 and limit%1==0)

local file=assert(io.open(path,"rb"))
local binary=file:read(4194305)
file:close()
local image=platform.vm.prepare(binary,mode or "auto")
local machine=platform.computer.new(image,{clock=clock.now})
machine:keyboard(tonumber(keys) or 0)
if resource then
    local data=assert(io.open(resource,"rb"))
    local bytes=data:read(67108865) or ""
    data:close()
    machine:attach(0,bytes)
end
local cpu=machine.cpu

while cpu.steps+machine.ioCost<limit do
    local status,used,value=machine:run(math.min(32768,limit-cpu.steps-machine.ioCost),machine.frames+1>=max_frames)
    if #machine.serial>0 then
        io.stdout:write(machine.serial)
        machine.serial=""
    end
    if status=="frame" then
        if machine.frames%2==0 then collectgarbage("step",500) end
        if picture then
            local output=assert(io.open(picture,"wb"))
            output:write(value)
            output:close()
        end
        if machine.frames>max_frames then error("Программа проигнорировала остановку экрана") end
    elseif status=="sleep" then
        clock.sleep(value)
    elseif status=="out" then
        print(value)
    elseif status=="halt" then
        io.stderr:write(string.format("Возврат %s   команд %d   кадров %d\n",tostring(value),cpu.steps,machine.frames))
        return
    elseif status=="fault" then
        local frame=cpu.stack[cpu.depth]
        error("Сбой "..value..", функция "..frame.fid..", команда "..frame.pc)
    end
    assert(used>0 or status=="sleep")
end
error("Программа исчерпала бюджет "..limit)
