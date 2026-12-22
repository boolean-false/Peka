-- Переносимый двоичный формат f64. Обе половины помещаются в целую часть числа Lua
local floor,ldexp,frexp=math.floor,math.ldexp,math.frexp
local M={}

function M.split(value)
    if value~=value then return 0,0x7ff80000 end
    local sign=(value<0 or (value==0 and 1/value<0)) and 2147483648 or 0
    local x=math.abs(value)
    if x==math.huge then return 0,sign+0x7ff00000 end
    local frac,exp=frexp(x)
    if x==0 or exp < -1021 then
        exp=0
        frac=ldexp(x,1074)
    else
        exp=exp+1022
        frac=(frac*2-1)*4503599627370496
    end
    return frac%4294967296,sign+exp*1048576+floor(frac/4294967296)
end

function M.join(lo,hi)
    local exp=floor(hi/1048576)%2048
    local frac=hi%1048576*4294967296+lo
    local x
    if exp==2047 then
        if frac~=0 then return 0/0 end
        x=math.huge
    elseif exp==0 then x=ldexp(frac,-1074)
    else x=ldexp(frac+4503599627370496,exp-1075) end
    if hi>=2147483648 then return -x end
    return x
end

-- Весь диапазон проверяет исполнитель до первого обращения
function M.store(m,addr,value)
    local lo,hi=M.split(value)
    for i=0,3 do
        m[addr+i]=lo%256
        m[addr+4+i]=hi%256
        lo,hi=floor(lo/256),floor(hi/256)
    end
end

function M.load(m,addr)
    local lo,hi=0,0
    for i=3,0,-1 do
        lo=lo*256+m[addr+i]
        hi=hi*256+m[addr+4+i]
    end
    return M.join(lo,hi)
end

-- Сдвиг к числу с шагом в один младший бит binary32 даёт округление к чётному
local abs,huge=math.abs,math.huge
local scale,value,base={},{},{}
for i=1,254 do
    local e=i-126
    scale[i]=ldexp(1,24-e)
    value[i]=ldexp(1,e-24)
    base[i]=ldexp(1,e-1)
end
local overflow=ldexp(1,128)-ldexp(1,103)
local log,min,max=math.log,math.min,math.max
local normal,tinyBias=ldexp(1,-126),ldexp(1,-97)
local function magnitude(x)
    -- frexp разрывает трассу LuaJIT. Проверка по точной степени двух
    -- исправляет возможную ошибку логарифма на самой границе
    local i=min(254,max(1,127+floor(log(x)*1.4426950408889634)))
    if x<base[i] then return max(1,i-1) end
    if x>=base[i]*2 then return min(254,i+1) end
    return i
end

function M.round(x)
    local a=abs(x)
    -- При k = a * 2^29 шаг binary64 равен шагу binary32 для a.
    -- 3k и 2k кратны двум таким шагам, поэтому сдвиг не меняет чётность
    -- при округлении середины. Для субнормальных чисел шаг постоянный
    if a>=normal and a<overflow then
        local bias=x*1610612736-x*1073741824
        return (x+bias)-bias
    end
    if x==0 or x~=x then return x end
    if a>=overflow then return x<0 and -huge or huge end
    local bias=tinyBias
    local result=(a+bias)-bias
    return x<0 and -result or result
end

function M.bits(x)
    if x~=x then return 0x7fc00000 end
    local sign=(x<0 or (x==0 and 1/x<0)) and -2147483648 or 0
    local a=abs(x)
    if a==0 then return sign end
    if a>=overflow then return sign+0x7f800000 end
    local e=magnitude(a)
    local mantissa=(a*scale[e]+4503599627370496)-4503599627370496
    return sign+(e-1)*8388608+mantissa
end

local offset={}
for e=0,254 do
    local factor=value[math.max(1,e)]
    value[e],value[e+256]=factor,-factor
    offset[e],offset[e+256]=e==0 and 0 or 8388608,e==0 and 0 or 8388608
end

function M.value(word)
    local e=bit.rshift(word,23)
    local m=bit.band(word,8388607)
    if bit.band(e,255)==255 then
        if m~=0 then return 0/0 end
        return word<0 and -huge or huge
    end
    return (offset[e]+m)*value[e]
end

return M
