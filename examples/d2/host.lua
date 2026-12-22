-- Путь задаёт приложение. В архиве сохранено расположение core/ и examples/
local root=(arg[0]:match("^(.*[/\\])") or "./").."../../"
package.path=root.."core/?.lua;"..package.path
local vm=require("d2").new()
local file=assert(io.open(assert(arg[1],"Укажите файл гостя .d2"),"rb"))
local bytes=file:read(4194305)
file:close()
local image=vm.prepare(bytes)

-- Два экземпляра исполняют один образ, у каждого своя память и свои устройства
local function run(sensor)
    local cpu=image:spawn()
    local power
    local budget=2000000
    while cpu.steps<budget do
        local state,used,value=cpu:run(math.min(4096,budget-cpu.steps))
        if state=="wait" then
            local arg=cpu.argument
            if value==256 then
                cpu:resume(sensor)
            elseif value==257 and arg>=0 and arg<=100 then
                power=arg
                cpu:resume(0)
            elseif value==1 and arg>=0 and arg<256 then
                io.write(string.char(arg))
                cpu:resume(0)
            else
                cpu:resume(-1)
            end
        elseif state=="halt" then
            assert(value==0 and power==100-sensor,"Ошибка гостя")
            if arg[2]=="--stats" then io.stderr:write(cpu.steps," команд D2IR\n") end
            return
        else
            assert(state=="budget" and used>0,"Сбой D2 VM "..tostring(value))
        end
    end
    error("Превышен бюджет команд")
end

run(23)
run(91)
