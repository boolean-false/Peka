-- Две короткие сессии из обычной оболочки. Проверяем состояние уровня через порт диагностики
local saved
return function(reload,pc,command,input,wait,shoot,test,profile)
    assert(not next(pc.resources) and pc.bus.drive.value==0)
    local base=pc.system.bytes
    command("cd C:/apps/doom","C:/apps/doom>")
    if reload then command("dir","doomsav0.dsg") end
    local function ammo()
        local value
        for n in pc.serial:gmatch("D2S 1 1 (%d+)\n") do value=tonumber(n) end
        return value
    end
    local function frame(n)
        local before=pc.frames
        wait("Кадры уровня",function() return pc.frames>=before+n and pc.width==320 end,15)
    end
    local function press(key)
        local before=pc.frames
        test.press(key)
        wait("Клавиша "..key,function()
            return pc.frames>=before+2 and #pc.keyboardState[0]==0
        end,8)
    end
    local t=time.precise_time()
    input("doom -d2status")
    wait("E1M1",function() return ammo() and pc.width==320 end,20)
    local startup=time.precise_time()-t
    assert(ammo()==50 and pc.system.bytes==base+12*1024*1024 and pc.bytesRead==0)
    assert(pc.sound and pc.sound.song and pc.sound.song.fm)
    if profile then
        frame(5)
        -- F приходит во второй группе клавиш
        profile.pressed=function(key) return key=="key:f" end
        wait("Выстрел по F",function() return ammo() and ammo()<50 and pc.sound.played>0 end)
        profile.pressed=nil
        print("D2_OK","Doom E1M1 с HDD, выстрел по F, осталось патронов",ammo())
    elseif not reload then
        local panel=gui.get_env("peka:display").document
        test.click(panel.vents)
        assert(panel.meter.visible)
        frame(45)
        local first=pc.frames
        t=time.precise_time()
        frame(35)
        local fps=(pc.frames-first)/(time.precise_time()-t)
        assert(audio.is_playing(pc.sound.song.id) and audio.get_time(pc.sound.song.id)>0)
        print("D2_OK","Диск C, E1M1, заводской ПК 16 МиБ, FM",
            string.format("старт %.2f с, %.1f FPS за %d кадров",startup,fps,pc.frames-first))
        shoot("os-game")
        assert(not panel.capture.visible and pc.inputMode==5)
        test.click(panel.glass)
        assert(panel.capture.visible,"Первый клик не захватил мышь")
        frame(3)
        assert(ammo()==50,"Захват курсора вызвал выстрел")
        test.click(panel.glass)
        wait("Выстрел",function() return ammo() and ammo()<50 and pc.sound.played>0 end)
        test.press(jit.os=="OSX" and "right-alt" or "right-ctrl")
        assert(not panel.capture.visible,"Не удалось вернуть курсор")
        frame(4)
        press("f2")
        press("enter")
        press("1")
        local disk=pc.bus.source.disk
        local revision=disk.generation
        press("enter")
        wait("Сохранение на HDD",function() return disk.generation>revision end,6)
        frame(4)
        saved=ammo()
        print("D2_OK","Сохранение через меню, осталось патронов",saved,"запущено звуков",pc.sound.played)
    else
        frame(5)
        press("f3")
        test.press("enter")
        wait("Загрузка сохранения",function() return ammo()==saved end,12)
        frame(5)
        assert(ammo()==saved and pc.sound.song and pc.sound.song.fm)
        print("D2_OK","Мир открыт заново. После F3 и Enter боезапас изменился с 50 до",saved)
    end
    if profile or reload then
        press("f10")
        test.press("y")
        wait("Возврат в оболочку",function() return pc.textMode and pc.width==640 end,10)
        assert(pc.system.bytes==base and not pc.sound.song)
        if profile then return end
        command("cls","C:/apps/doom>")
        command("dir","doomsav0.dsg")
        shoot("os-files")
    end
end
