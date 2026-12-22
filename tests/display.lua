-- Графическая проверка открывает отдельный одноразовый мир
local function main()
    if os.getenv("D2_LARGE_JIT")=="yes" then
        assert(loadstring(file.read("script:jit_profile.lua"),"@tests/jit_profile.lua"))()
    end
    app.config_packs({"base","peka"})
    app.set_setting("chunks.load-distance",3)
    if os.getenv("D2_NO_VSYNC")=="yes" then
        app.set_setting("display.framerate",0)
        assert(app.get_setting("display.framerate")==0,"Не удалось снять лимит частоты окна")
    end
    app.new_world("D2Demo","217","base:flat_grass")
    assert(world.is_open())
    local pc=block.index("peka:computer")
    assert(pc>0)
    local pid=hud.get_player()
    local x,y,z=player.get_pos(pid)
    x,y,z=math.floor(x),math.floor(y),math.floor(z)+2
    app.sleep_until(function() return block.get(x,y,z)~=-1 end)
    block.set(x,y,z,pc,0)
    assert(block.get(x,y,z)==pc)
    app.tick()
    local terminal=require("peka:terminal")
    local profile
    local limit,shown=tonumber(os.getenv("D2_PLAY_FRAMES")),0
    if os.getenv("D2_QUAKE")=="play" then
        if os.getenv("D2_SOFT")=="yes" then
            local case=require("peka:chassis")
            assert(terminal.exchange(assert(case.get(x,y,z)),pid,5))
        end
        local menu=os.getenv("D2_MENU")=="yes"
        if limit then
            -- Проверяем сам бюджет, чтобы тест не зависел от скорости машины
            local active=require("peka:chassis").hardware.activeSeconds
            local update=terminal.update
            function terminal.update(mask,seconds)
                assert(seconds==active,"Прямая программа получила бюджет простоя")
                return update(mask,seconds)
            end
        end
        local intro,warm,start=0,0,nil
        local function presented(machine)
            if not machine.serial:find("[D2 map ",1,true) then return end
            if menu and not machine.serial:find("[D2 map maps/start.bsp]",1,true) then
                intro=intro+1
                -- Esc, Enter, Enter. Между нажатиями терминал отпускает клавишу
                if intro==5 then machine:keyboard(1024) end
                if intro==8 or intro==11 then machine:keyboard(512) end
                assert(intro<90,"Не удалось начать новую игру")
                return
            end
            if menu and warm<6 then warm=warm+1 return end
            shown=shown+1
            start=start or time.precise_time()
            if shown==limit then
                local elapsed=time.precise_time()-start
                local accelerated=machine.rasterScratch and machine.rasterScratch.project~=nil or false
                assert(accelerated==(os.getenv("D2_SOFT")~="yes"))
                local fps=shown>1 and string.format("%.2f FPS",(shown-1)/elapsed) or ""
                print("D2_OK","Прямой запуск Quake",accelerated and "D2 Graphics" or "Peka M1",
                    menu and "start" or "демо","кадров",shown,fps)
            end
        end
        terminal.configure({direct=true,showFps=true,keyboard=true,presented=limit and presented,
            pressed=limit and function() return false end,
            sound=os.getenv("D2_SOUND")=="yes",resource=Bytearray_as_string(file.read_bytes("user:resource0.bin")),
            tip="Клик   захват мыши      Esc   меню      Shift + Esc   выход"})
    elseif os.getenv("D2_RESOURCE")=="yes" then
        local controller=assert(loadstring(file.read("script:doom/display.lua"),"@tests/doom/display.lua"))()
        profile=controller(terminal,os.getenv("D2_PLAY")=="yes",app)
    else
        terminal.configure({direct=os.getenv("D2_PLAY")~="yes" or os.getenv("D2_DIRECT")=="yes"})
    end
    inventory.set(player.get_inventory(pid),6,item.index("peka:d2_pt80"),1)
    player.set_selected_slot(pid,6)
    local function interact(dx)
        assert(events.emit("peka:computer.interact",x+(dx or 0),y,z,pid),"Обработчик блока не ответил")
    end
    interact()
    if os.getenv("D2_PLAY")=="yes" then
        app.tick()
        app.sleep_until(function() return shown==limit or not hud.is_inventory_open() or terminal.exit or terminal.failure end)
        assert(not terminal.failure,terminal.failure)
        assert(not limit or shown>=limit,"Не дождались кадров Quake, показано "..shown.."   "..tostring(terminal.exit))
        if hud.is_inventory_open() then hud.close_inventory() end
        app.close_world(false)
        return
    end
    if profile then
        profile(function()
            hud.close_inventory()
            app.tick()
            assert(not hud.is_inventory_open(),"Предыдущий экран не закрылся")
            terminal.remove(x,y,z)
            assert(terminal.state()==0)
            app.tick()
            interact()
        end)
        hud.close_inventory()
        app.tick()
        app.close_world(false)
        return
    end
    for i=1,240 do
        app.tick()
        if terminal.state()>=3 then break end
    end
    local frames=terminal.state()
    print("D2_OK","Блок",pc,"кадров",frames)
    assert(frames>=3,"Экран не получил кадры")
    assert(hud.is_inventory_open(),"Оверлей должен принимать ввод")
    app.tick()
    local screen=gui.screenshot()
    file.write_bytes("export:display.png",screen:encode("png"))
    hud.close("peka:display")
    app.tick()
    assert(terminal.state()==0)
    block.set(x+1,y,z,pc,0)
    assert(block.get(x+1,y,z)==pc)
    interact(1)
    assert(terminal.state()==0,"У другого блока остался чужой экран")

    for i=1,240 do
        app.tick()
        if terminal.state()>=1 then break end
    end
    assert(terminal.state()>0,"Второй компьютер не включился")
    hud.close("peka:display")
    app.tick()
    interact()
    assert(terminal.state()>=frames,"Первый ПК потерял состояние при закрытии")
    print("D2_OK","Два блока в мире","сохранено кадров первого ПК",terminal.state())
    hud.close("peka:display")
    app.tick()
    events.emit("peka:computer.broken",x,y,z,pid)
    block.set(x,y,z,0,0)
    block.set(x,y,z,pc,0)
    interact()
    assert(terminal.state()==0,"Установка нового блока унаследовала прежнее состояние")
    hud.close_inventory()
    app.tick()
    assert(not hud.is_inventory_open())
    app.close_world(false)
end
local ok, failure=xpcall(main,debug.traceback)
if ok then print("D2_DONE") else print("D2_FAIL",failure) end
