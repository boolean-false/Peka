-- Проекция индексированных выпуклых многоугольников. Общие рёбра хранятся
-- один раз. Для отсечённых рёбер пересечение рассчитываем в порядке обхода
local Float=require("vm.float")
local mem=require("machine.raster_memory")
local word,range,overlap=mem.word,mem.range,mem.overlap
local put=mem.put
local f,bits=Float.round,Float.bits
local abs,min,max,ceil,floor=math.abs,math.min,math.max,math.ceil,math.floor
local band,shr=bit.band,bit.rshift

local function read(m,p)
    return Float.value(word(m,p))
end

local function vec(m,p)
    return read(m,p),read(m,p+4),read(m,p+8)
end

local function valid(x,y,z)
    return abs(x)<=1e8 and abs(y)<=1e8 and abs(z)<=1e8
end

local function dot(c,i,x,y,z)
    return f(f(f(x*c[i])+f(y*c[i+1]))+f(z*c[i+2]))
end

local function project(c,x,y,z)
    x,y,z=f(x-c[1]),f(y-c[2]),f(z-c[3])
    local iz=f(1/max(c[17],dot(c,10,x,y,z)))
    local u=f(c[13]+f(f(c[15]*iz)*dot(c,4,x,y,z)))
    local v=f(c[14]-f(f(c[16]*iz)*dot(c,7,x,y,z)))
    return min(c.right-.5,max(c.left-.5,u)),min(c.bottom-.5,max(c.top-.5,v)),iz
end

-- Привязка к первой пересечённой строке и стабильный порядок при совпадении x
local function edge(c,layer,u,v,z,u2,v2,z2)
    local top,bottom=ceil(v),ceil(v2)
    if top==bottom then return 0 end
    local leading=top>bottom
    if leading then top,bottom,u,v,u2,v2=bottom,top,u2,v2,u,v end
    local n=c.n+1
    if n>c.limit then return -1 end
    local slope=f(f(u2-u)/f(v2-v))
    local start=f(u+f(f(top-v)*slope))
    local x=floor(f(start*1048576+1048575))
    x=max(c.left*1048576+524287,min(c.right*1048576+524287,x))
    local step=bottom==top+1 and 0 or slope*1048576
    if not (abs(step)<2147483648) then return -1 end
    local a,b=0,c.head[top]
    local test=leading and x or x+1
    while b~=0 and c.x[b]<test do
        c.work=c.work+1
        if c.work>65536 then return -1 end
        a,b=b,c.next[b]
    end
    if a==0 then c.head[top]=n else c.next[a]=n end
    c.n,c.next[n],c.x[n],c.step[n],c.last[n]=n,b,x,step<0 and ceil(step) or floor(step),bottom-1
    c.close[n],c.open[n],c.near[n]=leading and 0 or layer,leading and layer or 0,max(z,z2)
    return n
end

-- Плоскости идут слева, справа, сверху, снизу. Левое пересечение закрывает
-- контур, правое уточняет ближайшую глубину при выборе детализации
local function clip(c,mask,layer,x,y,z,a,b,d)
    local cut=false
    for j=0,3 do
        if band(mask,2^j)~=0 then
            local i=18+j*4
            local u=f(dot(c,i,x,y,z)-c[i+3])
            local v=f(dot(c,i,a,b,d)-c[i+3])
            if u<0 or v<0 then
                if u<0 and v<0 then return 0,cut end
                local k=f(u/f(u-v))
                local p,q,r=f(x+f(k*f(a-x))),f(y+f(k*f(b-y))),f(z+f(k*f(d-z)))
                cut=true
                if u<0 then x,y,z=p,q,r else a,b,d=p,q,r end
                if j<2 then
                    local t=j*6+(u<0 and 4 or 1)
                    c.cut[t],c.cut[t+1],c.cut[t+2]=p,q,r
                end
            end
        end
    end
    local u,v,w=project(c,x,y,z)
    local u2,v2,w2=project(c,a,b,d)
    c.nearest=max(c.nearest,w,w2)
    if layer==0 then return 0,true end
    return edge(c,layer,u,v,w,u2,v2,w2),cut
end

