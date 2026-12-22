-- Ставим с реальных предметов. HDD и обе смены диска проходят через инвентарь VoxelCore
return function(box,pid,case)
    local lab=require("peka:platform")
    local bus=require("peka:machine/bus")
    local storage=require("peka:storage")
    local api=require("peka:media_api")
    local screen=require("peka:machine/console")
    local installer=assert(loadstring(file.read("script:installer.lua"),"@tests/installer.lua"))()
    local bag=player.get_inventory(pid)
    local pool=lab.pool.new(lab.vm.prepare(lab.firmware(true)))
    local pc,now=nil,0
    local function expect(input,text,prompt)
        now=now+0.02
        if input then pc:input(input) end
        for i=1,30000 do
            local state,used,delay=pc:run(65536)
            now=now+used/100000000
            if state=="frame" then
                local page=installer(pc)
                if page==text then return end
                if page=="error" then
                    file.write_bytes("export:dev-error.bin",Bytearray(pc.frame))
                    error("Установщик вернул ошибку, кадр в dev-error.bin")
                end
            end
            if state=="sleep" then
                local s=screen(pc)
                if not pc.bios and s:find(text,1,true) and (not prompt or s:match("C:/>%s*$")) then return end
                now=now+delay+0.01
            elseif state~="budget" and state~="frame" then
                error(state.." "..tostring(delay).."\n"..screen(pc))
            end
        end
        if pc.frame then file.write_bytes("export:dev-error.bin",Bytearray(pc.frame)) end
        error("Нет ответа "..text..", режим "..tostring(pc.inputMode)..", окно "..(installer(pc) or "-").."\n"..screen(pc))
    end
    local function boot(floppy,want)
        pc=pool:acquire("dev")
        local config=assert(case.hardware.configure(box.parts))
        pc.hardware=config
        pc:startClock(function() return now end)
        local disk=floppy and assert(storage.mount(box,9,config.disk)) or nil
        pc.bus=bus.new(pc,config,assert(storage.mount(box,7,config.hdd)),disk)
        pc.bios={pool=pool,loader=lab.vm.loader,settings=floppy and 2 or 3}
        if not floppy then pc:keyboard(256) end
        expect(nil,want)
        pc:keyboard(0)
    end
    boot(true,"choose")
    expect(13,"format")
    expect("y","done")
    pool:clear()
    assert(case.exchange(box,pid,9,nil))
    boot(false,"C:/>")
    for index,name in ipairs({"tools","source"}) do
        local id="peka_media:disk_"..name
        assert(item.icon(item.index(id))=="items:d2dev_"..name)
        assert(api.image(id)=="peka_media:disks/"..name..".img")
        local choice=assert(case.choice(bag,6+index))
        assert(choice.part==id and case.exchange(box,pid,9,choice,pc))
        local disk=pc.bus.drive.disk
        assert(disk.sectors==32768 and disk.store.readonly and not disk.store.base)
        assert(select(2,disk:transfer(0,1,string.rep("\0",512)))==-5)
        local function setup()
            expect("cls\r","C:/>",true)
            expect("a:/setup\r","Y / Esc")
            expect("y","Установка завершена",true)
        end
        setup()
        if index==1 then
            expect("echo example-42 > ex/hello.c\r","C:/>",true)
            expect("a:/setup\r","Установлена последняя версия",true)
            expect("ren apps/dev temp/dev\r","C:/>",true)
            setup()
            expect("type ex/hello.c\r","example-42",true)
        else
            expect("echo project-12 > src/note.txt\r","C:/>",true)
            expect("a:/setup\r","Сохраните свою папку",true)
            expect("type src/note.txt\r","project-12",true)
        end
        assert(case.exchange(box,pid,9,nil,pc))
    end
    expect("type src/os/version.h\r","D2_OS_NAME",true)
    expect("cc apps/dev/ex/hello.c -o hi.d2\r","C:/> cc apps/dev/ex/hello.c",true)
    expect("hi\r","Привет из PekOS!",true)
    expect("lua ex/sum.lua -o sum.d2\r","Циклов D2IR   1",true)
    expect("sum 40\r","1 + ... + 40 = 820",true)
    pool:clear()
    assert(pool.bytes==0)
    print("D2_OK","Диски DEV и SRC, установка с предметов, C, Lua и запуск с HDD без дискеты")
end
