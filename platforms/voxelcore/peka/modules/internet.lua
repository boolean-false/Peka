-- Единственная точка выхода из игровой сети. Активные соединения живут до закрытия сокета
local Gateway=require("machine.gateway")
local Internet={}
Internet.__index=Internet
local UDP_MAX,HTTP_MAX=16384,1024*1024

function Internet.new(api,clock,enabled)
    return setmetatable({api=api,clock=clock,enabled=enabled,gate=Gateway.new(),
        active={},count=0,requests=0},Internet)
end

function Internet:available()
    if not self.enabled or not self.api or not self.api.is_available then return false end
    local ok,result=pcall(self.api.is_available)
    return ok and result
end

function Internet:track(s,permission)
    self.active[s]=true
    self.count=self.count+1
    s.nic.external=(s.nic.external or 0)+1
    s.remote,s.gateway,s.permission=self,s.nic.gateway,permission
end

-- Ограничения на ПК, не на дескриптор. Открытие нового сокета не даёт новый бюджет
local function credit(nic,now,bytes,check)
    local elapsed=math.max(0,now-(nic.sentAt or now))
    nic.sentAt=now
    nic.credit=math.min(131072,(nic.credit or 131072)+elapsed*524288)
    if nic.credit<bytes then return false end
    if not check then nic.credit=nic.credit-bytes end
    return true
end

