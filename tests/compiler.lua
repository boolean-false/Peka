return function(lab)
    local checks=0
    local function expect(name,buttons,value,output)
        local binary=lab.read(name..".d2")
        for _,mode in ipairs({"ref","auto"}) do
            local pc=lab.computer.new(lab.vm.prepare(binary,mode))
            pc:buttons(buttons)
            while pc.cpu.steps<100000 do
                local state=pc:run(7)
                if state~="budget" then break end
            end
            assert(pc.cpu.status=="halt" and pc.cpu.value==value and pc.serial==(output or ""),
                name.." "..mode.." ожидалось "..value.." получено "..tostring(pc.cpu.value))
            checks=checks+1
        end
    end
    expect("hello",0,42,"Hello from D2IR!\n")
    for buttons=0,7 do
        expect("abi",buttons,buttons==0 and 615 or 240)
        local a,b=5,8
        for _=1,buttons+13 do a,b=b,a+b end
        expect("phi",buttons,a)
        local n=buttons-17
        expect("widths",buttons,math.floor((n*251+n*19%65536)/3))
    end
    lab.record("C и D2IR","проверок",checks)
end
