-- Этот же стенд можно открыть вручную через task os -- --monitors
local M={}
local monitors=require("peka:monitors")

function M.setup(box,pid,frames)
    local x,y,z=box.x,box.y,box.z
    local cable=block.index("peka:d_link")
    local monitor=block.index("peka:monitor")
    -- Убираем пустой корпус из прохода
    block.set(x,y,z+2,0,0)
    for i=-5,5 do
        for j=-1,1 do block.set(x+i,y-1,z+j,block.index("base:planks"),0) end
    end
    for i=-1,1 do block.set(x+i,y-1,z+2,block.index("base:planks"),0) end
    for j=3,4 do block.set(x,y-1,z+j,block.get(x+1,y-1,z+j),0) end
    world.set_day_time(0.52)
    player.set_selected_slot(pid,9)
    for side=-1,1,2 do
        block.place(x+side,y,z,cable,0,pid)
        for i=2,5 do
            for j=0,2 do block.place(x+i*side,y+j,z,monitor,0,pid) end
        end
    end
    block.place(x,y+1,z,monitor,0,pid)
    block.place(x,y,z+1,block.index("peka:d_link"),0,pid)
    block.place(x,y,z+2,block.index("peka:keyboard"),0,pid)
    block.place(x+1,y,z+1,block.index("peka:speakers"),0,pid)
    frames(4)
    local right=assert(monitors.at(x+2,y,z),"Нет правого экрана")
    assert(right.w==4 and right.h==3 and right.source and right.source.key==box.key)
    monitors.switch(right)
    player.set_pos(pid,x+0.5,y-0.1,z+4.4)
    player.set_rot(pid,0,5)
end