function Internet:request(nic,pid,op,param,data)
    if not self:available() then return -38 end
    if self.count>=32 or (nic.external or 0)>=8 then return -24 end
    local req=Gateway.parse(op,param,data)
    if not req then return -22 end
    local now=self.clock()
    if not credit(nic,now,8192+#data) then return -11 end
    local s,err=nic:socket(pid,req.kind)
    if not s then return err end
    self:track(s)
    s.request,s.host,s.port,s.incoming=req,req.host,req.port,req.incoming
    local approved,rc=self.gate:authorize(s,req,now)
    if approved==nil then s:close() return rc end
    if approved then self:start(s) end
    if s.error then s:close() return s.error end
    return s.fd
end

local function close(socket)
    if socket then pcall(socket.close,socket) end
end

function Internet:drop(s)
    if not self.active[s] then return end
    self.gate:cancel(s)
    self.active[s]=nil
    self.count=self.count-1
    s.nic.external=s.nic.external-1
    -- Событие движка может прийти уже в другом мире. Не удерживаем через него память ПК
    if s.ticket then s.ticket.s=nil end
    close(s.socket)
    s.ticket,s.socket,s.request,s.body,s.headers,s.destinations=nil,nil,nil,nil,nil,nil
end

local function bytes(data)
    if type(data)=="string" then return data end
    return Bytearray_as_string(data)
end

local function response(ticket,r)
    local s=ticket.s
    if not s then return end
    local code=tonumber(r.status)
    if not code or code<100 then s:fail(-5) return end
    if r.body and #r.body>HTTP_MAX then s:fail(-90) return end
    local headers=table.concat(r.headers or {},"\n")
    if #headers>32768 then s:fail(-90) return end
    local body=bytes(r.body or "")
    -- При обрыве после заголовков движок ещё может вернуть 200 и неполное тело
    if not ticket.head and code~=204 and code~=304 then
        local expected
        for _,line in ipairs(r.headers or {}) do
            if line:match("^HTTP/") then expected=nil
            else expected=tonumber(line:lower():match("^content%-length:%s*(%d+)%s*$")) or expected end
        end
        if expected and expected~=#body then s:fail(-71) return end
    end
    s.status,s.body,s.headers,s.cursor=code,body,headers,1
    s.nic.rx=s.nic.rx+#body
    s.connecting,s.ticket=nil,nil
    s:wake()
end

local function startHttp(self,s,r)
    if self.requests>=4 then s:fail(-24) return end
    local ticket={s=s,head=r.method=="HEAD"}
    s.ticket=ticket
    s.connecting=self.clock()+r.timeout/1000+1
    local ok=pcall(self.api.request,r.url,{
        method=r.method,headers=r.headers,body=r.body,follow_location=false,verify_ssl=true,timeout_ms=r.timeout,
        on_response=function(reply)
            self.requests=self.requests-1
            if ticket.s and not pcall(response,ticket,reply) then ticket.s:fail(-5) end
        end
    })
    if not ok then s:fail(-5) return end
    self.requests=self.requests+1
    s.nic.tx=s.nic.tx+#r.body
end

local function receiveClient(self,s,client)
    if not s:pending() or self.count>=32 or s.nic.external>=8 then close(client) return end
    local host,port=client:get_address()
    if not host or not port then close(client) return end
    local child=s.nic:socket(s.owner,"tcp")
    if not child then close(client) return end
    self:track(child,s.permission)
    child.socket,child.host,child.port,child.waiting=client,host,port,true
    pcall(client.set_nodelay,client,true)
    s:push(child)
end

local function datagram(s,host,port,data)
    if not s.remote.active[s] then return end
    if s.incoming then
        local now=s.remote.clock()
        local key=host..":"..port
        local count=0
        for other,untilTime in pairs(s.destinations) do
            if untilTime<now then s.destinations[other]=nil else count=count+1 end
        end
        if not s.destinations[key] and count>=64 then s.nic.lost=s.nic.lost+1 return end
        s.destinations[key]=now+60
    end
    s:packet(host,port,bytes(data))
end

local function open(self,s,r)
    if r.kind=="http" then return startHttp(self,s,r) end
    local api=self.api
    local ticket={s=s}
    s.ticket=ticket
    if r.incoming then
        if r.kind=="listen" then
            s.socket=api.tcp_open(r.port,function(client)
                local listener=ticket.s
                if not listener or not pcall(receiveClient,listener.remote,listener,client) then close(client) end
            end)
        else
            s.destinations={}
            s.socket=api.udp_open(r.port,function(host,port,data)
                local owner=ticket.s
                if owner and not pcall(datagram,owner,host,port,data) then owner:fail(-5) end
            end)
        end
        if not s.socket:is_open() then s:fail(-98) return end
        s:wake()
        return
    end
    s.connecting=self.clock()+15
    local function connected()
        local owner=ticket.s
        if not owner then return end
        owner.connecting=nil
        if owner.kind=="tcp" then pcall(owner.socket.set_nodelay,owner.socket,true) end
        owner:wake()
    end
    if r.kind=="udp" then
        s.socket=api.udp_connect(r.host,r.port,function(data)
            local owner=ticket.s
            if owner and not pcall(datagram,owner,owner.host,owner.port,data) then owner:fail(-5) end
        end,connected)
    else
        s.socket=api.tcp_connect(r.host,r.port,connected,function()
            if ticket.s then ticket.s:fail(-111) end
        end)
    end
    if not s.socket then s:fail(-111) end
end

function Internet:start(s)
    if not self.active[s] or s.nic.gateway~=s.gateway or not self.gate.allowed[s.permission] then
        s:fail(-13)
        return
    end
    local r=s.request
    s.request=nil
    if not pcall(open,self,s,r) then s:fail(r.incoming and -98 or -5) end
end

local function inspect(s)
    if s.kind=="listen" then return s.socket:is_open() and 4 or -100 end
    if s.kind=="http" then return 5 end
    if s.kind=="udp" then return s.socket:is_open() and 6 or -100 end
    local available=s.socket:available()
    if available>1048576 then return -90 end
    local connected=s.socket:is_connected()
    if not connected and available==0 then s.eof=true end
    return (connected and 6 or 4)+((available>0 or s.eof) and 1 or 0)
end

function Internet:poll(s)
    if s.approval then return 8 end
    if s.connecting then return 0 end
    local ok,events=pcall(inspect,s)
    if not ok then events=-5 end
    if events<0 then s:fail(events) return events end
    if bit.band(events,2)~=0 and not credit(s.nic,self.clock(),s.writable or 256,true) then
        events=events-2
    end
    return events
end

function Internet:read(s,len)
    if s.kind=="http" then
        local chunk=s.body:sub(s.cursor,s.cursor+len-1)
        s.cursor=s.cursor+#chunk
        return #chunk,chunk
    end
    local rc=self:poll(s)
    if rc<0 then return rc end
    if s.eof then return 0 end
    if bit.band(rc,1)==0 then return -11 end
    local ok,data=pcall(function() return bytes(s.socket:recv(len)) end)
    if not ok then s:fail(-5) return -5 end
    s.nic.rx=s.nic.rx+#data
    return #data,data
end

local function send(s,data,...)
    local ok=pcall(s.socket.send,s.socket,...)
    if not ok then s:fail(-5) return -5 end
    s.nic.tx=s.nic.tx+#data
    return #data
end

function Internet:write(s,data)
    if s.incoming or s.kind=="http" then return -22 end
    if s.kind=="udp" and (#data>UDP_MAX or #data==0) then return -90 end
    local rc=self:poll(s)
    if rc<0 then return rc end
    if bit.band(rc,2)==0 then return s.eof and -32 or -11 end
    if not credit(s.nic,self.clock(),#data+256) then s.writable=#data+256 return -11 end
    s.writable=nil
    return send(s,data,data)
end

function Internet:sendto(s,host,port,data)
    if not s.incoming then
        if s.host~=host or s.port~=port then return -13 end
        return self:write(s,data)
    end
    -- Входящее разрешение даёт право ответить только недавнему отправителю
    local now=self.clock()
    if (s.destinations[host..":"..port] or -1)<now then return -13 end
    if #data>UDP_MAX or #data==0 then return -90 end
    if not credit(s.nic,now,#data+256) then s.writable=#data+256 return -11 end
    s.writable=nil
    return send(s,data,host,port,data)
end

function Internet:tick()
    if not next(self.active) then return end
    local now=self.clock()
    for s in pairs(self.active) do
        if s.approval then
            if now>=s.approval.expires then s:fail(-110) end
        elseif s.connecting then
            if now>=s.connecting then s:fail(-110) end
        elseif s.kind=="tcp" or s.watch then
            local events=self:poll(s)
            if s.watch and (events<0 or bit.band(s.watch,events)~=0 or s.eof) then s:wake() end
        end
    end
end

return Internet
