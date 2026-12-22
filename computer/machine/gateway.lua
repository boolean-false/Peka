-- Разрешения принадлежат игроку. Гость не задаёт вид запроса и его подпись раздельно
local G={}
G.__index=G
local methods={GET=true,HEAD=true,POST=true,PUT=true,PATCH=true,DELETE=true,OPTIONS=true}
local forbidden={host=true,["content-length"]=true,["transfer-encoding"]=true,
    connection=true,upgrade=true,["proxy-authorization"]=true,["proxy-connection"]=true}

local function hostname(name)
    if #name==0 or #name>63 or name:find("[^a-zA-Z0-9.%-]") or name:find("%.%.") or
       name:sub(1,1)=="." or name:sub(-1)=="." then return end
    name=name:lower()
    local numeric,count=true,0
    for part in name:gmatch("[^.]+") do
        if part:sub(1,1)=="-" or part:sub(-1)=="-" or part:match("^0x%x+$") then return end
        count=count+1
        if not part:match("^%d+$") then numeric=false end
    end
    if numeric then
        if count~=4 then return end
        for part in name:gmatch("[^.]+") do
            if part:match("^0%d") or tonumber(part)>255 then return end
        end
    end
    return name
end

local function http(data,timeout)
    if timeout>60000 then return end
    local method,url,fields,start=data:match("^([^%z]+)%z([^%z]+)%z([^%z]*)%z()")
    if not method or not methods[method] or #url>4096 or #fields>8192 or url:find("[%c%s\\]") then return end
    local scheme,authority,path=url:match("^(https?)://([^/?#]+)(.*)$")
    if not scheme then return end
    local name,port=authority:match("^([^:]+):(%d+)$")
    local host=hostname(name or authority)
    if not host then return end
    port=port and tonumber(port) or (scheme=="https" and 443 or 80)
    if port<1 or port>65535 then return end
    local headers={}
    for line in (fields.."\n"):gmatch("([^\n]*)\n") do
        line=line:gsub("\r$","")
        if #line>0 then
            local field=line:match("^([a-zA-Z0-9%-]+):")
            if not field or forbidden[field:lower()] or line:find("[%c]") or #headers>=64 then return end
            headers[#headers+1]=line
        end
    end
    local body=data:sub(start)
    if (method=="GET" or method=="HEAD") and #body>0 then return end
    return {protocol=scheme:upper(),kind="http",host=host,port=port,
        url=scheme.."://"..host..":"..port..path,method=method,headers=headers,body=body,
        timeout=timeout==0 and 15000 or timeout}
end

function G.parse(op,port,data)
    if op==20 then return http(data,port) end
    if op<16 or op>19 or port<1 or port>65535 then return end
    local incoming=op>=18
    if incoming and #data>0 then return end
    local host=incoming and "0.0.0.0" or hostname(data)
    if not host then return end
    local tcp=op==16 or op==18
    return {protocol=tcp and "TCP" or "UDP",kind=tcp and (incoming and "listen" or "tcp") or "udp",
        host=host,port=port,incoming=incoming}
end

function G.new()
    return setmetatable({pending={},grants={},allowed={},counter=0,revision=0},G)
end

function G:authorize(s,req,now)
    local n=s.nic
    local key=table.concat({n.key,n.id,n.gateway,req.incoming and "in" or "out",req.protocol,req.host,req.port},"|")
    s.gateway,s.permission=n.gateway,key
    if self.allowed[key] then return true end
    local count=0
    for _,q in ipairs(self.pending) do
        if q.key==key then q.sockets[s]=true s.approval=q return false end
        if q.pc==n.key then count=count+1 end
    end
    if count>=4 or #self.pending>=32 or #self.grants>=128 then return nil,-24 end
    self.counter=self.counter+1
    self.revision=self.revision+1
    local q={key=key,id=self.counter,gateway=n.gateway,pc=n.key,ip=n.ip,name=n.name,host=req.host,port=req.port,
        incoming=req.incoming,protocol=req.protocol,expires=now+120,sockets={[s]=true}}
    self.pending[#self.pending+1]=q
    s.approval=q
    return false
end

function G:cancel(s)
    local q=s.approval
    if not q then return end
    s.approval=nil
    q.sockets[s]=nil
    if not next(q.sockets) then
        self.revision=self.revision+1
        for i,v in ipairs(self.pending) do
            if v==q then table.remove(self.pending,i) break end
        end
    end
end

function G:view(key,index)
    local first,count,grants=nil,0,{}
    for _,q in ipairs(self.pending) do
        if q.gateway==key then first=first or q count=count+1 end
    end
    for _,q in ipairs(self.grants) do
        if q.gateway==key then grants[#grants+1]=q end
    end
    return first,count,grants[index or 1] or grants[1],#grants
end

function G:decide(key,id,yes,now)
    for i,q in ipairs(self.pending) do
        if q.gateway==key and q.id==id then
            self.revision=self.revision+1
            table.remove(self.pending,i)
            local expired=now>=q.expires
            if yes and not expired and #self.grants<128 then
                self.allowed[q.key]=q
                self.grants[#self.grants+1]=q
            end
            local sockets=q.sockets
            q.sockets=nil
            for s in pairs(sockets) do
                s.approval=nil
                if self.allowed[q.key] then s.remote:start(s)
                else s:fail(expired and -110 or -13) end
            end
            return true
        end
    end
    return false
end

function G:revoke(key,id,active)
    -- После смены сети нельзя подтвердить оставшийся на экране старый запрос
    if not id then
        for s in pairs(active) do
            if s.gateway==key and s.approval then s:fail(-13) end
        end
    end
    for i=#self.grants,1,-1 do
        local q=self.grants[i]
        if q.gateway==key and (not id or id==q.id) then
            self.revision=self.revision+1
            self.allowed[q.key]=nil
            table.remove(self.grants,i)
            for s in pairs(active) do
                if s.permission==q.key then s:fail(-13) end
            end
        end
    end
end

return G
