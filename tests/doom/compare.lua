-- Две независимые машины синхронизируются по готовым кадрам одной записи
return function(lab)
    local wad=lab.read("resource0.bin")
    local function machine(bytes)
        local pc=lab.computer.new(lab.vm.prepare(bytes,"auto"),{clock=function() return 0 end})
        pc:attach(0,wad)
        return pc
    end
    local function step(pc)
        local before=pc.cpu.steps
        repeat
            local state=pc:run(32768)
            if state=="frame" then return pc.frame end
            assert(state=="budget" and pc.cpu.steps-before<300000000,state.."\n"..pc.serial)
        until false
    end
    local indexed=machine(lab.game and lab.firmware() or lab.read("boot.d2"))
    local rgba=machine(lab.read("compare.d2"))
    local n=tonumber(os.getenv("D2_SAMPLES")) or 120
    for i=1,n do
        assert(step(indexed)==step(rgba),"Расхождение буфера RGBA на кадре "..i)
        if not lab.game then collectgarbage("step",500) end
    end
    assert(indexed.indexed and not rgba.indexed and indexed.bytesRead==rgba.bytesRead)
    assert(indexed.cpu.steps<rgba.cpu.steps)
    lab.write("doom-compare.bin",indexed.frame)
    lab.record("DEMO1, совпали все байты",n,"кадров, экономия команд на кадр",
               (rgba.cpu.steps-indexed.cpu.steps)/n)
end
