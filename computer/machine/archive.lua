-- Двоичный поток снимка. Границы чтения проверяются до выделения памяти
local Float=require("vm.float")
local Disk=require("machine.sectors")
local A={limit=128*1024*1024}
local Writer,Reader={},{}
Writer.__index,Reader.__index=Writer,Reader
local floor=math.floor

local function word(n)
    assert(n>=0 and n<=4294967295 and n%1==0,"Значение вне u32")
    return string.char(n%256,floor(n/256)%256,floor(n/65536)%256,floor(n/16777216))
end

local function value(s,i)
    local a,b,c,d=s:byte(i,i+3)
    return a+256*b+65536*c+16777216*d
end

function A.sum(s,n,yield)
    local sum=1
    n=n or #s
    for i=1,n,65536 do
        sum=Disk.adler(s,sum,i,math.min(i+65535,n))
        if yield then yield() end
    end
    return sum
end

-- Загрузочные диски используют Adler-32. Для снимков хост может передать
-- встроенную CRC32 с тем же результатом, что и у отдельного Peka Computer
local crcTable={}
local function crc32(s)
    local xor,shr,band=bit.bxor,bit.rshift,bit.band
    if not crcTable[0] then
        for i=0,255 do
            local x=i
            for _=1,8 do x=xor(shr(x,1),band(x,1)==1 and 0xedb88320 or 0) end
            crcTable[i]=x
        end
    end
    local x=-1
    for i=1,#s do x=xor(shr(x,8),crcTable[band(xor(x,s:byte(i)),255)]) end
    return bit.bnot(x)%4294967296
end

function A.writer()
    return setmetatable({parts={},length=0},Writer)
end

function Writer:raw(s)
    self.length=self.length+#s
    assert(self.length<=A.limit-4,"Превышен размер снимка")
    self.parts[#self.parts+1]=s
end

function Writer:u(n) self:raw(word(n)) end
function Writer:bool(b) self:u(b and 1 or 0) end
function Writer:d(n)
    local lo,hi=Float.split(n)
    self:raw(word(lo)..word(hi))
end
function Writer:str(s) self:u(#s) self:raw(s) end

function Writer:finish(checksum)
    local s=table.concat(self.parts)
    self.parts=nil
    return s..word((checksum or crc32)(s))
end

function A.reader(s,yield,checksum)
    assert(type(s)=="string" and #s>=8 and #s<=A.limit,"Неверный размер снимка")
    local length=#s-4
    -- У CRC32 с дописанной суммой в little-endian остаток постоянный
    assert((checksum or crc32)(s)==0x2144df1c,"Нарушена контрольная сумма снимка")
    return setmetatable({s=s,i=1,last=length,yield=yield},Reader)
end

function Reader:raw(n)
    local i=self.i
    assert(n>=0 and i+n<=self.last+1,"Обрыв снимка")
    self.i=i+n
    return self.s:sub(i,i+n-1)
end

function Reader:u(max)
    local i=self.i
    assert(i+3<=self.last,"Обрыв снимка")
    self.i=i+4
    local n=value(self.s,i)
    if max then assert(n<=max,"Поле снимка вне допустимого диапазона") end
    return n
end

function Reader:bool() return self:u(1)==1 end
function Reader:d()
    local lo,hi=self:u(),self:u()
    return Float.join(lo,hi)
end

function Reader:number(min,max)
    local n=self:d()
    assert(n>=(min or 0) and n<=(max or 9007199254740991),"Недопустимое число")
    return n
end

function Reader:str(max) return self:raw(self:u(max)) end
function Reader:finish() assert(self.i==self.last+1,"Лишние данные в снимке") end

-- В каждой области свой словарь. Номер ссылается только на уже прочитанные
-- байты. Для кадра выгоднее короткие полосы по 64 пикселя, для ОЗУ - 4 КиБ.
local block=65536
local blank=string.rep("\0",block)
local middle=blank:sub(1,2048)
local quarter=blank:sub(1,1024)

-- У разреженной страницы данные могут быть с обоих краёв
local function edge(bytes,first)
    if bytes==quarter then return "" end
    local n=64
    while n<1024 do
        if first and bytes:sub(n+1)==quarter:sub(n+1) then break end
        if not first and bytes:sub(1,1024-n)==quarter:sub(n+1) then break end
        n=n*2
    end
    return first and bytes:sub(1,n) or bytes:sub(-n)
end

function Writer:pages(size,read,page)
    page=page or 4096
    local seen,nextId={},4
    local zero=blank:sub(1,page)
    self:u(size)
    for offset=0,size-1,block do
        local length=math.min(block,size-offset)
        local source=read(offset,length)
        if source==blank then
            self:raw(blank:sub(1,4*block/page))
        else
            for start=1,length,page do
                if page==4096 and start+4095<=length and source:sub(start+1024,start+3071)==middle then
                    local first=edge(source:sub(start,start+1023),true)
                    local last=edge(source:sub(start+3072,start+4095),false)
                    if first=="" and last=="" then self:u(0)
                    else self:u(3) self:str(first) self:str(last) end
                else
                    local bytes=source:sub(start,start+page-1)
                    local id=seen[bytes]
                    if bytes==zero then self:u(0)
                    elseif id then self:u(id)
                    elseif #bytes%4==0 and bytes:sub(1,4)==bytes:sub(-4) and bytes==bytes:sub(1,4):rep(#bytes/4) then
                        self:u(1)
                        self:raw(bytes:sub(1,4))
                    else
                        seen[bytes],nextId=nextId,nextId+1
                        self:u(2)
                        self:raw(bytes)
                    end
                end
            end
        end
    end
end

function Reader:pages(size,write,page)
    local literals={}
    page=page or 4096
    assert(self:u()==size,"Изменился объём памяти")
    for offset=0,size-1,page do
        local n=math.min(page,size-offset)
        local kind=self:u()
        if kind==1 then
            assert(n%4==0,"Неверная длина заливки")
            write(offset,self:raw(4):rep(n/4))
        elseif kind==2 then
            local raw=self:raw(n)
            literals[#literals+1]=raw
            write(offset,raw)
        elseif kind==3 then
            assert(n==4096,"Неверная длина страницы")
            local first,last=self:str(1024),self:str(1024)
            if #first>0 then write(offset,first) end
            if #last>0 then write(offset+n-#last,last) end
        elseif kind~=0 then
            local raw=literals[kind-3]
            assert(raw and #raw==n,"Неверная ссылка на страницу")
            write(offset,raw)
        elseif page~=4096 then
            write(offset,blank:sub(1,n))
        end
        if self.yield and offset%block==0 then self.yield() end
    end
end

return A
