local Lan=require("machine.lan")
local Wires=require("voxelcore.peka.modules.wires")
local Panels=require("voxelcore.peka.modules.panels")
local contacts=require("peka:contacts")
local Internet=require("peka:internet")
local config=require("peka:config")
local chassis=require("peka:chassis")
local publication=require("peka:publication")
local M={}
local nodes,dirty,lan,bridge,revision
local catalog,path,modified,readError,saveError
local viewer,refreshAt
local key=Panels.key

function M.reset()
    viewer,catalog,path,modified=nil,nil,nil,nil
    readError,saveError=nil,nil
    if lan then
        for _,n in pairs(lan.nodes) do n:detach() end
    end
    bridge=Internet.new(network,time.precise_time,config.internet)
    lan=Lan.new(bridge)
    nodes,dirty,revision={},{},-1
end
M.reset()

-- Счётчик задаёт имя по умолчанию. Идентификатор также меняется, если игрок
-- целиком удалил каталог и создал новую сеть с прежним именем.
local function newId()
    return ("%d.%.0f.%08x"):format(catalog.serial,time.precise_time()*1e6,math.random(0,2147483646))
end

local function validField(s,n)
    return type(s)=="string" and #s<=n and not s:find('[%c"]')
end

local function readCatalog()
    local name=publication.active(path)
    if name==path and not file.isfile(name) and not file.isfile(path..".data") then
        return {serial=0,routers={}}
    end
    assert(file.length(name)<=4194304)
    local data=json.parse(file.read(name))
    assert(type(data)=="table" and type(data.routers)=="table" and type(data.serial)=="number"
        and data.serial%1==0 and data.serial>=0 and data.serial<=2147483647)
    local ids,names={},{}
    for k,r in pairs(data.routers) do
        assert(type(k)=="string" and k:match("^%-?%d+/%-?%d+/%-?%d+$") and type(r)=="table")
        local n=type(r.id)=="string" and tonumber(r.id:match("^(%d+)%.%d+%.%x+$"))
        assert(n and #r.id<64 and n>=1 and n<=data.serial and not ids[n] and type(r.internet)=="boolean"
            and validField(r.name,31) and r.name:find("%S") and not names[r.name:lower()]
            and validField(r.password,32))
        ids[n],names[r.name:lower()]=true,true
    end
    return data
end

local function loadCatalog()
    if catalog then return end
    path=pack.data_file("peka","wifi.json")
    local ok,saved=pcall(readCatalog)
    if ok then catalog=saved
    else
        catalog={serial=0,routers={}}
        readError="Ошибка чтения сетей Wi-Fi. Доступен Ethernet"
        print("Peka",readError,path)
    end
end

function M.watch(refresh)
    viewer,refreshAt=refresh,0
end

function M.mark(x,y,z)
    local k=key(x,y,z)
    if not dirty[k] then dirty[k]={key=k,x=x,y=y,z=z} end
end

local function forget(k)
    if not catalog.routers[k] then return end
    bridge.gate:revoke(k,nil,bridge.active)
    catalog.routers[k]=nil
    modified=true
end

function M.remove(x,y,z)
    M.mark(x,y,z)
    dirty[key(x,y,z)].removed=true
end

local function taken(name,except)
    for k,r in pairs(catalog.routers) do
        if k~=except and r.name:lower()==name:lower() then return true end
    end
end

local function read(p)
    local id=block.get(p.x,p.y,p.z)
    if chassis.style(id) then
        p.kind="computer"
    elseif id==block.index("peka:net_cable") then p.kind="cable"
    elseif id==block.index("peka:router") then p.kind="router" end
    local old=nodes[p.key]
    if p.removed or (id~=-1 and p.kind~="router" and catalog.routers[p.key]) then forget(p.key) end
    if p.kind=="router" and not readError and not catalog.routers[p.key] then
        local name
        repeat
            catalog.serial=catalog.serial+1
            name="Peka-"..catalog.serial
        until not taken(name)
        catalog.routers[p.key]={name=name,password="",id=newId(),internet=false}
        modified=true
    elseif not p.removed and ((old and old.kind==p.kind) or (not old and not p.kind)) then return false end
    nodes[p.key]=p.kind and p or nil
    return true
end

local function connect()
    lan:connect(Wires.trace(nodes),catalog.routers)
    revision=-1
end

local function sync(x,y,z)
    if not next(dirty) and (not x or nodes[key(x,y,z)]) then return end
    loadCatalog()
    local pending=dirty
    dirty={}
    if not contacts(nodes,pending,read,x,y,z) then return end
    connect()
    for _,p in pairs(nodes) do
        if p.kind=="cable" then
            local shape,rotation=Panels.cable(nodes,p)
            if block.get_variant(p.x,p.y,p.z)~=shape then block.set_variant(p.x,p.y,p.z,shape) end
            if block.get_rotation(p.x,p.y,p.z)~=rotation then block.set_rotation(p.x,p.y,p.z,rotation) end
        end
    end
