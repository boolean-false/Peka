-- Порт 37. Версия 1, одно сообщение до 32 КиБ, ответ в том же буфере
local bounded=require("vm.verify").bounded
local Net={}
local function word(s,i)
    local a,b,c,d=s:byte(i,i+3)
    return a+256*b+65536*c+16777216*d
end

local function put(n)
    return string.char(n%256,math.floor(n/256)%256,math.floor(n/65536)%256,math.floor(n/16777216)%256)
end

local function field(s,n)
    return s:sub(1,n-1)..string.rep("\0",math.max(1,n-#s))
end

local function info(n,localNic)
    return put(n.flags+(n==localNic and n.pc.serving and 32 or 0))..put(n.tx)..put(n.rx)..put(n.lost)..field(n.ip,16)..field(n.name,24)
end

local function address(s)
    return put(s.port)..field(s.host,64)
end

function Net.command(nic,pid,op,fd,arg,data,cap)
    if op>=1 and op<=3 then
        if cap<56 then return -22 end
        local n,err=nic
        if op==2 then n=nic:peers()[arg+1]
        elseif op==3 then n,err=nic:find(data) end
        if not n then return err or -2 end
        return 0,info(n,nic)
    end
    if op==24 then
        if cap<36 then return -22 end
        local r=nic.world.radios[arg+1]
        if not r then return -2 end
        local flags=(r.password~="" and 1 or 0)+(nic.selected==tostring(r.id) and 2 or 0)+(nic.wifi==r and 4 or 0)
        return 0,put(flags)..field(r.name,32)
    end
    if op==27 then return nic.wifiRevision end
    if (op==25 or op==26 or op==28) and arg~=0 and arg~=nic.wifiRevision then return -116 end
    if op==25 then
        local name,password=data:match("^([^%z]+)%z([^%z]*)$")
        if not name or #name>31 or #password>32 then return -22 end
        if cap<64 then return -22 end
        local ticket,err=nic:authorize(name,password)
        if not ticket then return err end
        if #ticket>=64 then return -90 end
        return 0,field(ticket,64)
    end
    if op==26 then return nic:associate() end
    if op==28 or op==29 then
        if #data==0 or #data>=64 or data:find("%z") then return -22 end
        if op==29 then return nic.selected==data and 1 or nic.world.byId[data] and 0 or -2 end
        return nic:associate(data)
    end
    if op==4 then return nic:bind(pid,"listen",arg) end
    if op==5 then return nic:dial(pid,data,arg) end
    if op==6 then return nic:bind(pid,"udp",arg) end
    if op==23 then
        local host,start=data:match("^([^%z]+)%z()")
        if not host or #data-start+1>cap then return -22 end
        local other,err=nic:find(host)
        if not other then return err end
        local payload=data:sub(start)
        nic.tx,nic.rx=nic.tx+#payload,nic.rx+#payload
        other.rx,other.tx=other.rx+#payload,other.tx+#payload
        return #payload,payload
    end
    if op>=16 and op<=20 then
        if not nic.gateway then return -101 end
        if not nic.world.bridge then return -38 end
        return nic.world.bridge:request(nic,pid,op,arg,data)
    end
    local s=nic.sockets[fd]
    if not s or s.owner~=pid or s.waiting then return -9 end
    if op==13 then s:close() return 0 end
    if s.error then return s.error end
    if op==14 or op==15 then
        local mask=arg%65536
        if mask<1 or mask>15 then return -22 end
        return s:poll(mask,op==15)
    end
    if s.approval or s.connecting then return -11 end
    if op==7 then return s:accept() end
    if op==8 then return s:write(data) end
    if op==9 then
        local n,bytes=s:read(cap)
        return n,bytes
    end
    if op==10 then
        if #data<68 then return -22 end
        local host=data:sub(5,68):match("^([^%z]+)%z")
        if not host then return -22 end
        return s:sendto(host,word(data,1),data:sub(69))
    end
    if op==11 then
        if cap<68 or s.kind~="udp" then return -22 end
        local n,bytes,packet=s:read(cap-68)
        if n<0 then return n end
        return n,address(packet)..bytes
    end
    if op==12 and cap>=68 then return 0,address(s) end
    if op==21 and s.kind=="http" then return s.status or -11 end
    if op==22 and s.kind=="http" then
        if not s.headers then return -11 end
        if cap<#s.headers then return -90 end
        return #s.headers,s.headers
    end
    return -22
end

function Net.request(pc,arg)
    local cpu=pc.cpu
    if not pc.nic then return -19,32 end
    if not bounded(arg,0,cpu.size-32) then return -22,32 end
    local s=cpu:read(arg,32)
    local version,pid,fd,param,op=word(s,1),word(s,5),word(s,9),word(s,13),word(s,17)
    local addr,len,cap=word(s,21),word(s,25),word(s,29)
    local size=math.max(len,cap)
    if version~=1 or size>32768 or addr>cpu.size-size or (size>0 and addr<arg+32 and addr+size>arg) then
        return -22,32
    end
    local rc,reply=Net.command(pc.nic,pid,op,fd,param,len>0 and cpu:read(addr,len) or "",cap)
    local count=reply and #reply or 0
    if count>cap then return -90,32+len end
    if count>0 then cpu:write(addr,reply) end
    cpu:write(arg+28,put(count))
    return rc,96+len+count
end

return Net
