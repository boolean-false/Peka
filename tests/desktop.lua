-- Настоящие меню, привод, текстовое поле движка и сохранение мира
return function(box,pid,shoot,app,test,frames)
    local screen=require("peka:machine/console")
    local installer=assert(loadstring(file.read("script:installer.lua"),"@tests/installer.lua"))()
    local game=os.getenv("D2_GAME_CHECK")=="yes"
    local quake=os.getenv("D2_QUAKE")=="hdd" or os.getenv("D2_QUAKE")=="desk"
    local monitors=os.getenv("D2_MONITORS")=="yes"
    local pc,terminal,case,panel
    local profile={presented=function(machine) pc=machine end}
    local x,y,z=box.x,box.y,box.z
    local function env(name) return gui.get_env("peka:"..name) end
    local function wait(name,fn,seconds)
        local endAt=time.precise_time()+(seconds or 4)
        app.sleep_until(function()
            assert(not terminal.failure,terminal.failure)
            if time.precise_time()>=endAt then
                local frame,state=terminal.state()
                local view=env("display").document
                error(name.."   "..frame.." "..tostring(state).." "..tostring(view.output.text)
                    .."   окно "..tostring(hud.is_inventory_open())..", питание "..tostring(terminal.powered(box))
                    ..", экран "..tostring(view.lamp.visible).."\n"..screen(pc).."\n"..(pc and pc.serial or ""))
            end
            return pc and fn(pc)
        end)
    end
    local function text(s)
        wait(s,function(machine) return screen(machine):find(s,1,true)~=nil end,game and 12 or nil)
    end
    local function start()
        pc=nil
        if hud.is_paused() then hud.resume() end
        player.set_selected_slot(pid,7)
        terminal=require("peka:terminal")
        case=require("peka:chassis")
        terminal.configure(profile)
        assert(case.valid(box) and terminal.plan(box),"Нет готового ПК")
        if monitors then
            player.set_selected_slot(pid,6)
            assert(events.emit(block.name(box.id)..".interact",x,y,z,pid))
        else
            assert(events.emit("peka:desktop.interact",x+1,y,z,pid),"DM 140 не открылся")
        end
        assert(hud.is_inventory_open() and env("display").document.lamp.visible,"Не открылся монитор")
        wait("Загрузка",function(machine) return machine.bios or machine.frame end)
        panel=env("display").document
    end
    local function click(x,y,n)
        local pos,size=panel.glass.wpos,panel.glass.size
        local point={exists=true,wpos={pos[1]+(x+.5)*size[1]/pc.width-1,pos[2]+(y+.5)*size[2]/pc.height-1},size={2,2}}
        for _=1,n or 1 do test.click(point) end
    end
    local function input(s)
        frames(2)
        assert(panel.typing.focused,"Нет фокуса клавиатуры")
        test.fill(panel.typing,s)
    end
    local function command(s,want,seconds)
        local before=pc.frames
        input(s)
        wait(s,function(machine)
            return machine.frames>before and screen(machine):find(want,1,true)~=nil
        end,seconds)
    end
    local function floppy()
        test.press("enter")
        wait("Установка PekOS",function(m) return installer(m)=="choose" end)
        if monitors then
            test.press("escape")
            text("A:/>")
            assert(not inventory.get_data(box.inv,6,"peka:medium"),"Изменён заводской диск")
        end
    end
    local function reopen()
        hud.close_inventory()
        frames(2)
        app.close_world(true)
        app.open_world("PekaTest")
        app.sleep_until(function() return block.get(x,y,z)~=-1 end)
        frames(8)
        pid=hud.get_player()
        case=require("peka:chassis")
        box=assert(case.get(x,y,z))
        -- Первый клик после открытия мира должен работать и без on_block_present
        if not monitors and not game and os.getenv("D2_DESK")~="yes" then
            require("peka:monitors").reset()
        end
        start()
        if monitors then floppy()
        else
            assert(pc.restored,pc.wakeError or "Не восстановилось состояние ПК")
            if os.getenv("D2_DESK")=="yes" then
                wait("Возврат к окнам",function(p) return p.inputMode==11 and p.width==640 end)
            elseif game then text("C:/>")
            else text("Черновик только в памяти") end
        end
        return pc,panel
    end
    local function swap(name,shot)
        test.click(panel.cabinet)
        frames(2)
        local form=env("case")
        if name then
            for _,choice in ipairs(case.available(pid,9)) do
                if choice.part==name then
                    form.quick_install(player.get_inventory(pid),choice.slot)
                    break
                end
            end
            assert(case.get(x,y,z).parts[9]==name,"Не вставлен диск "..name.."   "..form.document.state.text)
            assert(form.document.icon9.src==item.icon(inventory.get(box.inv,8)),"Неверная иконка диска")
        else form.take_out(9) end
        if shot then shoot(shot) end
        form.power_on()
        frames(2)
    end
    local function desk()
        -- После установки это уже другой запуск ПК и новое окно монитора
        wait("Загрузка с HDD",function(machine) return machine.bios or machine.frame end)
        panel=env("display").document
        assert(loadstring(file.read("script:desk_display.lua"),"@tests/desk_display.lua"))()(
            pc,panel,input,wait,shoot,frames,test,screen,click,reopen,box,swap)
        hud.close_inventory()
    end
    start()
    if os.getenv("D2_DESK")=="yes" and os.getenv("D2_BOOT_HDD")=="yes" then
        test.press("enter")
        return desk()
    end
    floppy()
    if monitors then
        command("time","UTC")
        return assert(loadstring(file.read("script:monitors.lua"),"@tests/monitors.lua"))()
            .check(box,pid,pc,input,wait,shoot,frames,test,reopen,floppy)
    end
    if not game then shoot("os-setup") end
    test.press("enter")
    wait("Подтверждение",function(m) return installer(m)=="format" end)
    input("y")
    wait("Окончание установки",function(machine)
        local state=screen(machine)
        return installer(machine)=="done" or state:find("C:/>",1,true)
    end)
    assert(installer(pc)=="done")
    assert(inventory.get_data(box.inv,6,"peka:medium"))
    local previous=pc
    click(438,319)
    wait("Перезагрузка установщика",function(machine) return machine~=previous and machine.bios and machine.bus end,12)
    panel=env("display").document
    test.click(panel.cabinet)
    frames(2)
    local ui=env("case")
    test.click(ui.document.part9,{button="right"})
    assert(not case.get(x,y,z).parts[9],"Установочная дискета осталась в приводе")
    ui.power_off()
    wait("Штатное выключение после установки",function() return not terminal.powered(box) end)
    pc=nil
    if os.getenv("D2_DESK")~="yes" then
        profile.pressed=function(name) return name=="key:left-shift" end
    end
    ui.power_on()
    assert(not pc and ui.document.start.text=="К экрану")
    ui.power_on()
    if os.getenv("D2_DESK")=="yes" then return desk() end
    text("C:/>")
    profile.pressed=nil
    assert(pc.bus.source.kind==5)
    print("D2_OK","Установка PekOS на заводской HDD и запуск без дискеты")
    command("dev",os.getenv("D2_RASTER")=="no" and os.getenv("D2_QUAKE") and "M1" or "D2 Graphics")
    local check
    if game then
        if os.getenv("D2_MEDIA_PACK")=="yes" then
            swap("peka_media:disk_doom","media-disks")
            local first=pc.bus.drive.disk
            assert(pc.bus.drive.caps==5 and first.sectors==32768)
            command("dir A:/","doom.pek")
            command("A:/setup","Установить на C:")
            command("y","Установка завершена",25)
            command("cls","C:/>")
            -- Второй диск вставляем прямо из руки по ПКМ, без открытия корпуса
            hud.close_inventory()
            frames(2)
            player.set_selected_slot(pid,8)
            assert(events.emit("peka:computer.interact",x,y,z,pid))
            assert(not hud.is_inventory_open() and case.get(x,y,z).parts[9]=="peka_media:disk_quake")
            assert(not first.store and pc.bus.drive.caps==5 and pc.bus.drive.value==65536)
            reopen()
            assert(box.parts[9]=="peka_media:disk_quake" and pc.bus.drive.value==65536)
            local second=pc.bus.drive.disk
            command("dir A:/","quake.pek")
            command("install A:","Установить на C:")
            command("y","Установка завершена",60)
            swap(false)
            assert(not second.store and pc.bus.drive.value==0)
            command("cls","C:/>")
            command("dir apps/quake","quake.d2")
            command("dir apps/doom","doom.d2")
            text("doom1.wad")
            command("dir apps/quake/id1","pak0.pak")
            shoot("media-installed")
            print("D2_OK","Обе игры на одном HDD, замена из руки, повторный вход с диском Quake и извлечение")
            if os.getenv("D2_MEDIA_LAUNCH")=="yes" then
                assert(loadstring(file.read("script:doom/disk.lua"),"@tests/doom/disk.lua"))()(
                    false,pc,command,input,wait,shoot,test,profile)
                command("cd /","C:/>")
                assert(loadstring(file.read("script:quake_disk.lua"),"@tests/quake_disk.lua"))()(
                    pc,command,input,wait,shoot,test,click,panel,profile)
            end
            hud.close_inventory()
            return
        end
        swap(quake and "d2_data32" or "d2_data")
        assert(pc.bus.drive.value==(quake and 65536 or 32768))
        command("install A:","Установить на C:")
        command("y","Установка завершена",quake and 60 or 25)
        swap(false)
        assert(pc.bus.drive.value==0)
        if quake then
            assert(loadstring(file.read("script:quake_disk.lua"),"@tests/quake_disk.lua"))()(
                pc,command,input,wait,shoot,test,click,panel,profile)
            hud.close_inventory()
            return
        end
        check=assert(loadstring(file.read("script:doom/disk.lua"),"@tests/doom/disk.lua"))()
        check(false,pc,command,input,wait,shoot,test)
    else
        swap("d2_data")
        command("install A:","Установка завершена")
        swap(false)
        command("hello мир","Привет, мир!")
        command("edit note.txt","Pek Edit")
        input("Проверка записи на HDD")
        text("Проверка записи на HDD")
        test.press("f2")
        text("Записано")
        shoot("os-editor")
        -- Это сохранение идёт при открытом окне. Следующую строку должен подхватить
        -- сам выход из мира, без ручного сохранения после ввода
        local now=time.precise_time()
        app.save_world()
        local snapshot=pack.data_file("peka","hibernate/pc_"..x.."_"..y.."_"..z..".d2h")
        local size=file.length(require("peka:publication").active(snapshot))
        assert(size>0 and size<pc.system.bytes,"Нет разреженного снимка ПК")
        print("D2_OK","Снимок памяти и устройств",size,"байт, сохранение мира",
            math.floor(1000*(time.precise_time()-now)+0.5),"мс")
        input("Черновик только в памяти")
        text("Черновик только в памяти")
    end
    reopen()
    if game then
        check(true,pc,command,input,wait,shoot,test)
        hud.close_inventory()
        return
    end
    assert(pc.textMode and pc.bus.source.kind==5)
    shoot("os-resume")
    test.press("escape")
    text("Закрыть без сохранения")
    input("y")
    text("C:/>")
    assert(hud.is_inventory_open(),"Esc закрыл окно компьютера")
    command("dir","games")
    command("type note.txt","Проверка записи на HDD")
    assert(not screen(pc):find("Черновик только в памяти",1,true),"Черновик сам записался на HDD")
    print("D2_OK","После гибернации остался несохранённый черновик, на HDD осталась исходная версия")
    command("hello мир","Привет, мир!")
    shoot("os-shell")
    hud.close_inventory()
    world.set_day_time(.52)
    player.set_flight(pid,true)
    player.set_selected_slot(pid,8)
    player.set_pos(pid,x+2.13,y+.48,z+2.61)
    player.set_rot(pid,31,-25)
    frames(8)
    local group=require("peka:monitors").at(x+1,y,z)
    assert(group.desktop and group.source.key==box.key and group.texture==pc.displays[0].name)
    local previousCamera=player.get_camera(pid)
    assert(events.emit("peka:keyboard.interact",x+1,y,z+1,pid))
    frames(3)
    assert(panel.world.visible and not panel.bezel.visible and pc.focusOutput==0)
    assert(panel.bar.visible and panel.leave.visible)
    local view=require("peka:view")
    local camera=cameras.get(player.get_camera(pid))
    assert(camera:get_name()=="peka:keyboard" and view.zoom()>1)
    assert(pc.speakers and #pc.speakers==1 and pc.speakers[1].x==x+1)
    shoot("dm140-aim")
    assert(view.zoom(),"Во время настройки камера закрылась")
    local front=camera:get_front()
    view.adjust(64,-24,1)
    local moved=camera:get_front()
    assert(moved[1]>front[1] and moved[2]>front[2] and camera:get_zoom()<.6)
    view.adjust(-64,24,0)
    test.press("enter")
    local controls=require("peka:controls")
    assert(not controls.adjusting())
    test.press(controls.key:sub(5))
    assert(controls.adjusting() and view.zoom()>2)
    test.click(panel.world)
    assert(not controls.adjusting())
    command("time","UTC")
    shoot("dm140")
    print("D2_OK","Клавиатура работает через настольный DM 140 в угловой расстановке")
    input("video")
    wait("Изображение на DM 140",function() return pc.width==640 and pc.height==480 and pc.inputMode==3 end)
    frames(3)
    shoot("dm140-video")
    -- Автонаведение и луч на увеличенном виде должны попадать в центр стекла
    local updates=pc.displays[0].updates
    test.click(panel.world)
    wait("Клик по стеклу DM 140",function() return pc.displays[0].updates>updates end)
    local cursor=pc.card[0].cursor
    -- video.c задаёт активную точку перекрестия в (8, 8)
    local cx,cy=cursor.x+8,cursor.y+8
    assert(math.abs(cx-320)<=2 and math.abs(cy-240)<=2,"Координаты мыши на DM 140   "..cx.." / "..cy)
    print("D2_OK","Центр стекла DM 140 при взгляде сбоку",cx,cy)
    test.press("escape")
    wait("Возврат с DM 140",function() return pc.textMode end)
    test.click(panel.leave)
    frames(2)
    assert(not hud.is_inventory_open() and pc.queued and case.valid(box))
    assert(player.get_camera(pid)==previousCamera and not view.zoom())
    assert(pc.sound.gain>0 and not pc.sound.suspended,"Встроенные динамики DM 140 замолчали в фоне")
    block.destruct(x+1,y,z,pid)
    wait("Отключение динамиков DM 140",function() return not pc.speakers and pc.sound.suspended end)
    print("D2_OK","Динамики DM 140 работают в фоне до отключения монитора")
    assert(block.get(x+1,y,z+1)==block.index("peka:keyboard"))
    print("D2_OK","Работают ввод UTF-8, редактор, F2, Esc и чтение файла после повторного входа в мир")
end
