-- Один коммутируемый мир. Поток никогда не блокирует исполнение другой машины
local Lan={}
Lan.__index=Lan
local Nic={}
Nic.__index=Nic
local Socket={}
Socket.__index=Socket
local MAX_FD,MAX_RX,MAX_QUEUE,MAX_PENDING=32,65536,128,8

function Lan.new(bridge)
    return setmetatable({nodes={},links={},addresses={},bridge=bridge,radios={},byId={},revision=0},Lan)
end

-- Номер инвентаря корпуса сохраняется в мире. Не используем 0 и 255 в конце
function Lan:attach(pc,key,id)
    if self.nodes[key] then self.nodes[key]:detach() end
    id=(id-1)%(65536*254)+1
    while self.addresses[id] do id=id%(65536*254)+1 end
    local net=math.floor((id-1)/254)
    local ip=string.format("10.%d.%d.%d",math.floor(net/256),net%256,(id-1)%254+1)
    local nic=setmetatable({wifiRevision=1,id=id,name="pc-"..id,ip=ip,key=key,world=self,pc=pc,
        sockets={},listeners={},udp={},count=0,port=49151,tx=0,rx=0,lost=0},Nic)
    self.nodes[key],pc.nic=nic,nic
    self.addresses[id],self.addresses[ip],self.addresses[nic.name]=nic,nic,nic
    nic:update()
    return nic
end

-- Приоритет у готовой проводной линии. Свободный конец кабеля не мешает Wi-Fi
function Nic:update()
    self.wifiRevision=self.wifiRevision%2147483647+1
    local line=self.world.links[self.key]
    local wifi=self.world.byId[self.selected]
    if not wifi then self.selected=nil end
    local previous=self.line
    self.line,self.flags,self.gateway,self.wifi=nil,0,nil,nil
    if line==false then self.flags=4
    elseif line and line.overload then self.flags=8
    else
        if not line or not (line.router or line.count>=2) then
            self.wifi=wifi
            line=wifi and wifi.line
        end
        if line then
            self.line,self.gateway=line,line.gateway
            self.flags=1+(line.gateway and 2 or 0)+(line.multiple and 16 or 0)+(self.wifi and 64 or 0)
        end
    end
    for _,s in pairs(self.sockets) do
        if s.kind=="udp" and not s.remote then
            if previous and (not self.line or previous.router~=self.line.router) then s:drop() end
            s:wake()
        end
    end
end

local function checkConnections(nic)
    for _,s in pairs(nic.sockets) do
        if s.remote then
            if s.gateway~=nic.gateway then s:fail(-100) end
        elseif s.peer and (not nic.line or nic.line~=s.peer.nic.line) then
            s:fail(-104)
        end
    end
end

