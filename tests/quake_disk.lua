-- Отдельный короткий путь через установщик, HDD и монитор
return function(pc,command,input,wait,shoot,test,click,panel,profile)
    command("cd C:/apps/quake","C:/apps/quake>")
    local desk=os.getenv("D2_QUAKE")=="desk"
    local menu=os.getenv("D2_MENU")=="yes"
    local session=os.getenv("D2_SESSION")=="yes"
    local shell=pc.system.bytes
    if desk then
        input("desk")
        wait("Файлы PekOS",function() return pc.inputMode==11 and pc.width==640 end)
        if not menu then
            click(609,385)
            wait("Часы",function() return pc.system.slots[4] and pc.system.slots[4].rights==0 end)
            click(45,175,2)
            wait("Терминал",function()
                return pc.frame:sub((98*640+311)*4+1,(98*640+311)*4+3)==string.char(23,43,48)
            end)
        end
    end
    local base=pc.system.bytes
    local start=time.precise_time()
    local level=menu and "start" or "e1m1"
    if menu then
        click(48,34,2)
        wait("Окно текущей папки",function()
            return pc.frame:sub((70*640+311)*4+1,(70*640+311)*4+3)==string.char(245,176,117)
        end)
        click(252,145,2)
        wait("Демонстрация Quake",function() return pc.width==320 and pc.serial:find("[D2 map ",1,true) end,20)
        local at=pc.frames
        wait("Первый кадр демо",function() return pc.frames>=at+5 end,12)
        test.click(panel.glass)
        local opened=pc.serial:match(".*%[D2 menu (%d)%]")
        for _,k in ipairs(opened=="1" and {"enter","enter"} or {"escape","enter","enter"}) do
            local at=pc.frames
            test.press(k)
            wait(k,function()
                assert(pc.inputMode~=11,pc.serial)
                return pc.frames>=at+3
            end,15)
        end
    else input("quake -d2status +map e1m1"..(session and ' +bind 7 "changelevel e1m2"' or "")) end
    wait("Quake "..level,function()
        assert(not menu or pc.inputMode~=11,pc.serial)
        return pc.width==320 and pc.serial:find("[D2 map maps/"..level..".bsp]",1,true)
    end,40)
    local startup=time.precise_time()-start
    assert(pc.system.bytes==base+12*1024*1024 and pc.bytesRead==0 and pc.inputMode==5)
    local function frames(n)
        local at=pc.frames+n
        wait("Кадры Quake",function()
            assert(pc.inputMode==5,pc.serial)
            return pc.frames>=at
        end,12+n*.35)
    end
    frames(6)
    assert(pc.sound and pc.sound.pcm and pc.sound.pcm.sent>0)
    local card=os.getenv("D2_RASTER")=="yes"
    assert((pc.hardware.raster or false)==card)
    if card then assert(pc.rasterScratch and pc.rasterScratch.project,"Не работает проекция на D2 Graphics") end
    local first=pc.frames
    local count=tonumber(os.getenv("D2_HDD_FRAMES")) or 10
    local motion=os.getenv("D2_HDD_MOTION")=="yes"
    local pointer=require("peka:machine/pointer")
    local intervals={}
    local turns,firstTurn=0,nil
    local present=profile.presented
    local function move(i)
        local k=(i-1)%80
        local key=k<23 and "key:w" or k<40 and "key:d" or k<60 and "key:s" or "key:a"
        profile.pressed=function(code) return code==key end
        pointer.push(pc,k<40 and 16 or -12,i%16<8 and 5 or -5,i%6<3 and 1 or 0,0)
    end
    if motion then
        pc.serial=""
        move(1)
    end
    start=time.precise_time()
    local last=start
    profile.presented=function(machine)
        present(machine)
        local now=time.precise_time()
        if #intervals>=count then return end
        intervals[#intervals+1]=(now-last)*1000
        last=now
        if motion and not menu then
            if pc.serial:find("[D2 turn ",1,true) then
                turns=turns+1
                firstTurn=firstTurn or (now-start)*1000
                pc.serial=""
            end
        end
        if motion and #intervals<count then move(#intervals+1) end
    end
    frames(count)
    profile.presented,profile.pressed=present,nil
    if motion then
        pointer.release(pc)
        if not menu and count>3 then
            assert(firstTurn,"Нет поворота камеры")
            print("D2_OK","От первого движения мыши до кадра Canvas с поворотом",
                string.format("%.2f мс, угол изменился в %d из %d кадров",firstTurn,turns,count))
        end
    end
    local elapsed=last-start
    assert(#intervals==count and pc.frames>=first+count)
    table.sort(intervals)
    print("D2_OK","Quake "..level.." с HDD, D2-100, 16 МиБ, стерео",card and "D2 Graphics" or "M1",
        motion and "движение" or "стартовая точка",
        string.format("старт %.2f с, %.2f FPS за %d кадров",startup,count/elapsed,count))
    print("D2_OK","Между кадрами Canvas, мс",string.format("p50 %.2f, p95 %.2f, макс %.2f",
        intervals[math.ceil(count*.5)],intervals[math.ceil(count*.95)],intervals[count]))
    shoot(menu and "quake-start" or desk and "quake-desk" or "quake-hdd")
    if session then
        local function press(key,pattern)
            pc.serial=""
            local started=time.precise_time()
            test.press(key)
            wait(key,function()
                assert(pc.inputMode==5,pc.serial)
                return pc.serial:find(pattern)
            end,16)
            local value=pc.serial:match(pattern)
            print("D2_OK","Quake "..key,value,string.format("%.2f с",time.precise_time()-started))
            return value
        end
        test.press("w")
        frames(3)
        local saved=press("f6","%[D2 saved (e1m1 [^%]]+)%]")
        frames(2)
        press("7","%[D2 map (maps/e1m2%.bsp)%]")
        frames(3)
        local loaded=press("f9","%[D2 loaded (e1m1 [^%]]+)%]")
        assert(saved==loaded,"Время и координаты игрока изменились при загрузке "..saved.." / "..loaded)
        wait("Возврат на E1M1",function() return pc.serial:find("[D2 map maps/e1m1.bsp]",1,true) end,20)
        frames(3)
    end
    if desk then
        if not panel.capture.visible then test.click(panel.glass) end
        assert(panel.capture.visible,"Нет захвата мыши в игре")
        test.press(jit.os=="OSX" and "right-alt" or "right-ctrl")
        assert(not panel.capture.visible,"Мышь осталась в игре")
    end
    if menu then pc.serial="" end
    test.press("f10")
    wait("Подтверждение выхода",function() return pc.serial:find("[D2 menu 1]",1,true) end,6)
    test.press("y")
    wait("Возврат в оболочку",function() return pc.textMode and pc.width==640 end,10)
    assert(pc.system.bytes==base and not pc.sound.pcm)
    if desk then
        assert(pc.inputMode==11 and (menu or pc.system.slots[4]) and pc.system.slots[3].rights==15)
        shoot("quake-return")
        click(35,384)
        click(82,311)
        wait("Выход из PekOS",function() return pc.inputMode==1 and pc.system.bytes==shell end)
        assert(not pc.system.slots[4] and not pc.system.slots[3])
        print("D2_OK",menu and "PekOS, Файлы, новая игра и выход" or "PekOS, часы, Quake, возврат к окнам и выход в консоль")
    end
    command("dir id1","pak0.pak")
    print("D2_OK","Выход из Quake, освобождение памяти и стереопотока")
end
