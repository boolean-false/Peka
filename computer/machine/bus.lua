-- Порты видео и звука работают в обход диспетчера шины
local bounded=require("vm.verify").bounded
local Disk=require("machine.sectors")
local maxImage=require("vm.isa").limits.file
local USB=require("machine.usb")
local Bus={}
Bus.__index=Bus

-- Счётчик устройств сохраняется в снимке ПК, поэтому номера не повторяются после сна
local function nextId(bus)
    assert(bus.sequence<2147483647,"Исчерпаны номера устройств")
    bus.sequence=bus.sequence+1
    return bus.sequence
end

Bus.nextId=nextId

local function word(s,i)
    local a,b,c,d=s:byte(i,i+3)
    return a+256*b+65536*c+16777216*d
end

local function put(n)
    return string.char(n%256,math.floor(n/256)%256,math.floor(n/65536)%256,math.floor(n/16777216)%256)
end

local function mount(bus,device,disk)
    if device.disk then device.disk:close() end
    device.disk=disk
    device.travel,device.head,device.quietUntil=nil,nil,nil
    device.generation=nextId(bus)
    device.value=disk and disk.sectors or 0
    device.caps=(device.kind==6 and 4 or 0)+(disk and ((disk.recovery or disk.store.readonly) and 1 or 3) or 0)
end

-- Порядок перечисления остаётся таким же, как при включении с теми же деталями
local function add(bus,kind,caps,value)
    local d={kind=kind,caps=caps,value=value,handle=nextId(bus),generation=0}
    local i=#bus.devices+1
    while i>1 and bus.devices[i-1].kind>kind do i=i-1 end
    table.insert(bus.devices,i,d)
    bus.handles[d.handle]=d
    return d
end

function Bus:remove(kind)
    for i,d in ipairs(self.devices) do
        if d.kind==kind then
            if d.disk then mount(self,d,nil) end
            self.handles[d.handle]=nil
            table.remove(self.devices,i)
            if d==self.hdd then self.hdd=nil end
            if d==self.drive then self.drive=nil end
            return
        end
    end
end

function Bus:setHdd(disk)
    if self.hdd then self:remove(5) end
    if disk then
        self.hdd=add(self,5)
        mount(self,self.hdd,disk)
    end
end

function Bus:setDrive(present,floppy)
    if self.drive then self:remove(6) end
    if present then
        self.drive=add(self,6)
        mount(self,self.drive,floppy)
    end
end

function Bus:setSound(sound,cpu)
    self:remove(4)
    if sound then add(self,4,sound:request(cpu,20,0),0) end
end

function Bus.new(pc,config,hdd,floppy,ports)
    local bus=setmetatable({devices={},handles={},sequence=0,models=config.models or {}},Bus)
    add(bus,1,0,config.speed)
    add(bus,2,0,config.ram)
    if config.outputs~=0 then add(bus,3,(config.outputs==1 and 127 or 255)+(config.raster and 256 or 0),320*200) end
    if pc.sound then add(bus,4,pc.sound:request(pc.cpu,20,0),0) end
    bus:setHdd(hdd)
    bus:setDrive(config.fdd,floppy)
    if pc.since then add(bus,7,pc.rtc and 1 or 0,1000) end
    add(bus,8,3,1024)
    add(bus,9,0,1024)
    if next(pc.resources) then add(bus,10,0,0) end
    add(bus,11,6,3)
    if config.lan then add(bus,12,7,32700) end
    if ports then
        bus.usb,bus.changes={},{}
        for i=1,2 do
            local d=add(bus,14,0,i)
            bus.usb[i],d.port=d,i
            USB.plug(bus,i,ports[i],true)
        end
    end
    return bus
end

function Bus:plug(port,spec)
    USB.plug(self,port,spec)
end

function Bus:replace(floppy)
    assert(self.drive,"Нет дисковода")
    mount(self,self.drive,floppy)
end

-- Старые дескрипторы перестают действовать. Открытые носители остаются у ПК
function Bus:handoff(source)
    self.handles={}
    for _,d in ipairs(self.devices) do
        if not d.port then
            d.handle=nextId(self)
            if d.kind==5 or d.kind==6 then d.generation=nextId(self) end
            self.handles[d.handle]=d
        end
    end
    USB.reset(self)
    self.source,self.sourceGeneration=source,source.generation
