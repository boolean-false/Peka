-- Эталоны небольших C-программ вычисляются нативно, отдельно от компилятора D2IR
return function(lab)
    local checks=0
    local resource=("\0A\255z"):rep(16385).."B"
    local function get32(cpu,offset)
        local a,b,c,d=cpu:read(offset,4):byte(1,4)
        return a+b*256+c*65536+d*16777216
    end

    local function run(image,keys,budget,expected,label)
        local pc=lab.computer.new(image)
        pc:buttons(keys)
        if label:find("d2cc-resources",1,true) then pc:attach(keys,resource) end
        local cpu=pc.cpu
        local start=get32(cpu,4)
        local limit=label:find("d2cc-libc_text",1,true) and 400000 or 100000
        while cpu.steps<limit do
            local state,used=pc:run(budget)
            assert(used>0 and used<=budget,label)
            if state~="budget" then break end
        end
        if expected=="memory" or expected=="trap" then
            assert(cpu.status=="fault" and cpu.value==expected,label)
            assert(get32(cpu,4)<=cpu.size,label.." повреждён указатель стека")
        elseif expected:sub(1,4)=="exit" then
            assert(cpu.status=="halt" and cpu.value==tonumber(expected:sub(5)),label)
        else
            assert(cpu.status=="halt" and cpu.value==tonumber(expected),
                label.." ожидалось "..expected..", получено "..cpu.status.." "..tostring(cpu.value))
            assert(get32(cpu,4)==start,label.." стек не восстановлен")
        end
        if label:find("d2cc-resources",1,true) then
            assert(pc.bytesRead==65545 and pc.ioCost==1023,label.." стоимость чтения")
        end
        if label:find("d2cc-exit",1,true) then
            assert(pc.serial==(keys<6 and "x" or ""),label.." неверная выгрузка буфера")
        end
        if label:find("d2cc-files",1,true) then
            assert(pc.serial=="D2/"..keys.."\n",label.." неверный вывод")
        end
        checks=checks+1
        return cpu.steps
    end

    for line in lab.read("d2cc-cases.txt"):gmatch("[^\r\n]+") do
        local name,values=line:match("^(%S+) (.+)$")
        local binary=lab.read(name..".d2")
        assert(lab.vm.encode(lab.vm.decode(binary))==binary,name)
        local ref,fast=lab.vm.prepare(binary,"ref"),lab.vm.prepare(binary,"auto")
        local keys=0
        for expected in values:gmatch("%S+") do
            local label=name.." кнопки "..keys
            local steps=run(ref,keys,1+keys,expected,label.." ref")
            assert(steps==run(fast,keys,32768,expected,label.." auto"),label.." число команд")
            assert(steps==run(fast,keys,3+keys,expected,label.." auto"),label.." короткий бюджет")
            keys=keys+1
        end
        assert(keys==8,name)
    end
    assert(checks>0)
    lab.record("d2cc, значения и состояние стека","проверок",checks)
end
