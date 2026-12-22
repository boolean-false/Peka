-- Используем временный загрузочный образ, игровой архив для такой проверки не нужен
return function(lab)
    local bytes=lab.game and lab.firmware() or lab.read("boot.d2")
    local function run(image,keys,budget)
        local m=lab.computer.new(image)
        local sp=m.cpu:read(4,4)
        m:buttons(keys)
        repeat
            local state,used=m:run(budget)
            assert(used>0 and used<=budget and m.cpu.steps<20000000,"Превышен бюджет проверки движка")
            if state=="halt" then break end
            assert(state=="frame" or state=="budget",state.." "..tostring(m.cpu.value).." "..m.serial)
        until false
        if keys==0 then
            assert(m.cpu.value==0 and m.cpu:read(4,4)==sp,"Ошибка в проверке движка\n"..m.serial)
            assert(m.frames==1 and #m.frame==256000,"Ожидался один кадр RGBA")
            assert(m.serial:find("D2 config\nD2 zone\n",1,true) and
                   m.serial:find("D2 resource\nD2 screen\n",1,true),m.serial)
        else
            assert(m.cpu.value==70 and m.frames==0 and m.serial:find("W_InitFiles: no files found",1,true),
                   "Неожиданная остановка D_DoomMain\n"..m.serial)
        end
        return m.cpu.steps,m.frame,m.serial
    end

    local ref=lab.vm.prepare(bytes,"ref")
    local ticks,pixels,output=run(ref,0,283)
    local stop,_,message=run(ref,4,311)
    local fast=lab.vm.prepare(bytes,"auto")
    for _,budget in ipairs({29,32768}) do
        local n,p,s=run(fast,0,budget)
        assert(n==ticks and p==pixels and s==output,"Расхождение при отрисовке")
        local k,_,err=run(fast,4,budget)
        assert(k==stop and err==message,"Расхождение при старте без WAD")
    end
    lab.write(lab.game and "doom-voxel.bin" or "doom-standalone.bin",pixels)
    lab.record("Проверка движка","функций",#fast.funcs,"команд в образе",fast.info.instructions,
               "выполнено",ticks,"без WAD",stop,"резервных функций",fast.info.fallback)
end
