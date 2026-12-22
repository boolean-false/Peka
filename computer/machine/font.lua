-- ПЗУ растровых знаков. Один справочник и ограниченный кэш на все ПК хоста
local ranges=require("machine.widths")
local bounded=require("vm.verify").bounded
local floor,band=math.floor,bit.band
local Font={}
Font.__index=Font
local empty=string.rep("\0",32)

local function word(s,i)
    local a,b,c,d=s:byte(i,i+3)
    return a+256*b+65536*c+16777216*d
end

function Font.new(load)
    return setmetatable({source=load,cache={}},Font)
end

local function contains(ranges,c)
    local lo,hi=0,#ranges/2-1
    while lo<=hi do
        local mid=floor((lo+hi)/2)
        if c<ranges[2*mid+1] then hi=mid-1
        elseif c>ranges[2*mid+2] then lo=mid+1
        else return true end
    end
    return false
end

local function lookup(self,c)
    if not self.source then return end
    local data,count=self.data,self.count
    if not data then
        data=assert(self.source(),"Нет шрифта Unicode")
        assert(#data>=9 and data:sub(1,5)=="DFNT2","Неверный формат шрифта")
        count=word(data,6)
        assert(#data==9+count*37,"Неверная длина шрифта")
        self.data,self.count=data,count
    end
    local lo,hi=0,count-1
    while lo<=hi do
        local mid=floor((lo+hi)/2)
        local at=10+mid*37
        local code=word(data,at)
        if c<code then hi=mid-1
        elseif c>code then lo=mid+1
        else return data:byte(at+4),data:sub(at+5,at+36) end
    end
end

-- В шрифте у неактивных точек Брайля есть метки. На графиках нужна чистая сетка
local function braille(c)
    local masks={}
    for i=0,3 do
        local l=i==3 and 64 or 2^i
        local r=i==3 and 128 or 8*l
        local b=(band(c,l)~=0 and 48 or 0)+(band(c,r)~=0 and 6 or 0)
        masks[i+1]=string.char(0,0,b,0,b,0,0,0)
    end
    return table.concat(masks)
end

-- Ширина строки определяется до подстановки глифа. Редкий знак не сдвигает колонки
local function resize(s,from,to)
    local rows={}
    for i=1,32,2 do
        local a,b=s:byte(i,i+1)
        local n=a*256+b
        local v=0
        if from==1 then
            for _=1,8 do v=v*4+floor(n/32768)*3; n=(n*2)%65536 end
        else
            for _=1,8 do v=v*2+(n>=16384 and 1 or 0); n=(n*4)%65536 end
            v=v*256
        end
        rows[#rows+1]=string.char(floor(v/256),v%256)
    end
    return table.concat(rows)
end

function Font:get(c)
    local cache=self.cache
    local slot=c%1024
    local hit=cache[slot]
    if hit and hit.c==c then return hit.width,hit.rows end
    local width=contains(ranges.zero,c) and 0 or contains(ranges.wide,c) and 2 or 1
    local rows
    if c>=0x2800 and c<=0x28ff then rows=braille(c)
    elseif c==0x200d or c==0x200c or c==0xfeff or c>=0x200b and c<=0x200f
        or c>=0x202a and c<=0x202e or c>=0x2060 and c<=0x206f
        or c>=0xfe00 and c<=0xfe0f or c>=0xe0000 and c<=0xe01ef then rows=empty
    else
        local n,s=lookup(self,c)
        if not s and width>0 then n,s=lookup(self,0xfffd) end
        rows=s or empty
        if s and width>0 and n~=width then rows=resize(s,n,width) end
    end
    cache[slot]={c=c,width=width,rows=rows}
    return width,rows
end

function Font:request(cpu,addr)
    if not self.source then return -1 end
    if not bounded(addr,0,cpu.size-36) then return -2 end
    local c=word(cpu:read(addr,4),1)
    if c>0x10ffff or c>=0xd800 and c<0xe000 then return -2 end
    local width,mask=self:get(c)
    cpu:write(addr+4,mask)
    return width
end

return Font