function M.check(box,pid,pc,input,wait,shoot,frames,test,reopen,floppy)
    local x,y,z=box.x,box.y,box.z
    local function left() return assert(monitors.at(x-2,y,z)) end
    local function right() return assert(monitors.at(x+5,y+2,z)) end
    local function mirror() return assert(monitors.at(x,y+1,z)) end
    local function portable()
        player.set_selected_slot(pid,6)
        assert(events.emit(block.name(box.id)..".interact",x,y,z,pid))
        frames(3)
        return gui.get_env("peka:display").document
    end
    local function overview()
        hud.close_inventory()
        player.set_selected_slot(pid,9)
        player.set_flight(pid,true)
        player.set_pos(pid,x+0.5,y+1.4,z+4.95)
        player.set_rot(pid,0,-10)
        frames(5)
    end
    assert(#pc.monitors[0]==2 and #pc.monitors[1]==1 and right().output==1)
    assert(left().texture and left().texture==mirror().texture and not right().texture)
    assert(monitors.at(x-5,y+2,z).panel==left().panel)
    overview()
    assert(not events.emit("peka:monitor.interact",x-2,y,z,pid) and not hud.is_inventory_open())
    shoot("video-shell")
    local function mute()
        assert(events.emit("peka:speakers.interact",x+1,y,z+1,pid))
        frames(2)
    end
    local function plug()
        block.place(x,y,z+1,block.index("peka:d_link"),0,pid)
        wait("Подключение клавиатуры",function() return monitors.at(x,y,z+2).source end)
    end
    local rig=entities.get(player.get_entity(pid)).skeleton
    local previous=player.get_camera(pid)
    local function keyboard()
        assert(not monitors.target(x,y,z+2))
        local front=cameras.get("core:first-person"):get_front()
        assert(events.emit("peka:keyboard.interact",x,y,z+2,pid))
        frames(4)
        local panel=gui.get_env("peka:display").document
        assert(not panel.bezel.visible and panel.world.visible and pc.focusOutput==0)
        local controls=require("peka:controls")
        assert(controls.adjusting() and not rig:is_visible())
        local camera=cameras.get(player.get_camera(pid))
        for i=1,3 do assert(math.abs(camera:get_front()[i]-front[i])<.001,"Камера повернулась без соседнего монитора") end
        test.click(panel.world)
        assert(not controls.adjusting(),"ЛКМ не подтвердил вид")
        return panel
    end
    assert(pc.speakers and #pc.speakers==1 and block.get_variant(x+1,y,z+1)==1)
    mute()
    assert(pc.sound.gain==0 and block.get_variant(x+1,y,z+1)==2)
    player.set_pos(pid,x-.66,y+.98,z+3.55)
    player.set_rot(pid,-26,-21)
    frames(8)
    keyboard()
    local before=pc.frames
    input("time")
    wait("Клавиатура в мире",function() return pc.frames>before end)
    mute()
    assert(pc.sound.gain==1)
    frames(4)
    shoot("desktop")
    block.set(x,y,z+1,0,0)
    wait("Освобождение клавиатуры",function() return not hud.is_inventory_open() end)
    assert(rig:is_visible() and player.get_camera(pid)==previous)
    assert(pc.speakers and pc.queued and pc.clock)
    assert(block.get_variant(x+1,y,z+1)==1 and not monitors.at(x,y,z+2).source)
    assert(left().texture and not events.emit("peka:keyboard.interact",x,y,z+2,pid))
    plug()
    assert(block.get_variant(x+1,y,z+1)==1)
    print("D2_OK","Внешний ввод без рамки, отключение клавиатуры, кнопка колонок и запасная ветка D-Link")
    local screen=portable()
    assert(screen.bezel.visible and pc.focusOutput==0 and screen.screen.src==left().texture)
    hud.close_inventory()
    frames(4)
    assert(pc.queued and not pc.sound.suspended and pc.sound.gain>0)
    local ax,ay,az=player.get_pos(pid)
    player.set_pos(pid,x,y+1,z+29)
    wait("Дальний экран и тишина",function() return not pc.nearScreen and pc.sound.suspended end)
    local count=pc.displays[0].updates
    local beforeSteps=pc.cpu.steps
    wait("Фоновая программа вдали",function() return pc.cpu.steps>beforeSteps end)
    assert(pc.displays[0].updates==count)
    player.set_pos(pid,ax,ay,az)
    wait("Возврат к экрану и колонкам",function() return pc.nearScreen and not pc.sound.suspended end)
    screen=portable()
    input("video")
    wait("Два выхода",function()
        return pc.width==640 and pc.height==480 and pc:output(1) and right().texture
    end)
    assert(screen.glass.size[1]==533 and left().texture~=right().texture)
    assert(pc.displays[1].height==200 and pc.displays[1].width==320)
    local a,b=pc.displays[0],pc.displays[1]
    local first,second,framesAt=a.updates,b.updates,pc.frames
    frames(6)
    assert(pc.clock and a.updates==first and b.updates==second)
    shoot("video-display")
    overview()
    player.set_selected_slot(pid,7)
    test.press("f1")
    shoot("video-wall")
    test.press("f1")
    assert(a.updates==first and b.updates==second and framesAt==pc.frames)
    assert(not events.emit("peka:monitor.interact",x+2,y,z,pid) and not hud.is_inventory_open())
    player.set_pos(pid,x+4,y+.85,z+4)
    player.set_rot(pid,0,0)
    frames(8)
    local world=keyboard().world
    local beforeHit=b.updates
    local size=gui.get_viewport()
    test.click({exists=true,wpos={size[1]/2+48,size[2]/2-1},size={2,2}})
    wait("Клик по физической панели",function() return b.updates>beforeHit end)
    assert(pc.focusOutput==1 and a.updates==first and pc.card[1].cursor.x>160)
    assert(world.visible)
    hud.close_inventory()
    assert(not hud.is_inventory_open())
    print("D2_OK","Физическая мышь попадает в видеопамять выбранного экрана в мире")
    block.destruct(x+1,y,z,pid)
    wait("Отключение правой стены",function() return not hud.is_inventory_open() and not right().texture end)
    assert(not pc.displays[1])
    assert(left().texture==a.name and mirror().texture==a.name)
    block.place(x+1,y,z,block.index("peka:d_link"),0,pid)
    wait("Повторное подключение правой стены",function() return right().texture end)
    assert(pc.displays[1].updates==1)
    hud.close_inventory()
    player.set_selected_slot(pid,6)
    assert(events.emit(block.name(box.id)..".interact",x,y,z,pid))
    frames(3)
    screen=gui.get_env("peka:display").document
    assert(screen.screen.src==left().texture and screen.frame.src=="gui/pt80")
    -- У PT 80 своя рамка, но тот же кадр, что и у внешних копий
    block.destruct(x-1,y,z,pid)
    block.destruct(x,y+1,z,pid)
    wait("Переход на PT 80",function()
        return not pc.displays[0] and screen.screen.src=="peka_display_640"
    end)
    test.press("escape")
    wait("Возврат в оболочку",function() return pc.textMode and pc.height==400 end)
    assert(not pc:output(1) and not right().texture)
    block.place(x-1,y,z,block.index("peka:d_link"),0,pid)
    wait("Общий кадр после подключения левой стены",function()
        return left().texture and left().texture==screen.screen.src
    end)
    test.click(screen.power)
    wait("Питание PT 80",function() return not screen.lamp.visible end)
    assert(not left().texture and not pc.displays[0] and block.get_variant(x+1,y,z+1)==0)
    mute()
    pc=reopen()
    monitors=require("peka:monitors")
    assert(pc.bus.source.kind==6 and right().output==1 and left().output==0)
    assert(#pc.monitors[0]==1 and #pc.monitors[1]==1 and not right().texture and left().texture)
    assert(pc.displays[0].name==left().texture and not pc.displays[1])
    assert(pc.sound.gain==0 and block.get_variant(x+1,y,z+1)==2)
    test.click(gui.get_env("peka:display").document.cabinet)
    frames(2)
    local case=gui.get_env("peka:case")
    case.take_out(5)
    assert(pc.hardware.outputs==0 and not pc.frame and not left().texture and not right().texture)
    assert(not pc.displays[0] and pc.sound and pc.nic and pc.queued)
    case.power_off()
    wait("Выключение через инвентарь",function() return not require("peka:terminal").powered(box) end)
    case.power_on()
    assert(case.document.start.text=="К экрану" and hud.is_inventory_open())
    case.power_on()
    wait("Переход на M1",function(other)
        if other.hardware.outputs==1 and other.bios then pc=other return true end
    end)
    hud.close_inventory()
    assert(left().texture and not right().texture and not events.emit("peka:monitor.interact",x+2,y,z,pid))
    assert(monitors.switch(right()) and not monitors.switch(right()))
    assert(right().output==0 and right().texture==left().texture)
    portable()
    floppy()
    input("video")
    wait("Один выход M1",function(other)
        return other.width==640 and other.height==480 and other.card and other.card[0]
    end)
    assert(not pc:output(1) and not pc.card.sprites[1] and left().texture and right().texture==left().texture)
    print("D2_OK","Peka M1 выводит таблицу на обе стены без подготовки второго кадра")
    print("D2_OK","Запуск с дискеты без записи на HDD. После загрузки мира восстановились стены, кабели и выбор выходов")
    print("D2_OK","Две стены 4×3, зеркало, один ПК, клик на выходе 2, обрыв и возврат сигнала, питание")
    print("D2_OK","У неподвижных экранов 0 повторных загрузок. Клик обновил только выход 2")
end

return M