-- Радиосеть и проводные порты роутера разделяют одну линию. Для роутера
-- за границей загруженных чанков остаётся только беспроводная часть
function Lan:connect(links,routers)
    self.links,self.radios,self.byId=links,{},{}
    for k,r in pairs(routers or {}) do
        local line=links[k] or {router=k,count=0}
        line.gateway=r.internet and not line.multiple and k or nil
        local radio={name=r.name,password=r.password,id=r.id,line=line}
        self.radios[#self.radios+1]=radio
        self.byId[tostring(r.id)]=radio
    end
    table.sort(self.radios,function(a,b) return a.name<b.name end)
    for _,nic in pairs(self.nodes) do nic:update() end
    for _,nic in pairs(self.nodes) do checkConnections(nic) end
end

function Nic:authorize(name,password)
    for _,r in ipairs(self.world.radios) do
        if r.name==name then
            if r.password~=password then return nil,-13 end
            return tostring(r.id)
        end
    end
    return nil,-2
end

function Nic:associate(id)
    if id and not self.world.byId[id] then return -2 end
    if self.selected==id then return 0 end
    self.selected=id
    self.world.revision=self.world.revision+1
    self:update()
    checkConnections(self)
    return 0
end

function Nic:join(name,password)
    if not name then return self:associate() end
    local id,err=self:authorize(name,password)
    if not id then return err end
    return self:associate(id)
end

function Nic:find(host)
    if not self.line then return nil,-100 end
    if #host>15 then return nil,-113 end
    local addresses=self.world.addresses
    local n=addresses[host] or addresses[host:lower()]
    if n and n.line==self.line then return n end
    return nil,-113
end

function Nic:peers()
    local peers={}
    if self.line then
        for _,n in pairs(self.world.nodes) do
            if n~=self and n.line==self.line then peers[#peers+1]=n end
        end
        table.sort(peers,function(a,b) return a.id<b.id end)
    end
    return peers
end

function Nic:socket(pid,kind)
    if self.count>=MAX_FD then return nil,-24 end
    local pc=self.pc
    local s=setmetatable({owner=pid,nic=self,fd=pc.bus:nextId(),kind=kind,
        bytes=0,queue={},first=1,last=0,host="",port=0},Socket)
    self.sockets[s.fd]=s
    self.count=self.count+1
    return s
end

function Socket:wake()
    if self.watch then
        local pc=self.nic.pc
        if pc.wakeAt then pc.wakeAt=nil else self.nic.interrupt=true end
        self.watch=nil
    end
end

function Socket:drop()
    if self.remote then self.remote:drop(self) end
    if self.kind=="listen" then
        for i=self.first,self.last do self.queue[i]:close(true) end
    end
    self.queue,self.first,self.last,self.bytes={},1,0,0
end

function Socket:fail(code)
    if self.closed or self.error then return end
    self.error=code
    local peer=self.peer
    self.peer=nil
    if peer then peer.peer=nil peer:fail(code) end
    self:drop()
    self:wake()
end

function Socket:close(reset)
    if self.closed then return end
    self.closed=true
    local nic=self.nic
    nic.sockets[self.fd]=nil
    nic.count=nic.count-1
    if nic.udp[self.port]==self then nic.udp[self.port]=nil end
    if nic.listeners[self.port]==self then nic.listeners[self.port]=nil end
    local peer=self.peer
    if peer then
        self.peer,peer.peer=nil,nil
        if reset then peer:fail(-104)
        else peer.eof=true peer:wake() end
    end
    self:drop()
    self:wake()
end

function Nic:release(pid,reset)
    for _,s in pairs(self.sockets) do
        if not pid or s.owner==pid then s:close(reset) end
    end
end

function Nic:detach()
    self.world.revision=self.world.revision+1
    self:release(nil,true)
    local addresses=self.world.addresses
    addresses[self.id],addresses[self.ip],addresses[self.name]=nil,nil,nil
    self.world.nodes[self.key]=nil
    self.pc.nic=nil
end

function Nic:waiting()
    for _,s in pairs(self.sockets) do
        if s.watch then return true end
    end
    return false
end

function Socket:push(value)
    self.last=self.last+1
    self.queue[self.last]=value
    self:wake()
end

function Socket:pop()
    if self.last<self.first then return end
    local item=self.queue[self.first]
    self.queue[self.first]=nil
    self.first=self.first+1
    if self.first>self.last then self.first,self.last=1,0 end
    return item
end

function Socket:room()
    if self.last-self.first+1>=MAX_QUEUE then return 0 end
    return MAX_RX-self.bytes
end

function Socket:packet(host,port,data)
    if self.closed or self.error then return end
    if #data>self:room() or self.last-self.first+1>=MAX_QUEUE or #data>32700 then
        self.nic.lost=self.nic.lost+1
        return
    end
    self:push({host=host,port=port,data=data})
    self.bytes=self.bytes+#data
    self.nic.rx=self.nic.rx+#data
end

function Socket:pending()
    return self.last-self.first+1<MAX_PENDING and not self.error and not self.closed
end

function Socket:accept()
    if self.kind~="listen" then return -22 end
    local s=self:pop()
    if not s then return -11 end
    s.waiting=nil
    if s.error then s:close() return s.error end
    return s.fd
end

function Nic:ephemeral()
    repeat self.port=(self.port-49151)%16384+49152 until not self.udp[self.port] and not self.listeners[self.port]
    return self.port
end

function Nic:bind(pid,kind,port)
    if port>65535 or (port==0 and kind=="listen") then return -22 end
    if port==0 then port=self:ephemeral() end
    local ports=kind=="listen" and self.listeners or self.udp
    if ports[port] then return -98 end
    local s,err=self:socket(pid,kind)
    if not s then return err end
    s.host,s.port=self.ip,port
    ports[port]=s
    return s.fd
end

function Nic:dial(pid,host,port)
    if port==0 or port>65535 then return -22 end
    local dst,err=self:find(host)
    if not dst then return err end
    local listener=dst.listeners[port]
    if not listener or not listener:pending() then return -111 end
    local a,rc=self:socket(pid,"tcp")
    if not a then return rc end
    local b=dst:socket(listener.owner,"tcp")
    if not b then a:close() return -111 end
    a.host,a.port,a.peer=dst.ip,port,b
    b.host,b.port,b.peer,b.waiting=self.ip,self:ephemeral(),a,true
    listener:push(b)
    return a.fd
end

-- Только номера сокетов. Отключённый ПК не должен удерживаться в памяти
local function sent(nic,dst,target,fd)
    local q=nic.recent
    if not q then q={} nic.recent=q end
    local entry
    for i=1,#q do
        if q[i].id==dst.id then entry=q[i] break end
    end
    if not entry then
        if #q==MAX_FD then table.remove(q,1) end
        entry={id=dst.id}
        q[#q+1]=entry
    end
    entry.port,entry.receiver,entry.fd=target.port,target.fd,fd
    entry.expires=nic.pc:seconds()+1
end

function Socket:sendto(host,port,data)
    if self.kind~="udp" or port==0 or port>65535 or #data>32700 then return -22 end
    local nic=self.nic
    if self.remote then return self.remote:sendto(self,host,port,data) end
    if not nic.line then return -100 end
    if host=="255.255.255.255" then
        for _,dst in pairs(nic.world.nodes) do
            if dst~=nic and dst.line==nic.line and dst.udp[port] then dst.udp[port]:packet(nic.ip,self.port,data) end
        end
    else
        local dst,err=nic:find(host)
        if not dst then return err end
        local target=dst.udp[port]
        if target then
            target:packet(nic.ip,self.port,data)
            if dst~=nic and nic.pc.clock then sent(nic,dst,target,self.fd) end
        end
    end
    nic.tx=nic.tx+#data
    return #data
end

-- Сосед, ожидающий очередной пакет, может сам обслуживать ещё одного клиента
function Nic:partner(exclude)
    local q=self.recent
    if not q then return end
    local now,idle=self.pc:seconds()
    for _=1,#q do
        local i=(self.turn or 0)%#q+1
        local e=q[i]
        local dst=self.world.addresses[e.id]
        local target=dst and dst.udp[e.port]
        if not self.line or now>=e.expires or not self.sockets[e.fd] or
            not target or target.fd~=e.receiver or dst.line~=self.line then
            table.remove(q,i)
            self.turn=i-1
        else
            self.turn=i
            local p=dst.pc
            if p.queued and p~=exclude then
                if not p.wakeAt or p:seconds()>=p.wakeAt then return p end
                idle=p
            end
        end
    end
    if #q==0 then self.recent,self.turn=nil,nil end
    return idle
end

function Socket:write(data)
    if self.remote then return self.remote:write(self,data) end
    if self.kind~="tcp" then return -22 end
    local peer=self.peer
    if not peer then return -32 end
    if #data==0 then return 0 end
    local n=math.min(peer:room(),#data)
    if n==0 then return -11 end
    peer:push(data:sub(1,n))
    peer.bytes=peer.bytes+n
    peer.nic.rx=peer.nic.rx+n
    self.nic.tx=self.nic.tx+n
    return n
end

function Socket:read(cap)
    if self.kind=="listen" or (cap==0 and self.kind~="udp") then return -22 end
    if self.kind=="udp" then
        local packet=self:pop()
        if not packet then return -11 end
        self.bytes=self.bytes-#packet.data
        if #packet.data>cap then return -90 end
        return #packet.data,packet.data,packet
    end
    if self.remote then return self.remote:read(self,cap) end
    if self.bytes==0 then return self.eof and 0 or -11 end
    local n,parts=math.min(self.bytes,cap),{}
    local left=n
    while left>0 do
        local data=self.queue[self.first]
        if #data>left then
            self.queue[self.first]=data:sub(left+1)
            parts[#parts+1]=data:sub(1,left)
            break
        end
        parts[#parts+1]=self:pop()
        left=left-#data
    end
    self.bytes=self.bytes-n
    if self.peer then self.peer:wake() end
    return n,table.concat(parts)
end

-- Биты готовности. 1 - данные/EOF/accept, 2 - можно писать, 4 - установлено, 8 - нужна санкция игрока
function Socket:poll(mask,wait)
    if self.error then return self.error end
    local events=4
    if self.remote then events=self.remote:poll(self)
    elseif self.kind=="udp" and self.nic.line or self.peer and self.peer:room()>0 then events=6 end
    if events<0 then return events end
    if self.last>=self.first or self.eof then events=bit.bor(events,1) end
    if self.eof and bit.band(mask,2)~=0 and bit.band(mask,1)==0 then return -32 end
    local ready=bit.band(events,mask)
    self.watch=wait and ready==0 and mask or nil
    return ready
end

return Lan