end

M.sync=sync

function M.save()
    sync()
    if readError then return nil,readError end
    if not modified then return true end
    local ok=pcall(function()
        local bytes=json.tostring(catalog,true)
        assert(#bytes<=4194304)
        publication.write(path,bytes)
    end)
    if ok then modified,saveError=nil,nil return true end
    if not saveError then
        saveError="Не удалось сохранить список сетей Wi-Fi"
        print("Peka",saveError)
    end
    return nil,saveError
end

function M.configure(k,name,password,internet)
    sync()
    if readError then return nil,readError end
    local r=catalog and catalog.routers[k]
    if not r or not nodes[k] then return nil,"Роутер недоступен" end
    name=name:match("^%s*(.-)%s*$")
    if name=="" or not validField(name,31) then return nil,"Имя сети должно занимать от 1 до 31 байта" end
    if taken(name,k) then return nil,"Это имя сети уже занято" end
    if not validField(password,32) then return nil,"Пароль должен занимать до 32 байт" end
    internet=internet==true
    local changed=r.name~=name or r.password~=password
    if not changed and r.internet==internet then return M.save() end
    local serial=catalog.serial
    if changed then catalog.serial=serial+1 end
    catalog.routers[k]={name=name,password=password,internet=internet,id=changed and newId() or r.id}
    modified=true
    local ok,reason=M.save()
    if not ok then
        catalog.routers[k],catalog.serial=r,serial
        return nil,reason
    end
    if changed or not internet then bridge.gate:revoke(k,nil,bridge.active) end
    connect()
    return true
end

function M.attach(pc)
    local box=pc.box
    sync(box.x,box.y,box.z)
    revision=-1
    return lan:attach(pc,box.key,box.inv)
end

function M.tick()
    sync()
    bridge:tick()
    if viewer and time.precise_time()>=refreshAt then
        refreshAt=time.precise_time()+.25
        viewer()
    end
    if revision==bridge.gate.revision+lan.revision then return end
    revision=bridge.gate.revision+lan.revision
    for k,r in pairs(catalog and catalog.routers or {}) do
        local p=nodes[k]
        if p then
            local line=lan.links[k]
            local state=line.count>0 and 1 or 0
            if line.multiple or bridge.gate:view(k) then state=2
            elseif state==0 then
                for _,n in pairs(lan.nodes) do
                    if n.wifi and n.wifi.id==r.id then state=1 break end
                end
            end
            if block.get_variant(p.x,p.y,p.z)~=state then block.set_variant(p.x,p.y,p.z,state) end
        end
    end
end

function M.view(k,index)
    sync()
    if readError and nodes[k] and nodes[k].kind=="router" then
        return {error=readError,name="",password="",peers={},ports=0,count=0,total=0}
    end
    local r=catalog and catalog.routers[k]
    if not r or not nodes[k] then return end
    local line=lan.links[k]
    local first,count,grant,total=bridge.gate:view(k,index)
    local peers={}
    for _,n in pairs(lan.nodes) do
        if n.line==line then peers[#peers+1]=n end
    end
    table.sort(peers,function(a,b) return a.id<b.id end)
    return {name=r.name,password=r.password,internet=r.internet,multiple=line.multiple,online=bridge:available(),error=saveError,
        peers=peers,ports=line.count,request=first,count=count,grant=grant,total=total}
end

function M.request(pc)
    local n=pc and pc.nic
    if n and n.gateway then
        for _,q in ipairs(bridge.gate.pending) do
            if q.pc==n.key and q.gateway==n.gateway then return q end
        end
    end
end

-- И за монитором, и на роутере игрок видит адрес из проверенного запроса
function M.describe(doc,q)
    doc.source.text=q.name.."    "..q.ip
    doc.direction.text=(q.incoming and "Входящий " or "Исходящий ")..q.protocol
    doc.target.text=q.incoming and "Все сетевые интерфейсы компьютера" or q.host:sub(1,36)
    doc.details.text=q.host:sub(37)..(#q.host>36 and "    " or "").."Порт "..q.port
    doc.warning.color=q.incoming and {255,202,141,255} or {192,193,182,255}
    doc.warning.text=q.incoming and "До выхода из мира к ПК смогут подключаться извне"
        or "Доступ для этого ПК до выхода из мира"
end

function M.decide(k,id,allow)
    sync()
    if catalog and catalog.routers[k] then return bridge.gate:decide(k,id,allow,time.precise_time()) end
end

function M.revoke(k,id)
    if id then bridge.gate:revoke(k,id,bridge.active) end
end

return M
