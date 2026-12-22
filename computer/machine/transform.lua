-- Матрица 3x4 в порядке строк. Координаты текстуры и атрибуты за пределами
-- d2_fixed_vertex сохраняются. Пока не проверена вся группа, пишем только в кэш
local Float=require("vm.float")
local mem=require("machine.raster_memory")
local word,put,range,overlap=mem.word,mem.put,mem.range,mem.overlap
local round,value=Float.round,Float.value
local abs,min,max,ceil,floor=math.abs,math.min,math.max,math.ceil,math.floor
local function trunc(x) return x<0 and ceil(x) or floor(x) end

local function vector(m,p)
    return value(word(m,p)),value(word(m,p+4)),value(word(m,p+8))
end

local function dot(t,i,x,y,z)
    return round(round(round(t[i]*x)+round(t[i+1]*y))+round(t[i+2]*z))
end

local function transform(q,m,size)
    local p,n=q.list,q.count
    if n<1 or n>2048 or not range(p,100,size) then return -2,0 end
    local points,format,out,stride=word(m,p),word(m,p+4),word(m,p+8),word(m,p+12)
    local normals,count=word(m,p+16),word(m,p+20)
    local packed=format==1
    local bytes=n*(packed and 4 or 12)
    local length=(n-1)*stride+24
    if (not packed and format~=2) or stride<24 or stride>128 or
        not range(out,length,size) or not range(points,bytes,size) or overlap(points,bytes,out,length) or
        count<0 or count>256 or count>0 and (not packed or not range(normals,count*12,size)
            or overlap(out,length,normals,count*12)) then return -2,0 end
    local t=q.transform
    if not t then
        t={x={},y={},z={},light={},stamp={},brightness={},generation=0}
        q.transform=t
    end
    for i=1,18 do
        local v=value(word(m,p+20+4*i))
        if not (abs(v)<=1e8) then return -2,0 end
        t[i]=v
    end
    local ambient=word(m,p+96)
    t.generation=t.generation+1
    for i=1,n do
        if i>1 and i%128==1 then coroutine.yield(nil,(i-1)*24) end
        local x,y,z,light
        if packed then
            x,y,z=m[points],m[points+1],m[points+2]
            local index=m[points+3]
            if count>0 then
                if index>=count then return -2,i*24 end
                if t.stamp[index]~=t.generation then
                    local a,b,c=vector(m,normals+12*index)
                    if not (abs(a)<=1 and abs(b)<=1 and abs(c)<=1) then return -2,i*24 end
                    local l=ambient+trunc(round(max(0,dot(t,15,a,b,c))*t[18]))
                    t.stamp[index],t.brightness[index]=t.generation,max(0,min(2147483647,l))
                end
                light=t.brightness[index]
            end
            points=points+4
        else
            x,y,z=vector(m,points)
            if not (abs(x)<=1e8 and abs(y)<=1e8 and abs(z)<=1e8) then return -2,i*24 end
            points=points+12
        end
        local iz=round(1/round(dot(t,9,x,y,z)+t[12]))
        if not (iz>0 and iz<1) then return -2,i*24 end
        local u=round(round(round(dot(t,1,x,y,z)+t[4])*iz)+t[13])
        local v=round(round(round(dot(t,5,x,y,z)+t[8])*iz)+t[14])
        if abs(u)>2147483647 or abs(v)>2147483647 then return -2,i*24 end
        t.x[i],t.y[i],t.z[i],t.light[i]=trunc(u),trunc(v),floor(iz*2147483648),light or ambient
    end
    for i=1,n do
        if i>1 and i%256==1 then coroutine.yield(nil,n*24+(i-1)*8) end
        put(m,out,t.x[i])
        put(m,out+4,t.y[i])
        put(m,out+16,t.light[i])
        put(m,out+20,t.z[i])
        out=out+stride
    end
    return 0,n*32
end

return transform
