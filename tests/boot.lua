return function(lab)
    local binary=lab.game and lab.firmware() or lab.read("boot.d2")
    local vm=lab.vm
    assert(binary==vm.encode(vm.decode(binary)))
    local function frames(mode)
        local m=lab.computer.new(vm.prepare(binary,mode))
        local stream={}
        local calls=0
        repeat
            local before=m.cpu.steps
            local status,cost,value=m:run(32768,m.frames>=2)
            assert(cost>0 and cost<=32768 and m.cpu.steps==before+cost)
            calls=calls+1
            assert(calls<1024,"Демонстрационная программа зависла")
            if status=="frame" then
                assert(#value==256000 and m.frames<=3)
                stream[m.frames]=value
                m:buttons(m.frames==1 and 2 or 1)
            elseif status=="halt" then
                assert(m.frames==3 and value==0 and m.serial=="D2\n")
                break
            else
                assert(status=="budget","Остановка "..status.." "..tostring(value))
            end
        until false
        assert(stream[1]~=stream[2] and stream[2]~=stream[3])
        return table.concat(stream),m.cpu.steps
    end
    local fast,ticks=frames("auto")
    local ref,expected=frames("ref")
    assert(fast==ref and ticks==expected,"Кадры или стоимость разных исполнителей отличаются")
    local prefix=os.getenv("D2_SCENE")=="island" and "island-" or ""
    lab.write(prefix..(lab.game and "voxel.bin" or "standalone.bin"),fast)
    lab.record("Загрузка с D2IR",#binary,"байт, кадров",3,"команд",ticks,"сверено байт",#fast)
end
