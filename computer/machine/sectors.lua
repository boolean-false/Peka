-- Разреженный носитель. Сначала пишем страницы в свободные копии, последним - индекс
local bounded=require("vm.verify").bounded
local Disk={sector=512,limit=32}
Disk.__index=Disk
local pageSize=Disk.sector*Disk.limit
local zero=string.rep("\0",pageSize)
local floor=math.floor

local function u32(n)
    return string.char(n%256,floor(n/256)%256,floor(n/65536)%256,floor(n/16777216)%256)
end

local function number(s,i)
    local a,b,c,d=s:byte(i,i+3)
    return a+256*b+65536*c+16777216*d
end

-- Adler-32 обнаруживает повреждение при неполной записи
function Disk.adler(data,previous,first,last)
    previous=previous or 1
    local a,b=previous%65536,floor(previous/65536)
    for i=first or 1,last or #data do a=a+data:byte(i) b=b+a end
    return a%65521+65536*(b%65521)
end

local function checksum(data)
    return u32(Disk.adler(data))
end

local function read(store,key,length)
    local ok,bytes,err=pcall(store.read,key,length+4)
    if not ok or err then return nil,"io" end
    if bytes==nil then return nil,"missing" end
    if type(bytes)~="string" or #bytes~=length+4 then return nil,"invalid" end
    local body=bytes:sub(1,length)
    if checksum(body)==bytes:sub(-4) then return body end
    return nil,"invalid"
end