local function polygon(c,m,p,i,size)
    local ptr,n,mask,plane=word(m,p),word(m,p+4),word(m,p+8),word(m,p+12)
    if n<3 or n>256 or mask<0 or mask>15 or not range(ptr,n*4,size) or not range(plane,16,size) then return false end
    c.work=c.work+12*n+12
    if c.work>65536 then return false end
    local x,y,z=vec(m,plane)
    local dist=read(m,plane+12)
    if not valid(x,y,z) or not (abs(dist)<=1e8) then return false end
    local inv=f(1/f(dist-dot(c,1,x,y,z)))
    if not (abs(inv)<1e10) then return false end
    local dx=f(f(dot(c,4,x,y,z)*c.ix)*inv)
    local dy=f(f(-dot(c,7,x,y,z)*c.iy)*inv)
    c.z[i],c.dx[i],c.dy[i]=f(f(f(dot(c,10,x,y,z)*inv)-f(c[13]*dx))-f(c[14]*dy)),dx,dy
    local cut=c.cut
    cut[1],cut[4],cut[7],cut[10]=nil,nil,nil,nil
    c.nearest=0
    local layer=i+1
    for j=0,n-1 do
        local index=word(m,ptr+4*j)
        local id=abs(index)
        if id>=c.npairs then return false end
        local slot=band(id,4095)+1
        local key=c.generation+id
        if c.seen[slot]==key then
            local e=c.saved[slot]
            if e>0 then
                if c.close[e]==0 then c.close[e]=layer
                elseif c.open[e]==0 then c.open[e]=layer
                else return false end
                c.nearest=max(c.nearest,c.near[e])
            end
        else
            local pair=word(m,c.pairs+c.stride*id)
            local a,b=band(pair,65535),shr(pair,16)
            if a>=c.nv or b>=c.nv then return false end
            if index<0 then a,b=b,a end
            local x0,y0,z0=vec(m,c.vertices+a*12)
            local x1,y1,z1=vec(m,c.vertices+b*12)
            if not valid(x0,y0,z0) or not valid(x1,y1,z1) then return false end
            local e,clipped=clip(c,mask,layer,x0,y0,z0,x1,y1,z1)
            if e<0 then return false end
            if not clipped then c.seen[slot],c.saved[slot]=key,e end
        end
    end
    if cut[1] and cut[4] and clip(c,band(mask,14),layer,cut[1],cut[2],cut[3],cut[4],cut[5],cut[6])<0 then return false end
    if cut[7] and cut[10] then clip(c,band(mask,12),0,cut[7],cut[8],cut[9],cut[10],cut[11],cut[12]) end
    c.depth[i]=c.nearest
    return true
end

-- Ветвления зависят от геометрии. Проекцию точек и запись оставляем LuaJIT
if jit and jit.off then jit.off(polygon) jit.off(clip) jit.off(edge) end

return function(q,m,size)
    local p=q.list
    if q.count~=0 or not range(p,188,size) then return -2,0 end
    local vertices,nv,pairs,np,stride=word(m,p),word(m,p+4),word(m,p+8),word(m,p+12),word(m,p+16)
    local faces,n,base,limit,out=word(m,p+20),word(m,p+24),word(m,p+28),word(m,p+32),word(m,p+36)
    local left,top,right,bottom=word(m,p+40),word(m,p+44),word(m,p+48),word(m,p+52)
    if nv<1 or nv>65536 or np<1 or np>131072 or stride<4 or stride>128 or
        n<1 or n>1022 or limit<1 or limit>2048 or left<0 or left>=right or top<0 or top>=bottom or
        right>q.w or bottom>q.h or not range(vertices,nv*12,size) or not range(pairs,np*stride,size)
        or not range(faces,n*16,size) or not range(base,limit*20,size) or not range(out,n*16,size)
        or overlap(base,limit*20,out,n*16) then return -2,0 end
    local c=q.project
    if not c then
        c={x={},step={},last={},close={},open={},near={},head={},next={},seen={},saved={},
            z={},dx={},dy={},depth={},cut={},generation=0}
        q.project=c
    end
    for i=1,33 do
        local v=read(m,p+52+i*4)
        if not (abs(v)<=1e8) then return -2,0 end
        c[i]=v
    end
    if c[15]<.001 or c[16]<.001 or c[17]<.000001 then return -2,0 end
    c.vertices,c.nv,c.pairs,c.npairs,c.stride=vertices,nv,pairs,np,stride
    c.ix,c.iy=f(1/c[15]),f(1/c[16])
    c.left,c.top,c.right,c.bottom=left,top,right,bottom
    c.n,c.limit,c.work,c.generation=0,limit,0,c.generation+131072
    for y=top,bottom-1 do c.head[y]=0 end
    local checkpoint=0
    for i=1,n do
        if c.work-checkpoint>=2048 then
            checkpoint=c.work
            coroutine.yield(nil,checkpoint)
        end
        if not polygon(c,m,faces+16*(i-1),i,size) then return -2,c.work end
    end
    for i=1,n do
        if i%128==0 then coroutine.yield(nil,c.work+i*4) end
        local a=out+16*(i-1)
        put(m,a,bits(c.z[i]))
        put(m,a+4,bits(c.dx[i]))
        put(m,a+8,bits(c.dy[i]))
        put(m,a+12,bits(c.depth[i]))
    end
    for y=top,bottom-1 do
        local i=c.head[y]
        while i~=0 do
            put(m,base,c.x[i])
            put(m,base+4,c.step[i])
            put(m,base+8,y)
            put(m,base+12,c.last[i])
            put(m,base+16,c.close[i]+65536*c.open[i])
            base,i=base+20,c.next[i]
        end
    end
    return c.n,c.work+n*4+c.n*4
end
