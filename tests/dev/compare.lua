-- Одинаковые кнопки и объём памяти у гостевого CC и внешнего d2cc
local lab=require("platforms.standalone.peka")
local function run(name,expected)
    local f=assert(io.open(arg[1].."/"..name..".d2","rb"))
    local bytes=f:read("*a")
    f:close()
    local image=lab.vm.prepare(bytes,"auto")
    local steps=0
    for i,want in ipairs(expected) do
        local pc=lab.computer.new(image)
        pc:buttons(i-1)
        local cpu=pc.cpu
        local stack=cpu:read(4,4)
        repeat
            local state=pc:run(65536)
            if state~="budget" then break end
        until cpu.steps>=3000000
        assert(cpu.status=="halt" and cpu.value==want,
            ("%s, вход %d, ожидалось %d, получено %s %s"):format(name,i-1,want,cpu.status,tostring(cpu.value)))
        assert(cpu:read(4,4)==stack,name.." не восстановил стек")
        steps=steps+cpu.steps
    end
    return steps,#bytes
end

print("Программа       Бюджет CC / d2cc    Байты CC / d2cc")
local count=0
for line in io.lines() do
    local name,values=line:match("^(%S+) (.+)$")
    local expected={}
    for s in values:gmatch("%S+") do expected[#expected+1]=assert(tonumber(s)) end
    assert(#expected==8)
    local a,n=run("cc-"..name,expected)
    local b,m=run("llvm-"..name,expected)
    print(("%-13s %9d / %-9d %6d / %d"):format(name,a,b,n,m))
    count=count+#expected
end
assert(count>0)
print("Совпали результаты и состояние стека, входов на компилятор",count)
