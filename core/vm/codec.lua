-- Числа little-endian. Код и начальные данные проверяются до выделения ОЗУ
local verify = require("vm.verify")
local isa = require("vm.isa")
local names,ids,magic,limits = isa.names,isa.ids,isa.magic,isa.limits

local char,floor = string.char,math.floor
local function u16(n)
    return char(n%256,floor(n/256))
end
local function u32(n)
    return u16(n%65536)..u16(floor(n/65536)%65536)
end

local float=require("vm.float")
local function float64(value)
    local lo,hi=float.split(value)
    return u32(lo)..u32(hi)
end
local put = {p=u16,f=u16,k=u32,n=float64}

local function header(count,entry,ram,length)
    assert(verify.bounded(count,1,limits.functions),"Число функций вне диапазона")
    assert(verify.bounded(entry,1,count),"Неверная точка входа")
    assert(verify.bounded(ram,1,limits.ram) and length<=ram,"Неверный размер ОЗУ или данных")
end

local function encode(program,options)
    options = options or {}
    local data = options.data or ""
    assert(type(data)=="string","Нужны двоичные данные")
    local entry,ram = options.entry or 1,options.ram or math.max(1,#data)
    local functions=verify.program(program)
    header(#functions,entry,ram,#data)
    assert(#data<=limits.file,"Слишком много данных")
    local parts={magic,u16(#functions),u16(entry),u32(ram),u32(#data),data}
    for _,f in ipairs(functions) do
        parts[#parts+1]=char(f.n,f.params)..f.result..u16(f.len)..f.types
        for _,ins in ipairs(f.code) do
            local op=ins[1]
            local schema=isa.schema[op]
            if ids[op]>isa.lastV3 then parts[1]=isa.magic4
            elseif ids[op]>isa.lastV2 and parts[1]==magic then parts[1]=isa.magic3 end
            parts[#parts+1]=char(ids[op])
            for i=1,#schema do
                local emit=put[schema:sub(i,i)] or char
                parts[#parts+1]=emit(ins[i+1])
            end
        end
    end
    local result=table.concat(parts)
    assert(#result<=limits.file,"Образ D2IR слишком велик")
    return result
end

local function decode(bytes,checkpoint)
    assert(type(bytes)=="string" and #bytes<=limits.file and
        (bytes:sub(1,#magic)==magic or bytes:sub(1,#magic)==isa.magic3 or bytes:sub(1,#magic)==isa.magic4),"Неверный заголовок D2IR")
    local version,needed=bytes:byte(5),2
    local cursor=#magic+1
    local function take(n)
        local pos=cursor
        cursor=cursor+n
        assert(cursor<=#bytes+1,"Неполная программа")
        return pos
    end
    local function byte() return bytes:byte(take(1)) end
    local function word()
        local p=take(2)
        local a,b=bytes:byte(p,p+1)
        return a+b*256
    end
    local function uint()
        local lo=word()
        return lo+word()*65536
    end
    local function double()
        local lo=uint()
        local hi=uint()
        local exp=floor(hi/1048576)%2048
        assert(exp~=2047,"Константа f64 должна быть конечной")
        return float.join(lo,hi)
    end
    local get={p=word,f=word,k=function() return bit.tobit(uint()) end,n=double}
    local functions,total={},0
    local count=word()
    local entry=word()
    local ram=uint()
    local length=uint()
    header(count,entry,ram,length)
    local first=take(length)
    local data=bytes:sub(first,cursor-1)
    for id=1,count do
        local n=byte()
        local params=byte()
        local result=char(byte())
        local len=word()
        total=total+len
        assert(n>=1 and n<=limits.registers and len>=1 and len<=limits.code and total<=limits.total,"Функция вне лимитов")
        local start=take(n)
        local types=bytes:sub(start,cursor-1)
        local code={}
        if checkpoint and id%16==0 then checkpoint("decode") end
        functions[id]={types=types,params=params,result=result,code=code}
        for pc=1,len do
            local op=assert(names[byte()],"Неизвестный код операции")
            local first=ids[op]>isa.lastV3 and 4 or ids[op]>isa.lastV2 and 3 or 2
            assert(version>=first,"Слишком ранняя версия D2IR для "..op)
            if first>needed then needed=first end
            local schema=isa.schema[op]
            local ins={op}
            for j=1,#schema do
                local read=get[schema:sub(j,j)] or byte
                ins[j+1]=read()
            end
            code[pc]=ins
            if checkpoint and pc%64==0 then checkpoint("decode") end
        end
    end
    assert(version==needed,"Неверная версия образа")
    assert(cursor==#bytes+1,"Лишние данные в конце программы")
    return functions,{entry=entry,ram=ram,data=data}
end

return {encode=encode,decode=decode}