local function write(store,key,body)
    local ok,result=pcall(store.write,key,body..checksum(body))
    if not ok or type(result)~="number" then return -6 end
    if result~=0 then return result end
    if read(store,key,#body)~=body then return -6,true end
    return 0
end

-- Два индекса держат текущую и предыдущую версии. После смены индекса
-- можно освободить только страницы, которые не нужны уже ни одному из них.
local function retired(self,old,index,first,last)
    if not old then return end
    local pending={}
    for i=first,last do
        local slot=old:byte(i)
        if slot~=0 and slot~=index:byte(i) then pending[i]=slot end
    end
    self.retired=pending
end

local function publish(self,index,generation,first,last)
    local body="D2S1"..u32(self.sectors)..u32(generation)..index
    local key="h"..(generation%2)
    local status,written=write(self.store,key,body)
    if status~=0 then
        if status==-7 or status==-15 then return status end
        -- Индекс мог попасть на диск до сбоя контрольного чтения. Старые
        -- номера страниц в этом случае уже нельзя использовать для записи.
        local check=read(self.store,key,#body)
        if check~=body or (generation==0 and not written) then
            self.uncertain=true
            return status
        end
    end
    local previous=self.index
    self.index,self.generation=index,generation
    if self.retired and self.store.remove then
        for i,slot in pairs(self.retired) do
            if index:byte(i)~=slot and previous:byte(i)~=slot then
                pcall(self.store.remove,"p"..i.."_"..slot)
            end
        end
    end
    if first then retired(self,previous,index,first,last) end
    return 0
end

local function header(store,sectors,pages,slot)
    local reason
    for _=1,2 do
        local data,err=read(store,"h"..slot,12+pages)
        if data and data:sub(1,4)=="D2S1" and number(data,5)==sectors then
            local gen=number(data,9)
            local index=data:sub(13)
            if gen%2==slot and not index:find("[^%z\1\2\3]") then return index,gen end
        end
        err=err or "invalid"
        if reason and reason~=err then return nil,"io" end
        reason=err
    end
    return nil,reason
end

function Disk.open(store,sectors)
    assert(bounded(sectors,1,262144),"Неверный размер носителя")
    local pages=math.ceil(sectors/Disk.limit)
    local disk=setmetatable({store=store,sectors=sectors,generation=-1},Disk)
    if store.fresh then
        disk.index=string.rep("\0",pages)
        return disk
    end
    local previous,prior
    for i=0,1 do
        local index,gen=header(store,sectors,pages,i)
        if not index then
            if gen=="io" then return nil,-6 end
        elseif gen>disk.generation then
            previous,prior=disk.index,disk.generation
            disk.generation,disk.index=gen,index
        else previous,prior=index,gen end
    end
    if not disk.index then return nil,-6 end
    disk.recovery=not previous or prior~=disk.generation-1
    retired(disk,previous,disk.index,1,pages)
    return disk
end

-- Базовый образ остаётся неизменным. Изменённые страницы живут до закрытия диска
function Disk.memory(base,sectors,readonly)
    assert(type(base)=="string" and #base%Disk.sector==0 and #base<=sectors*Disk.sector,
        "Размер образа не соответствует носителю")
    local pages={}
    return Disk.open({fresh=true,base=base,readonly=readonly,
        read=function(key) return pages[key] end,
        remove=function(key) pages[key]=nil end,
        write=function(key,data) pages[key]=data return 0 end},sectors)
end

local function page(self,i)
    local slot=self.index:byte(i)
    if slot==0 then
        -- Для съёмного образа достаточно последней страницы, в том числе при чтении по сектору
        if self.store.readonly and self.store.readPage then
            if i==self.last then return self.data end
            local data=self.store.readPage((i-1)*pageSize,pageSize)
            if not data or #data>pageSize then return end
            if #data<pageSize then data=data..zero:sub(#data+1) end
            self.last,self.data=i,data
            return data
        end
        local base=self.store.base
        local start=(i-1)*pageSize
        if not base or start>=#base then return zero end
        local data=base:sub(start+1,start+pageSize)
        if #data<pageSize then data=data..zero:sub(#data+1) end
        return data
    end
    if i==self.last then return self.data end
    local body=read(self.store,"p"..i.."_"..slot,pageSize+4)
    if not body or number(body,1)~=i then return end
    self.last,self.data=i,body:sub(5)
    return self.data
end

local function abort(self,index,first,last,status)
    if self.store.remove and not self.uncertain then
        for i=first,last do
            local slot=index:byte(i)
            if slot~=0 and slot~=self.index:byte(i) then pcall(self.store.remove,"p"..i.."_"..slot) end
        end
    end
    return nil,status
end

-- Один запрос меняет не более двух страниц
function Disk:transfer(sector,count,data)
    if not self.store then return nil,-4 end
    if self.uncertain then return nil,-6 end
    if not bounded(count,1,Disk.limit) or not bounded(sector,0,self.sectors-count) then return nil,-2 end
    local left=count*Disk.sector
    if data then
        if type(data)~="string" or #data~=left then return nil,-2 end
        if self.recovery or self.store.readonly then return nil,-5 end
        if self.generation==4294967295 then return nil,-7 end
        if self.generation<0 then
            local status=publish(self,self.index,0)
            if status~=0 then return nil,status end
        end
    end
    local i=floor(sector/Disk.limit)+1
    local first=i
    local offset=(sector%Disk.limit)*Disk.sector
    local index,result,pos=self.index,"",1
    while left>0 do
        local n=math.min(left,pageSize-offset)
        local old=page(self,i)
        if not old then return abort(self,index,first,i-1,-6) end
        if not data then
            result=result..old:sub(offset+1,offset+n)
        else
            local updated=old:sub(1,offset)..data:sub(pos,pos+n-1)..old:sub(offset+n+1)
            if updated~=old then
                -- При третьей записи подряд обе старые копии ещё нужны индексам
                local slot=0
                -- Нулевой индекс открывает исходную страницу, в том числе у заводского HDD
                if updated~=zero or (self.store.base and (i-1)*pageSize<#self.store.base) then
                    slot=1
                    while slot==index:byte(i) or self.retired and self.retired[i]==slot do slot=slot+1 end
                end
                index=index:sub(1,i-1)..string.char(slot)..index:sub(i+1)
                if slot~=0 then
                    local status=write(self.store,"p"..i.."_"..slot,u32(i)..updated)
                    if status~=0 then return abort(self,index,first,i,status) end
                end
            end
        end
        i,offset,pos,left=i+1,0,pos+n,left-n
    end
    if not data then return result end
    if index~=self.index or self.generation==0 then
        local status=publish(self,index,self.generation+1,first,i-1)
        if status~=0 then return abort(self,index,first,i-1,status) end
        self.last,self.data=nil,nil
    end
    return true
end

function Disk:close()
    if self.store and self.store.close then self.store.close() end
    self.store,self.last,self.data=nil,nil,nil
end

return Disk
