-- Клавиши подаются между отрисовками HUD. Игровое время остаётся настоящим
return function(terminal,opts,app,readState)
    local key,pc
    function opts.pressed(code) return code==key end
    function opts.presented(machine) pc=machine end
    local function press(name,condition)
        key=name and "key:"..name
        local first=pc and pc.frames or 0
        local deadline=time.precise_time()+15
        repeat
            app.tick()
            assert(time.precise_time()<deadline,"Нет кадров при проверке ввода")
            assert(not terminal.failure,terminal.failure)
            assert(not terminal.exit and hud.is_inventory_open(),"Экран закрылся во время ввода")
            if pc and pc.frames>first then
                local player=readState(pc.serial)
                if condition(player) then return player end
                assert(pc.frames-first<160,"Нет реакции на "..tostring(name))
            end
        until false
    end
    return function()
        local start=press(nil,function(p) return pc.frames>=65 and p.tic>=10 end)
        local move=press("w",function(p) return p.y~=start.y and p.tic>=start.tic+8 end)
        local turn=press("right",function(p) return p.angle~=move.angle and p.tic>=move.tic+7 end)
        local panel=gui.get_env("peka:display").document
        assert(pc.inputMode==5 and not panel.capture.visible)
        test.click(panel.glass)
        assert(panel.capture.visible,"Первый клик не захватил мышь")
        -- После смены режима курсора GLFW берёт первый отсчёт за начало движения
        test.click(panel.glass,{button="right"})
        local ready=press(nil,function(p) return p.tic>=turn.tic+4 end)
        assert(ready.ammo==start.ammo,"Захват мыши вызвал выстрел")
        local corner=panel.glass.wpos
        test.click({exists=true,wpos={corner[1]+342,corner[2]+199},size={2,2}})
        local shot=press(nil,function(p) return p.ammo<start.ammo end)
        assert(shot.angle~=ready.angle,"Смещение мыши не повернуло игрока")
        if opts.sound then
            local s=assert(pc.sound,"Нет звукового устройства")
            assert(s.played>0 and s.lastSlot==1,"Нет звука пистолета")
            assert(s:request(pc.cpu,13,s.last)==1,"Нет активного голоса")
            print("D2_OK","Звук пистолета, байт",s.bytes,"голосов запущено",s.played)
        end
        local released=press(nil,function(p) return p.buttons==0 end)
        assert(released.forward==0 and released.ammo==shot.ammo)
        test.press(jit.os=="OSX" and "right-alt" or "right-ctrl")
        assert(not panel.capture.visible,"Курсор остался захвачен")
        test.press("escape")
        press(nil,function(p) return p.menu==1 end)
        test.press("escape")
        press(nil,function(p) return p.menu==0 end)
        print("D2_OK","Захват, поворот мышью, выстрел, освобождение курсора и меню по Esc")
        file.write_bytes("export:display.png",gui.screenshot():encode("png"))
        if opts.fm then
            local song=assert(pc.sound.song,"Гость не запустил музыку уровня")
            assert(song.slot==tonumber(os.getenv("D2_TEST_LEVEL")),"Номер музыки E1M1 не совпал с IWAD")
            assert(song.loop and song.fm and audio.is_playing(song.id))
            local pos=audio.get_time(song.id)
            assert(pos>0 and audio.get_volume(song.id)>0)
            local paused=press("p",function(p) return p.pause==1 end)
            local at=audio.get_time(song.id)
            assert(song.paused and audio.is_paused(song.id))
            press(nil,function(p) return p.tic>=paused.tic+5 end)
            assert(math.abs(audio.get_time(song.id)-at)<0.002,"Музыка на паузе не остановилась")
            local resumed=press("p",function(p) return p.pause==0 end)
            press(nil,function(p) return p.tic>=resumed.tic+5 end)
            assert(not song.paused and audio.is_playing(song.id) and audio.get_time(song.id)>at)
            print("D2_OK","Дорожка",song.slot,"секунд",song.fm.length/song.fm.rate,"пауза и продолжение проверены")
        end
        print("D2_OK","Ввод в окне, E1M1","тик",released.tic,"патронов",released.ammo)
    end
end
