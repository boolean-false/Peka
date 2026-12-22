return function(lab)
    local now=lab.game and lab.time or require("standalone.clock").now
    local begin=now()
    local bytes=lab.game and lab.firmware() or lab.read("boot.d2")
    local image=lab.vm.prepare(bytes,"auto")
    local pc=lab.computer.new(image,{clock=now})
    pc:attach(0,lab.read("resource0.bin"))
    local meter=lab.load("doom/meter")(now,lab.write,begin)
    local function step()
        local before=pc.cpu.steps
        repeat
            local state,used,v=pc:run(32768)
            if state=="frame" or state=="halt" then return state end
            assert(state=="budget",state.." "..tostring(v).."\n"..pc.serial)
            assert(pc.cpu.steps-before<300000000,"Нет следующего кадра\n"..pc.serial)
        until false
    end
    repeat
        assert(step()=="frame","Игра завершилась до конца замера\n"..pc.serial)
        if not lab.game and pc.frames%2==0 then collectgarbage("step",500) end
        meter.frame(pc)
    until meter.done()
    meter.report()
    if os.getenv("D2_FULL")=="yes" then
        assert(step()=="halt" and pc.cpu.value==0,"Нет штатного выхода из демо\n"..pc.serial)
        meter.verifyEnd(pc.serial)
    end
end
