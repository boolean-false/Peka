-- Используем штатные инвентари, события блока и панель мода в одноразовом мире
local case,hardware,terminal,pid
local x,y,z=0,27,0

local function ticks(n)
    for i=1,n do
        app.tick()
        -- При создании окна в фоне движок сам открывает меню паузы
        if not vc.is_headless() and os.getenv("D2_PLAY")~="yes" and hud.is_paused() then hud.resume() end
    end
end

local function env(name)
    return gui.get_env("peka:"..name)
end

local function waitBlock()
    app.sleep_until(function() return block.get(x,y,z)~=-1 end)
end

local media=os.getenv("D2_MEDIA_PACK")=="yes"
local dev=os.getenv("D2_DEV_DISKS")=="yes"

local function prepare()
    local packs={"base","peka"}
    if os.getenv("D2_USB_EXAMPLE")=="yes" then packs[#packs+1]="usb_clock" end
    if media then packs[#packs+1]="peka_media" end
    app.config_packs(packs)
    app.set_setting("chunks.load-distance",os.getenv("D2_NET")=="display" and 7 or 3)
    if os.getenv("D2_NO_VSYNC")=="yes" then
        app.set_setting("display.framerate",0)
        assert(app.get_setting("display.framerate")==0)
    end
    app.new_world("PekaTest","217","base:flat_grass")
    assert(world.is_open())
    if vc.is_headless() then pid=player.create("Builder") else pid=hud.get_player() end
    player.set_pos(pid,x-1.6,y-0.1,z+2.25)
    player.set_rot(pid,-67,-2)
    waitBlock()
    ticks(8)
    player.set_pos(pid,x-1.6,y-0.1,z+2.25)
    player.set_rot(pid,-67,-2)
    case=require("peka:chassis")
    hardware=case.hardware
    terminal=require("peka:terminal")
    for k=-2,4 do block.set(x,y-1,k,block.index("base:planks"),0) end
    block.place(x,y,z,block.index("peka:computer"),0,pid)
    block.place(x,y,z+2,block.index("peka:t40_empty"),0,pid)
    local inventoryId=player.get_inventory(pid)
    for i,name in ipairs({"ram8","ram16","ram32","cpu200","cpu50","pcm","disk",
                          "video","m1","hdd","fm","fdd","cpu100"}) do
        inventory.set(inventoryId,9+i,assert(item.index("peka:d2_"..name)),1)
    end
    inventory.set(inventoryId,33,item.index("peka:d2_hd32"),1)
    if media then
        local api=require("peka:media_api")
        local slot=7
        for _,name in ipairs({"doom","quake","tools","source"}) do
            local id="peka_media:disk_"..name
            if api.image(id) then
                inventory.set(inventoryId,slot,assert(item.index(id)),1)
                slot=slot+1
                if slot==9 then break end
            end
        end
    end
    if not vc.is_headless() then
        inventory.set(inventoryId,6,assert(item.index("peka:d2_pt80")),1)
        for i,name in ipairs({"desktop","keyboard","speakers","monitor","d_link"}) do
            local kind=block.index("peka:"..name)
            inventory.set(inventoryId,i-1,block.get_picking_item(kind),1)
        end
        player.set_selected_slot(pid,7)
    end
    ticks(12)
    local ready=assert(case.get(x,y,z))
    local blank=assert(case.get(x,y,z+2))
    assert(ready.inv~=blank.inv and blank.t40 and not ready.t40)
    assert(blank.open and not ready.open)
    for i,part in ipairs(case.factory) do
        assert(ready.parts[i]==part and not blank.parts[i])
    end
    assert(case.cover(ready,true))
    return ready,blank
end

local function choose(box,index,model)
    for _,choice in ipairs(case.available(pid,index)) do
        if choice.part==model then
            assert(terminal.exchange(box,pid,index,choice))
            return
        end
    end
    error("Нет детали "..model)
end

local function checkRecovery(box)
    local shared=require("peka:shared")
    local f=assert(shared.open(box,2))
    local path=f.root.."/note.txt"
    local text="Запись до выхода"
    file.write(path,text)
    -- Извлекаем флешку после записи первого блока через поток VoxelCore
    assert(f:scan(true)>0)
    local entry=next(f.files)
    assert(f:stage(entry,0,string.rep("x",65536),true)==0 and f:stage(entry,65536,"y",false)==0)
    local job=coroutine.create(function()
        return f:commit({[entry]={parent=0,type=1,size=65537,name="note.txt"}},function()
            if f.active and f.active.state then coroutine.yield() end
        end)
    end)
    assert(coroutine.resume(job) and coroutine.status(job)=="suspended")
    f:close()
    f=assert(shared.open(box,2))
    assert(file.read(path)==text)

    for pass=1,3 do
        assert(f:scan(true)>0)
        local id=next(f.files)
        assert(f:read(id,0,#text)==text)
        assert(f:stage(id,0,"final",true)==0)
        local write=file.write_bytes
        file.write_bytes=function(p,bytes)
            if p==path and pass==1 then
                if #bytes==5 then return write(p,Bytearray("fi")) end
                return write(p,bytes)
            end
            if p==path then write(p,Bytearray("xx")) return false end
            return write(p,bytes)
        end
        local rc=f:commit({[id]={parent=0,type=1,size=5,name="note.txt"}})
        file.write_bytes=write
        assert(rc==-5)
        if pass==1 then assert(file.read(path)==text and f:scan(true)>0)
        else assert(f:scan(true)==-5) end
        f:close()
        if pass==3 then file.write(path,"other") end
        f=assert(shared.open(box,2))
        if pass==3 then
            assert(file.read(path)=="other" and file.read(f.root.."/restored-1.txt")==text)
            file.write(path,text)
        else assert(file.read(path)==text) end
    end
    f:close()
    return f.id
end

local function checkInventory(a,b)
    local storage=require("peka:storage")
    local message=string.rep("D2",512)
    local hdd=assert(storage.mount(a,7,262144))
    local header=assert(hdd:transfer(0,1))
    assert(header==string.rep("\0",512) and not inventory.get_data(a.inv,6,"peka:medium"))
    assert(hdd:transfer(31,2,message))
    local id=assert(inventory.get_data(a.inv,6,"peka:medium"))
    inventory.set(b.inv,6,inventory.get(a.inv,6),1,inventory.get_all_data(a.inv,6))
    assert(not storage.mount(b,7,262144),"Копия предмета открыла занятый диск")
    inventory.set(b.inv,6,0,0)
    hdd:close()
    local inv=player.get_inventory(pid)
    assert(not case.exchange(b,pid,9,case.available(pid,9)[1],false))
    local stale=case.available(pid,2)[1]
    local first=inventory.get(inv,stale.slot)
    inventory.set(inv,stale.slot,item.index("peka:d2_pcm"),1)
    assert(not case.exchange(b,pid,2,stale,false) and not b.parts[2])
    inventory.set(inv,stale.slot,first,1)
    assert(not case.exchange(b,pid,3,stale,false))
    -- Сборка с нуля, затем замена процессора и передача накопителя
    choose(b,1,"d2_m1")
    assert(case.saveSettings(b,3) and case.settings(a)==0)
    assert(not case.exchange(a,pid,1,nil,false),"Нельзя снять плату вместе с процессором")
    for i=2,6 do
        if a.parts[i] then assert(case.exchange(a,pid,i,nil,false)) end
    end
    assert(case.exchange(a,pid,1,nil,false))
    choose(b,1,"d2_m1")
    assert(case.settings(b)==0)
    choose(b,1,"d2_m1")
    assert(case.settings(b)==3)
    choose(b,2,"d2_cpu50")
    choose(b,3,"d2_ram8")
    choose(b,7,"d2_hd32")
    local basic=assert(hardware.configure(b.parts))
    assert(basic.speed==50 and basic.outputs==1 and basic.hdd==65536)
    local small=assert(storage.mount(b,7,basic.hdd))
    assert(small:transfer(65534,2,message) and small:transfer(65534,2)==message and not small:transfer(65535,2))
    small:close()
    choose(b,5,"d2_video")
    assert(hardware.configure(b.parts).outputs==2 and hardware.configure(b.parts).raster)
    choose(b,2,"d2_cpu200")
    assert(inventory.get(inv,stale.slot)==item.index("peka:d2_cpu50"))
    choose(b,4,"d2_ram32")
    choose(b,8,"d2_fdd")
    choose(b,9,"d2_disk")
    assert(not case.exchange(b,pid,8,nil,false))
    assert(hardware.configure(b.parts).ram==40*1024*1024)
    inventory.set_data(a.inv,6,"test:volume",731)
    assert(case.exchange(a,pid,7,nil,false))
    choose(b,7,"d2_hdd")
    assert(inventory.get_data(b.inv,6,"test:volume")==731)
    hdd=assert(storage.mount(b,7,262144))
    assert(hdd:transfer(31,2)==message and hdd:transfer(262143,1)==string.rep("\0",512))
    hdd:close()
    -- У двух одинаковых предметов HDD разное содержимое
    choose(b,7,"d2_hdd")
    local empty=assert(storage.mount(b,7,262144))
    assert(empty:transfer(0,1)==string.rep("\0",512))
    empty:close()
    choose(b,7,"d2_hdd")
    assert(inventory.get_data(b.inv,6,"peka:medium")==id)
    local floppy=assert(storage.mount(b,9,2880))
    assert(floppy:transfer(2878,2,message:reverse()))
    floppy:close()
    for i=#hardware.slots,1,-1 do
        if a.parts[i] then assert(case.exchange(a,pid,i,nil,false)) end
    end
    local _,hand=player.get_inventory(pid)
    local free=assert(inventory.find_by_item(inv,0))
    inventory.move(inv,hand,inv,free)
    if os.getenv("D2_USB_EXAMPLE")=="yes" then
        assert(loadstring(file.read("script:usb.lua"),"@tests/usb.lua"))()(b,pid,case,ticks)
    end
    inventory.set(inv,hand,item.index("peka:d2_usb"),1)
    assert(case.flash(b,pid,2,true) and inventory.get(inv,hand)==0)
    local flash=checkRecovery(b)
    local saved={}
    for i=0,inventory.size(inv)-1 do
        if inventory.get(inv,i)==0 then
            inventory.set(inv,i,item.index("peka:d2_ram8"),1)
            saved[#saved+1]=i
        end
    end
    assert(not case.exchange(b,pid,4,nil,false) and b.parts[4]=="d2_ram32")
    assert(not case.flash(b,pid,2,false) and inventory.get_data(b.inv,10,"peka:shared")==flash)
    for _,i in ipairs(saved) do inventory.set(inv,i,0,0) end
    print("D2_OK","Два корпуса, видео M1 и D2 Graphics, HDD 32 и 128 МиБ, обмен, полный инвентарь")
    app.save_world()
    app.close_world(true)
    app.open_world("PekaTest")
    waitBlock()
    ticks(8)
    case=require("peka:chassis")
    local old=assert(case.get(x,y,z))
    local restored=assert(case.get(x,y,z+2))
    assert(old.open and restored.open)
    assert(case.settings(restored)==3)
    for i=1,#hardware.slots do
        assert(not old.parts[i],"Заводской ПК повторно выдал детали")
        assert(b.parts[i]==restored.parts[i])
    end
    assert(inventory.get_data(restored.inv,6,"test:volume")==731)
    local folder=assert(require("peka:shared").open(restored,2))
    assert(folder.id==flash and file.read(folder.root.."/note.txt")=="Запись до выхода")
    folder:close()
    storage=require("peka:storage")
    assert(inventory.get_data(restored.inv,6,"peka:medium")==id)
    local drive=assert(storage.mount(restored,7,262144))
    assert(drive:transfer(31,2)==message and drive:transfer(0,1)==header)
    drive:close()
    drive=assert(storage.mount(restored,9,2880))
    assert(drive:transfer(2878,2)==message:reverse())
    drive:close()
    print("D2_OK","Данные HDD, дискеты и Shared USB сохранились в мире. Одновременная запись заблокирована")
    -- После повторного входа меняем только содержимое слота у уже сохранённого блока
    terminal=require("peka:terminal")
    local variant=block.get_variant(x,y,z+2)
    choose(restored,2,"d2_cpu50")
    assert(block.get_variant(x,y,z+2)==variant)
    app.close_world(true)
    app.open_world("PekaTest")
    waitBlock()
    ticks(8)
    case=require("peka:chassis")
    restored=assert(case.get(x,y,z+2))
    assert(restored.parts[2]=="d2_cpu50","Замена CPU не сохранилась")
    local config=require("peka:config")
    local original=config.dropOnBreak
    config.dropOnBreak=false
    local empty=assert(case.get(x,y,z))
    inventory.set(empty.inv,0,item.index("peka:d2_m1"),1)
    block.destruct(x,y,z,pid)
    assert(not case.valid(empty))
    for _,e in pairs(entities.get_all()) do
        assert(e:def_name()~="base:drop","Выпадение предметов отключено")
    end
    config.dropOnBreak=true
    local expected={["peka:t40_empty.item"]=1,["peka:d2_usb"]=1}
    for _,part in ipairs(restored.parts) do
        if part then expected["peka:"..part]=1 end
    end
    block.destruct(x,y,z+2,pid)
    config.dropOnBreak=original
    for _,e in pairs(entities.get_all()) do
        if e:def_name()=="base:drop" then
            local drop=e:get_component("base:drop").dropitem
            local name=item.name(drop.id)
            assert(expected[name]==1 and drop.count==1,name)
            if name=="peka:d2_usb" then assert(drop.data["peka:shared"]==flash) end
            if name=="peka:d2_hdd" then
                assert(drop.data["test:volume"]==731 and drop.data["peka:medium"]==id)
            end
            expected[name]=nil
        end
    end
    assert(not next(expected),"Не все детали возвращены")
    assert(not case.valid(restored))
    print("D2_OK","Сохранение и повторная загрузка мира, снятая крышка, разрушение ПК без выпадения и с возвратом деталей без дубликатов")
end

local function shoot(name)
    ticks(3)
    file.write_bytes("export:"..name..".png",gui.screenshot():encode("png"))
end

-- Образ для запуска из командной строки попадает только на чистый диск тестового мира
local function loadHdd(box)
    local data=Bytearray_as_string(file.read_bytes("user:system1.img"))
    local storage=require("peka:storage")
    local disk=assert(storage.mount(box,7,hardware.configure(box.parts).hdd))
    local chunk=require("peka:machine/sectors").limit*512
    for offset=0,#data-1,chunk do
        local bytes=data:sub(offset+1,offset+chunk)
        assert(disk:transfer(offset/512,#bytes/512,bytes))
    end
    disk:close()
end

local function main()
    local a,b=prepare()
    if os.getenv("D2_NET") then
        assert(loadstring(file.read("script:network_world.lua"),"@tests/network_world.lua"))()(a,b,pid,ticks,shoot,loadHdd,app,test,choose)
        if world.is_open() then app.close_world(false) end
        return
    end
    local scenario=file.isfile("user:scenario.lua")
    local bios=os.getenv("D2_BIOS")=="yes"
    local system=os.getenv("D2_OS")=="yes"
    local desk=os.getenv("D2_DESK")=="yes"
    if os.getenv("D2_MONITORS")=="yes" then
        assert(loadstring(file.read("script:monitors.lua"),"@tests/monitors.lua"))().setup(a,pid,ticks)
    elseif not vc.is_headless() and (system or desk or (not scenario and os.getenv("D2_PLAY")=="yes")) then
        if system then block.set(x,y,z+2,0,0) end
        for dx=-1,2 do
            for dz=-1,1 do block.set(x+dx,y-1,z+dz,block.index("base:planks"),0) end
        end
        block.place(x+1,y,z,block.index("peka:desktop"),0,pid)
        block.place(x+1,y,z+1,block.index("peka:keyboard"),0,pid)
        ticks(3)
    end
    if os.getenv("D2_RASTER")=="no" and os.getenv("D2_QUAKE") then assert(terminal.exchange(a,pid,5)) end
    if bios then
        local inv=player.get_inventory(pid)
        if not system then
            if file.isfile("user:system1.img") then loadHdd(a) end
            if os.getenv("D2_BOOT_HDD")=="yes" then
                assert(terminal.exchange(a,pid,9))
            else
                inventory.set(inv,23,item.index("peka:d2_service"),1)
                choose(a,9,"d2_service")
            end
        end
        for i=1,tonumber(os.getenv("D2_MEDIA") or "0") do
            local wide=(os.getenv("D2_MEDIA_LARGE") or ""):sub(i,i)=="1"
            inventory.set(inv,23+i,assert(item.index(wide and "peka:d2_data32" or "peka:d2_data")),1)
            inventory.set_data(inv,23+i,"peka:source",i)
        end
    end
    if scenario then
        local run=assert(loadstring(file.read("user:scenario.lua"),"@scenario.lua"))()
        run(a,b,{
            pid=pid,app=app,test=test,case=case,terminal=terminal,
            ticks=ticks,shoot=shoot,env=env,choose=choose,waitBlock=waitBlock,loadHdd=loadHdd
        })
    elseif vc.is_headless() then
        if dev then
            assert(loadstring(file.read("script:devkit.lua"),"@tests/devkit.lua"))()(a,pid,case)
        elseif media then
            assert(loadstring(file.read("script:media.lua"),"@tests/media.lua"))()(a,pid,case,choose)
        else
            assert(not hardware.parts["peka_media:disk_doom"])
            checkInventory(a,b)
        end
    elseif os.getenv("D2_PLAY")=="yes" then
        if not bios and os.getenv("D2_DIRECT")=="yes" then
            terminal.configure({direct=true,tip="1 и 2  носитель     F  записать метку     Esc  выход     F8  завершить"})
        elseif not bios then
            local inv=player.get_inventory(pid)
            inventory.set(inv,24,item.index("peka:d2_service"),1)
        end
        print("D2_OK","ПКМ по корпусу открывает инвентарь, по DM 140 - экран. PT 80 в слоте 7. Shift + Esc - выход, F8 - завершение")
        app.sleep_until(function() return not world.is_open() or input.is_pressed("key:f8") end)
    elseif system or desk then
        assert(loadstring(file.read("script:desktop.lua"),"@tests/desktop.lua"))()(a,pid,shoot,app,test,ticks)
    else
        error("Нет сценария проверки ПК")
    end
    if world.is_open() then app.close_world(false) end
end

local ok, failure=xpcall(main,debug.traceback)
if ok then print("D2_DONE") else print("D2_FAIL",failure) end
