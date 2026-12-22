-- Время ставим после обновления Canvas. Образ, окно и мир общие для серии
return function(terminal,play,app)
    local begin=time.precise_time()
    local demo=os.getenv("D2_DEMO")
    local realtime=os.getenv("D2_REALTIME")=="yes"
    local order=os.getenv("D2_AUDIO_ORDER") or ""
    local opts={
        direct=true,showFps=true,
        resource=Bytearray_as_string(file.read_bytes("user:resource0.bin")),
        tip="Клик по экрану   захват мыши      Esc   меню      Shift + Esc   выход",
        sound=os.getenv("D2_SOUND")=="yes",keyboard=true,credit=12000000,seconds=0.019
    }
    opts.fm=os.getenv("D2_FM")=="yes"
    if demo and demo~="" then
        opts.keyboard=false
        local mode=realtime and "Игровой таймер 35 Гц" or "Замер без ограничения в 35 Гц"
        opts.tip="Doom    /    "..demo.."    /    "..mode
        if not realtime and os.getenv("D2_NO_VSYNC")=="yes" then
            -- В тесте один вызов отрисовки доводит гостя до кадра. Оставляем защиту от зависания
            opts.credit,opts.seconds=300000000,math.huge
        end
    end
    terminal.configure(opts)
    if play then return end
    print("D2_ENV","VoxelCore",table.concat({app.get_version()},"."),jit.version,jit.arch)
    local function loadTest(name)
        return assert(loadstring(file.read("script:"..name..".lua"),"@tests/"..name..".lua"))()
    end
    if os.getenv("D2_KEYS")=="yes" then
        return loadTest("doom/keyboard")(terminal,opts,app,loadTest("doom/trace"))
    end
    if tonumber(os.getenv("D2_TEST_INTRO")) then
        return loadTest("doom/music")(terminal,opts,app)
    end
    local measure=loadTest("doom/meter")
    local function write(name,data)
        file.write_bytes("export:"..name,Bytearray(data))
    end
    local function series(mode,restart)
        local middle,pc
        local target=(tonumber(os.getenv("D2_WARMUP")) or 65)+math.ceil((tonumber(os.getenv("D2_SAMPLES")) or 350)/2)
        if mode then
            print("D2_SERIES",mode)
            opts.sound=mode~="off"
            opts.fm=mode=="full"
        end
        local meter=measure(time.precise_time,function(name,data)
            write(mode and mode.."-"..name or name,data)
        end,begin)
        opts.presented=function(machine)
            meter.frame(machine)
            pc=machine
            if mode and machine.frames==target then middle=machine.frame end
        end
        if restart then restart() end
        local limit=time.precise_time()+15
        while not meter.done() do
            local before=pc and pc.frames
            app.tick()
            assert(not terminal.failure,terminal.failure)
            assert(not terminal.exit,"Игра завершилась до конца замера")
            assert(hud.is_inventory_open(),"Экран закрыт до конца теста")
            if not pc then
                assert(time.precise_time()<limit,"Нет первого кадра, проверьте открытие экрана")
            elseif opts.seconds==math.huge and before then
                assert(pc.frames==before+1,"Нарушена выдача одного кадра за обновление")
            end
        end
        assert(not opts.sound or pc.sound,"Звуковая карта не подключена")
        if opts.fm then
            local song=assert(pc.sound.song,"Нет активной музыкальной дорожки")
            assert(song.fm and audio.is_playing(song.id),"Дорожка не играет")
        end
        meter.report()
        if mode then write(mode.."-middle.bin",assert(middle))
        else file.write_bytes("export:display.png",gui.screenshot():encode("png")) end
        if os.getenv("D2_FULL")=="yes" then
            local deadline=time.precise_time()+10
            app.sleep_until(function()
                assert(time.precise_time()<deadline,"Демо не завершилось после последнего кадра")
                return terminal.exit or terminal.failure
            end)
            assert(not terminal.failure,terminal.failure)
            meter.verifyEnd(terminal.exit)
        end
        opts.presented=nil
    end
    return function(restart)
        if order=="" then return series() end
        local nextRun
        for mode in order:gmatch("%a+") do
            begin=time.precise_time()
            series(mode,nextRun)
            nextRun=restart
        end
    end
end
