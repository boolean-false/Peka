-- Снимок на границе квантов. В файле нет ссылок на Lua, функции и ресурсы движка
local Archive=require("machine.archive")
local Context=require("vm.context")
local Disk=require("machine.sectors")
local Video=require("machine.video")
local Indexed=require("machine.indexed")
local Hardware=require("machine.hardware")
local Bus=require("machine.bus")
local USB=require("machine.usb")
local Resources=require("machine.resources")
local limits=require("vm.isa").limits
local H={limit=Archive.limit,capacity={}}
local Tasks=require("machine.tasks")
local Pointer=require("machine.pointer")
local magic="D2H6"

local function medium(disk)
    local store=disk.store
    return store.identity and store.identity() or 0
end

local function fingerprint(store,yield)
    if store.fingerprint then return store.fingerprint(yield) end
    local base=store.base or ""
    return #base,Archive.sum(base,nil,yield)
end

local function saveBus(w,pc)
    local bus=pc.bus
    w:u(bus.sequence)
    w:u(bus.source and bus.source.handle or 0)
    w:u(bus.sourceGeneration or 0)
    w:u(#bus.devices)
    for _,d in ipairs(bus.devices) do
        -- В снимке храним разъём. Устройство к моменту пробуждения может смениться
        w:u(d.port and 13 or d.kind)
        w:u(d.port and 0 or d.caps)
        w:u(d.port and 0 or d.value)
        w:u(d.handle)
        w:u(d.port and 0 or d.generation)
        if d.disk then
            local size,sum=fingerprint(d.disk.store)
            w:u(medium(d.disk))
            w:d(d.disk.generation)
            w:u(size)
            w:u(sum)
        end
    end
end

local function readBus(r,bus)
    local max=r:u(2147483583)
    local source,epoch=r:u(max),r:u(max)
    local count=r:u()
    assert(count==#bus.devices,"Изменился состав устройств")
    local saved={sequence=max,handles={},epochs={}}
    local used={}
    for i=1,count do
        local d=bus.devices[i]
        assert(r:u()==(d.port and 13 or d.kind) and r:u()==(d.port and 0 or d.caps) and r:u()==(d.port and 0 or d.value),"Изменилось устройство")
        local handle,generation=r:u(max),r:u(max)
        assert(handle>0 and not used[handle],"Неверный дескриптор устройства")
        used[handle]=true
        if d.kind==5 or d.kind==6 then
            assert(generation>0 and not used[generation],"Неверное поколение устройства")
            used[generation]=true
        else assert(generation==0,"Неверное поколение устройства") end
        saved.handles[handle]=d
        saved.epochs[i]=generation
        if d.disk then
            assert(r:u()==medium(d.disk),"Установлен другой носитель")
            assert(r:number(-1,4294967295)==d.disk.generation,"Изменилось поколение диска")
            local size,sum=fingerprint(d.disk.store,r.yield)
            assert(r:u()==size and r:u()==sum,"Изменилась основа диска")
        end
        if handle==source then
            assert(d.disk and generation==epoch,"Сменился загрузочный диск")
            saved.source,saved.sourceGeneration=d,epoch
        end
    end
    assert(saved.source or (source==0 and epoch==0),"Потерян загрузочный диск")
    return saved
end

local function applyBus(bus,saved)
    bus.sequence,bus.handles=saved.sequence,saved.handles
    bus.source,bus.sourceGeneration=saved.source,saved.sourceGeneration
    for handle,d in pairs(bus.handles) do d.handle=handle end
    for i,d in ipairs(bus.devices) do
        d.generation=saved.epochs[i]
    end
end

-- Программа на диске могла быть заменена и до момента сохранения мира
local function checkBoot(disk,binary,yield)
    local header=assert(disk:transfer(0,1))
    local function u(i)
        local a,b,c,d=header:byte(i,i+3)
        return a+256*b+65536*c+16777216*d
    end
    local start,size=u(9),u(13)
    assert(header:sub(1,4)=="D2B1" and u(5)==1 and start>=1 and size==#binary
        and u(17)==Archive.sum(binary,nil,yield) and not header:find("[^%z]",21),"Изменилась загрузочная запись")
    for pos=1,size,Disk.sector*Disk.limit do
        local n=math.min(size-pos+1,Disk.sector*Disk.limit)
        local bytes=assert(disk:transfer(start+(pos-1)/Disk.sector,math.ceil(n/Disk.sector)))
        assert(bytes:sub(1,n)==binary:sub(pos,pos+n-1),"Изменилась загрузочная программа")
        if yield then yield() end
    end
end

local function saveRam(w,memory,ram,size)
    w:pages(size,function(offset,n) return memory.read(ram,offset,n) end)
end

local function readRam(r,memory,size)
    local ram=memory.allocate(size)
    r:pages(size,function(offset,s) memory.write(ram,offset,s) end)
    return ram
end

local function saveVideo(w,pc)
    local card=pc.card
    local memory=pc.cpu.image.memory
    w:bool(pc.indexed)
    if pc.indexed then w:raw(memory.read(pc.indexed.colors,0,768)) end
    local pointer=card and card.pointer
    w:bool(pointer)
    if pointer then
        w:u(pointer.id)
        w:u(pointer.x)
        w:u(pointer.y)
    end
    for id=0,31 do
        local sprite=card and card.sprites[id]
        w:bool(sprite)
        if sprite then
            w:u(sprite.w)
            w:u(sprite.h)
            saveRam(w,memory,sprite.ram,sprite.w*sprite.h*4)
        end
    end
    for i=0,pc.hardware.outputs-1 do
        local out=card and card[i] or {}
        local frame,seq,width,height=pc:output(i)
        w:d(seq or 0)
        w:bool(frame)
        if frame then
            w:u(width)
            w:u(height)
            w:pages(#frame,function(offset,n) return frame:sub(offset+1,offset+n) end,256)
        end
        local cells=out.text and out.text.cells
        w:str(out.charset or "")
        w:u(cells and out.text.size or 0)
        if cells then
            w:u(out.text.w)
            w:u(out.text.h)
            w:raw(cells)
        end
        w:bool(out.ram)
        if out.ram then
            w:u(out.w)
            w:u(out.h)
            saveRam(w,memory,out.ram,out.w*out.h*4)
            w:bool(out.dirty or out.active~="vram")
            w:bool(out.cursor)
            if out.cursor then
                w:u(out.cursor.id)
                w:d(out.cursor.x)
                w:d(out.cursor.y)
            end
        end
    end
end

local function mode(r)
    local w,h=r:u(),r:u()
    assert(Video.valid(w,h),"Неверный видеорежим")
    return w,h
end

local function readVideo(r,pc,state)
    local memory=pc.cpu.image.memory
    if r:bool() then
        state.indexed=Indexed.new(memory,64000)
        state.indexed:palette(r:raw(768))
    end
    local card={sprites={},bytes=0}
    state.card=card
    if r:bool() then card.pointer={id=r:u(31),x=r:u(127),y=r:u(127)} end
    for id=0,31 do
        if r:bool() then
            local w,h=r:u(128),r:u(128)
            local n=w*h*4
            card.bytes=card.bytes+n
            assert(n>0 and card.bytes<=524288,"Неверный размер спрайта")
            card.sprites[id]={w=w,h=h,ram=readRam(r,memory,n)}
        end
    end
    local p=card.pointer
    if p then
        local s=card.sprites[p.id]
        assert(s and p.x<s.w and p.y<s.h,"Неверная точка указателя")
    end
    for i=0,state.hardware.outputs-1 do
        local out={}
        card[i]=out
        local view=i==0 and state or out
        view.frames=r:number()
        if r:bool() then
            view.width,view.height=mode(r)
            local size=view.width*view.height*4
            local pieces={}
            r:pages(size,function(_,s) pieces[#pieces+1]=s end,256)
            view.frame=table.concat(pieces)
        end
        -- Кэш глифов, строк и палитры будет заново построен при выводе текста
        out.charset=r:str(1024)
        assert(#out.charset%4==0,"Неверная таблица знаков")
        local size=r:u(16)
        if size~=0 then
            local w,h=r:u(128),r:u(40)
            assert((size==2 or size==16) and Video.valid(w*8,h*16),"Неверная сетка текста")
            out.text={w=w,h=h,size=size,cells=r:raw(size*w*h)}
        end
        if r:bool() then
            out.w,out.h=mode(r)
            out.memory=memory
            out.ram=readRam(r,memory,out.w*out.h*4)
            out.dirty=r:bool()
            if not out.dirty then out.active="vram" end
            if r:bool() then
                local id=r:u(31)
                local x,y=r:number(-2147483775,2147483647),r:number(-2147483775,2147483647)
                assert(card.sprites[id] and x%1==0 and y%1==0,"Неверный указатель мыши")
                out.cursor={id=id,x=x,y=y}
            end
        end
    end
end

local function saveTasks(w,pc)
    local sys=pc.system
    w:bool(sys)
    if not sys then
        Context.save(pc.cpu,w)
        return
    end
    w:str(assert(sys.cpu.image.binary))
    Context.save(sys.cpu,w)
    for i=1,Tasks.limit do
        local t=sys.slots[i]
        w:bool(t)
        if t then
            w:str(assert(t.cpu.image.binary))
            w:u(t.rights)
            w:bool(t.done)
            w:d(t.wake or 0)
            w:bool(t.call)
            if t.call then w:u(t.call.addr) w:u(t.call.max) end
            w:bool(pc.current==t)
            if pc.current==t then
                w:u(t.budget)
                w:u(t.mailbox)
                w:u(t.reply)
            end
            Context.save(t.cpu,w)
        end
    end
end

local function readTasks(r,pc,pool,loader,bus,state)
    local total=0
    local function context(image,waiting)
        total=total+image.ram
        assert(total<=state.hardware.ram,"Недостаточно ОЗУ в корпусе")
        if total>pool.ram_limit-pool.bytes+pc.cpu.size then error(H.capacity,0) end
        local cpu=image:spawn()
        Context.restore(cpu,r,waiting)
        return cpu
    end
    local function guest(main)
        local binary=r:str(limits.file)
        if main then checkBoot(bus.source.disk,binary,r.yield) end
        local image=pool.images[binary]
        if not image then
            local step=loader(binary,pool.image.mode)
            repeat
                image=step()
                if r.yield then r.yield() end
            until image
        end
        local f=image.funcs[image.entry]
        assert(f.params==0 and (main or f.result=="i"),"Неверная сигнатура программы")
        pool.images[binary]=image
        return image
    end
    local system=r:bool()
    assert(system==(bus.source~=nil),"Неверный источник программы")
    if not system then
        state.cpu=context(pool.image)
        return total
    end
    local sys={pool=pool,loader=loader,slots={}}
    state.system=sys
    sys.cpu=context(guest(true))
    state.cpu=sys.cpu
    for i=1,Tasks.limit do
        if r:bool() then
            local image=guest(false)
            local rights=r:u(Tasks.rights)
            local t={done=r:bool(),rights=rights}
            sys.slots[i]=t
            local wake=r:number()
            if wake>0 then t.wake=wake end
            if r:bool() then
                local addr,max=r:u(image.ram),r:u(32768)
                assert(addr+max<=image.ram and not t.done and not t.wake,"Некорректный запрос к ядру")
                t.call={addr=addr,max=max}
            end
            local running=r:bool()
            if running then
                assert(not t.call and not state.current and not t.done and not t.wake,"Неверная очередь процессов")
                t.budget=r:u(262144)
                t.mailbox=r:u(sys.cpu.size-32800)
                t.reply=r:u(sys.cpu.size-4)
                assert(t.budget>0,"Нулевой квант")
            end
            t.cpu=context(image,t.call and 33)
            if running then
                state.current,state.cpu=t,t.cpu
                Context.wait(sys.cpu,32)
            end
        end
    end
    sys.bytes=total
    return total
end

function H.diskError(pc)
    for _,device in ipairs(pc.bus.devices) do
        local disk=device.disk
        if disk and (disk.uncertain or disk.recovery) then return true end
    end
    return false
end

function H.canSave(pc)
    return not pc.stalled and (not pc.bus.source or pc.bus:bootDevice()>0) and not H.diskError(pc)
end

function H.save(pc,pool,checksum)
    assert(H.canSave(pc),"Нельзя возобновить работу ПК")
    -- Кадр нужен целиком. Запись USB продолжится только в текущем сеансе
    while pc.rasterJob do pc:stepRaster() end
    local w=Archive.writer()
    w:raw(magic)
    w:str(tostring(pc.box.inv))
    w:str(assert(pool.image.binary,"Нужна двоичная прошивка"))
    w:bool(pc.bios or pc.system)
    for i=1,#Hardware.slots do w:str(pc.box.parts[i] or "") end
    w:u(pc.hardware.banks)
    w:u(pc.hardware.outputs)
    w:u(pc.bios and pc.bios.settings or 0)
    local ids={}
    for id in pairs(pc.resources) do ids[#ids+1]=id end
    table.sort(ids)
    w:u(#ids)
    for _,id in ipairs(ids) do
        w:u(id)
        w:u(#pc.resources[id])
        w:u(Archive.sum(pc.resources[id]))
    end
    saveBus(w,pc)
    w:d(pc:seconds())
    -- Сокеты между сеансами не переносятся. Ядро сразу получит ошибку дескриптора
    w:d(pc.nic and pc.nic:waiting() and 0 or pc.wakeAt or 0)
    w:u(Pointer.settings(pc))
    w:bool(pc.textMode)
    w:bool(pc.guestPaste)
    w:bool(pc.background)
    w:bool(pc.softPower)
    w:bool(pc.powerButton)
    w:str(pc.serial)
    w:u(pc.videoCost or 0)
    w:d(pc.ioCost)
    w:d(pc.bytesRead)
    saveTasks(w,pc)
    local read=pc.pending and pc.pending.descriptor
    w:bool(read)
    if read then
        w:raw(read)
        w:u(pc.pending.done)
    end
    saveVideo(w,pc)
    w:bool(pc.sound)
    if pc.sound then pc.sound:save(w) end
    return w:finish(checksum)
end

local function activeHardware(r,pc)
    local banks,outputs=r:u(3),r:u(2)
    local hw,bus=pc.hardware,pc.bus
    if banks==hw.banks and outputs==hw.outputs then return hw,bus end
    hw=assert(Hardware.configure(pc.box.parts,nil,banks,outputs))
    return hw,Bus.new(pc,hw,bus.hdd and bus.hdd.disk,bus.drive and bus.drive.disk,bus.usb and {})
end

-- В процессе чтения новый ПК ещё принадлежит BIOS. Дескрипторы, данные и
-- ограничение памяти меняются только после проверки всего снимка
function H.restore(bytes,pc,pool,loader,yield,checksum)
    local r=Archive.reader(bytes,yield,checksum)
    assert(r:raw(#magic)==magic,"Другая версия снимка")
    assert(r:str(32)==tostring(pc.box.inv),"Корпус заменён")
    assert(r:str(limits.file)==pool.image.binary,"Изменилась прошивка")
    assert(r:bool()==(pc.bios~=nil),"Другой режим запуска")
    for i=1,#Hardware.slots do
        assert(r:str(64)==(pc.box.parts[i] or ""),"Изменились комплектующие")
    end
    local hw,active=activeHardware(r,pc)
    local settings=r:u(3)
    local count,previous=0,-1
    for _ in pairs(pc.resources) do count=count+1 end
    assert(r:u()==count,"Другой набор ресурсов")
    for _=1,count do
        local id=r:u(65535)
        local data=pc.resources[id]
        assert(id>previous and data and r:u()==#data and r:u()==Archive.sum(data,nil,yield),"Изменились ресурсы")
        previous=id
    end
    local bus=readBus(r,active)
    local state={elapsed=r:number(),hardware=hw,bus=active}
    local wake=r:number()
    if wake>0 then state.wakeAt=wake end
    state.inputMode=0
    assert(Pointer.mode(state,r:u(65535))==0,"Неверный режим мыши")
    state.textMode,state.guestPaste,state.background=r:bool(),r:bool(),r:bool()
    state.softPower,state.powerButton=r:bool(),r:bool()
    state.serial=r:str(1024)
    local cost=r:u(1024*640)
    if cost>0 then state.videoCost=cost end
    state.ioCost,state.bytesRead=r:number(),r:number()
    local total=readTasks(r,pc,pool,loader,bus,state)
    if not state.system and pc.bios then
        assert(settings==(pc.bios.settings or 0),"Изменились настройки BIOS")
    end
    if r:bool() then
        assert(not state.current,"Приложение не имеет доступа к ресурсам")
        Context.wait(state.cpu,7)
        local read=assert(Resources.decode(state.cpu,pc.resources,r:raw(16)),"Неверный запрос ресурса")
        read.done=r:u(read.count)
        assert(read.done>0 and read.done<read.count and read.done%64==0,"Неверная позиция чтения")
        state.pending=read
    end
    readVideo(r,pc,state)
    assert(r:bool()==(pc.sound~=nil),"Изменилась звуковая карта")
    local sound=pc.sound and pc.sound:readState(r)
    r:finish()
    -- Во время чтения файла соседний фоновый ПК мог запустить приложение
    if pool.bytes-pc.cpu.size+total>pool.ram_limit then error(H.capacity,0) end
    if sound then pc.sound:restore(sound) end
    pool.bytes=pool.bytes-pc.cpu.size+total
    if state.system then pc.bios=nil end
    applyBus(active,bus)
    if active~=pc.bus and pc.bus.usb then
        for i,d in ipairs(pc.bus.usb) do
            local spec=d.spec
            d.folder=nil
            USB.close(d)
            USB.plug(active,i,spec,true)
        end
    else
        USB.reset(active)
    end
    for k,v in pairs(state) do pc[k]=v end
    -- Неподтверждённая операция начинается с той же инструкции sys.
    -- У запроса USB останется старый дескриптор, он получит -116
    pc.since=pc.clock and pc.clock()
    pc.restored=true
end

return H
