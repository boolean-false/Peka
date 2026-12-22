-- Два физических порта. Пак получает только строки и функцию отправки событий
local bounded=require("vm.verify").bounded
local USB={limit=4096}

local function word(s,i)
    local a,b,c,d=s:byte(i,i+3)
    return a+256*b+65536*c+16777216*d
end

local function put(n)
    return string.char(n%256,math.floor(n/256)%256,math.floor(n/65536)%256,math.floor(n/16777216)%256)
end

local function push(queue,data)
    if type(data)~="string" or #data>USB.limit or #queue>=16 then return false end
    queue[#queue+1]=data
    return true
end

local function pop(queue,cap)
    if not queue[1] then return nil,-11 end
    if #queue[1]>cap then return nil,-90 end
    return table.remove(queue,1)
end

local function detach(d)
    d.events=nil
    local device=d.device
    d.device=nil
    if device and device.close then pcall(device.close,device) end
end

local function connect(d)
    local events={}
    d.events=events
    local function active() return d.events==events end
    local ok,device=pcall(d.spec.open,function(data)
        return active() and push(events,data)
    end,active)
    if ok and type(device)=="table" and type(device.request)=="function" then
        d.device=device
    else
        d.events=nil
    end
end

function USB.close(d)
    detach(d)
    if d.folder then d.folder:close() end
    d.folder,d.spec=nil,nil
end

local function renew(bus,d)
    bus.handles[d.handle]=nil
    d.handle,d.generation=bus:nextId(),bus:nextId()
    bus.handles[d.handle]=d
end

function USB.plug(bus,port,spec,initial)
    local d=assert(bus.usb[port])
    USB.close(d)
    renew(bus,d)
    d.spec=spec
    if spec and spec.folder then
        d.folder=spec.folder
        d.kind,d.caps,d.value,d.model=13,7,spec.folder.id,nil
    else
        d.kind,d.caps,d.value,d.model=14,spec and spec.version or 0,port,spec and spec.protocol or "USB"
        if spec then connect(d) end
    end
    if not initial then
        -- При переполнении остаются последние изменения. Текущий состав доступен через порт 22
        local changes=bus.changes
        if #changes==16 then table.remove(changes,1) end
        push(changes,put(port)..put(spec and d.kind or 0)..put(d.handle)..put(d.generation))
    end
end

-- Переход BIOS -> ядро и пробуждение отзывают все выданные права на старый сеанс
function USB.reset(bus)
    if not bus.usb then return end
    bus.changes={}
    for _,d in ipairs(bus.usb) do
        renew(bus,d)
        if d.folder then d.folder:cancel()
        elseif d.spec then detach(d) connect(d) end
    end
end

local function exchange(bus,handle,generation,op,data,cap)
    if handle==0 and generation==0 and op==0 then return pop(bus.changes,cap) end
    local d=bus.handles[handle]
    if not d or not d.port or d.generation~=generation then return nil,-4 end
    if d.kind~=14 or not d.spec then return nil,-19 end
    if not d.device then return nil,-5 end
    if op==0 then return pop(d.events,cap) end
    local ok,reply,err=pcall(d.device.request,d.device,op,data,cap)
    if not ok or bus.handles[handle]~=d then return nil,-5 end
    if type(reply)=="string" then return reply end
    if type(err)=="number" and bounded(err,-4095,-1) then return nil,err end
    return nil,-5
end

-- Порт 44 доступен ядру. Перед ответом входной буфер больше не используется
function USB.request(pc,arg)
    local cpu,bus=pc.cpu,pc.bus
    if not bus or not bus.usb then return -19 end
    if not bounded(arg,0,cpu.size-32) then return -22 end
    local r=cpu:read(arg,32)
    local op,addr,n,cap=word(r,17),word(r,21),word(r,25),word(r,29)
    if word(r,1)~=32 or word(r,5)~=1 or op>65535 or (op==0 and n~=0)
        or n>USB.limit or cap>USB.limit or addr>cpu.size-math.max(n,cap) then return -22 end
    local reply,err=exchange(bus,word(r,9),word(r,13),op,n>0 and cpu:read(addr,n) or "",cap)
    if not reply then return err,512+n end
    if #reply>cap then return -90,512+n end
    if #reply>0 then cpu:write(addr,reply) end
    return #reply,512+n+#reply
end

return USB