end

function Bus:bootDevice()
    local d=self.source
    if not d then return -1 end
    if self.handles[d.handle]~=d or d.generation~=self.sourceGeneration then return -4 end
    return d.handle
end

function Bus:close()
    for _,device in ipairs(self.devices) do
        if device.disk then device.disk:close() end
        if device.port then USB.close(device) end
    end
    self.handles,self.devices,self.drive,self.hdd,self.usb={},{},nil,nil,nil
end

-- Порт 43. Нулевой дескриптор описывает саму плату
function Bus:describe(cpu,addr,version)
    if not bounded(addr,0,cpu.size-64) then return -2 end
    local s=cpu:read(addr,12)
    if word(s,1)~=64 or word(s,5)~=1 then return -2 end
    local handle=word(s,9)
    local device=self.handles[handle]
    if handle~=0 and not device then return -4 end
    local kind=device and device.kind or 0
    local name=device and device.model or self.models[kind] or ""
    if #name>31 then return -2 end
    cpu:write(addr+12,put(version)..put(4)..put(kind)..put(device and device.caps or 0)
        ..put(device and device.value or 0)..name..string.rep("\0",32-#name))
    return 0
end

function Bus:request(cpu,port,arg)
    if not bounded(arg,0,cpu.size-32) then return -2 end
    local s=cpu:read(arg,32)
    if word(s,1)~=32 or word(s,5)~=1 then return -2 end
    local id=word(s,9)
    if port==22 then
        local d=self.devices[id+1]
        if not d then return -1 end
        cpu:write(arg+12,put(d.handle)..put(d.kind)..put(d.caps)..put(d.value)..put(d.generation))
        return 0
    end
    local d=self.handles[id]
    if not d then return -4 end
    if d.kind~=5 and d.kind~=6 then return -1 end
    if port==24 then
        if word(s,13)~=d.generation then return -4 end
        if not d.disk then return -3 end
        local first,size=word(s,17),word(s,21)
        if word(s,29)~=0 or first<1 or size<17 or size>maxImage
            or first>d.value-math.ceil(size/Disk.sector) then return -2 end
        return {boot=true,device=d,epoch=d.generation,sector=first,left=size,expected=word(s,25),chunks={}}
    end
    if word(s,17)~=d.generation then return -4 end
    if not d.disk then return -3 end
    if d.disk.uncertain then return -6 end
    local op=word(s,13)
    local sector,count,addr=word(s,21),word(s,25),word(s,29)
    -- Сквозная запись. После успешного ответа отложенных изменений нет
    if op==3 then return sector+count+addr==0 and 0 or -2 end
    if op~=1 and op~=2 then return -1 end
    if count<1 or count>Disk.limit or sector>d.value-count or addr>cpu.size-count*Disk.sector then return -2 end
    if op==2 and (d.disk.recovery or d.disk.store.readonly) then return -5 end
    return {handle=id,epoch=d.generation,sector=sector,count=count,addr=addr,writing=op==2,remaining=count*8}
end

-- Хост может опросить привод раз в несколько тиков. Сохраняем самый дальний переход
function Bus.access(d,sector,count)
    local distance=math.abs(sector-(d.head or 0))
    d.travel=math.max(distance,d.travel or 0)
    d.head=sector+count
end

local function perform(d,cpu,r)
    local bytes=r.writing and cpu:read(r.addr,r.count*Disk.sector) or nil
    local result,err=d.disk:transfer(r.sector,r.count,bytes)
    if not result then return err end
    Bus.access(d,r.sector,r.count)
    if not r.writing then cpu:write(r.addr,result) end
    return r.count
end

-- Прежде чем обращаться к хосту, собираем бюджет всего запроса
function Bus:step(cpu,r,credit)
    local cost=math.min(credit,r.remaining)
    r.remaining=r.remaining-cost
    local d=self.handles[r.handle]
    if not d or r.epoch~=d.generation then
        cpu:resume(-4)
    elseif r.remaining>0 then
        return cost,false
    else
        local ok,value=pcall(perform,d,cpu,r)
        cpu:resume(ok and value or -6)
    end
    return cost,true
end

return Bus
