-- D2 Graphics. Указатели принадлежат только текущей задаче.
-- Сначала проверяем всю группу, затем рисуем в памяти гостя без копии экрана
local Float=require("vm.float")
local mem=require("machine.raster_memory")
local word,range,overlap=mem.word,mem.range,mem.overlap
local bounded=require("vm.verify").bounded
local round=Float.round
local floor,ceil,min,max=math.floor,math.ceil,math.min,math.max
local band,shr,sar,int=bit.band,bit.rshift,bit.arshift,bit.tobit
local coverage=require("machine.coverage")
local project=require("machine.project")
local triangles=require("machine.triangles")
local transform=require("machine.transform")
local Raster={caps=511}
local blend=mem.blend
local pixels=65536

-- Округление к нулю без смены ветки LuaJIT при переходе через ноль
local function trunc(x) return max(floor(x),min(0,ceil(x))) end

local function start(a,b,c,x,y)
    return round(round(a+round(y*c))+round(x*b))
end

-- Координаты текстуры в 16.16. Интерполяция до восьми пикселей между делениями
local function coord(a,scale,shift,lo,hi)
    local x=round(a*scale)
    if not (x>=-2147483648 and x<2147483648) then return lo end
    return max(lo,min(hi,int(trunc(x)+shift)))
end

local function textured(m,dst,tex,w,h,n,s,t,z,du,dv,dz,offU,offV)
    local mx,my=w*65536-1,h*65536-1
    local iz=round(65536/z)
    local u,v=coord(s,iz,offU,0,mx),coord(t,iz,offV,0,my)
    -- В полном блоке следующая точка на 8 пикселей правее. Умножение
    -- ограниченного входного binary32 на степень двойки здесь точное.
    while n>8 do
        s,t,z=round(s+du*8),round(t+dv*8),round(z+dz*8)
        iz=round(65536/z)
        local un,vn=coord(s,iz,offU,8,mx),coord(t,iz,offV,8,my)
        local us,vs=sar(un-u,3),sar(vn-v,3)
        for i=0,7 do
            m[dst+i]=m[tex+shr(u,16)+shr(v,16)*w]
            u,v=u+us,v+vs
        end
        dst,n,u,v=dst+8,n-8,un,vn
    end
    -- Последняя опорная точка принадлежит самому отрезку
    m[dst]=m[tex+shr(u,16)+shr(v,16)*w]
    if n==1 then return end
    local step=n-1
    iz=round(65536/round(z+round(dz*step)))
    local un=coord(round(s+round(du*step)),iz,offU,8,mx)
    local vn=coord(round(t+round(dv*step)),iz,offV,8,my)
    local us,vs=trunc((un-u)/step),trunc((vn-v)/step)
    for i=1,step do
        u,v=u+us,v+vs
        m[dst+i]=m[tex+shr(u,16)+shr(v,16)*w]
    end
end

local function depth(m,dst,n,z,dz)
    local d=int(trunc(z*2147483648))
    for i=dst,dst+2*n-1,2 do
        m[i]=band(shr(d,16),255)
        m[i+1]=shr(d,24)
        d=int(d+dz)
    end
end

local function spans(q,m,size)
    local p,n,total=q.list,0,0
    if q.count~=0 or p==0 then return -2,0 end
    while p~=0 do
        if not range(p,16,size) or n>=1024 then return -2,n*8 end
        local x,y,len=word(m,p),word(m,p+4),word(m,p+8)
        if len<=0 or x<0 or y<0 or x>q.w-len or y>=q.h or total+len>pixels then return -2,n*8 end
        n,total=n+1,total+len
        q.x[n],q.y[n],q.len[n]=x,y,len
        p=word(m,p+12)
    end
    local dz=int(trunc(q[8]*2147483648))
    for i=1,n do
        local x,y,len=q.x[i],q.y[i],q.len[i]
        local offset=y*q.w+x
        local z=start(q[7],q[8],q[9],x,y)
        if q.color~=0 then
            local u=start(q[1],q[2],q[3],x,y)
            local v=start(q[4],q[5],q[6],x,y)
            textured(m,q.color+offset,q.tex,q.tw,q.th,len,u,v,z,q[2],q[5],q[8],q.s,q.t)
        end
        if q.depth~=0 then depth(m,q.depth+2*offset,len,z,dz) end
    end
    return 0,n*8+total
end

local function scale(q,m,size)
    local n,p=q.count,q.list
    if n<1 or n>128 or q.color==0 or q.depth~=0 or not range(p,n*16,size)
        or overlap(p,n*16,q.color,q.w*q.h) then return -2,0 end
    local total=0
    for a=p,p+16*n-1,16 do
        local x,y,w,h=word(m,a),word(m,a+4),word(m,a+8),word(m,a+12)
        if w<1 or h<1 or w>4096 or h>4096 or x< -4096 or y< -4096 or x>4096 or y>4096 then
            return -2,(a-p)/4
        end
        local visible=max(0,min(q.w,x+w)-max(0,x))*max(0,min(q.h,y+h)-max(0,y))
        total=total+visible
        if total>pixels then return -2,(a-p)/4 end
    end
    for a=p,p+16*n-1,16 do
        local x,y,w,h=word(m,a),word(m,a+4),word(m,a+8),word(m,a+12)
        for j=max(0,y),min(q.h,y+h)-1 do
            local row=q.tex+floor((j-y)*q.th/h)*q.tw
            for i=max(0,x),min(q.w,x+w)-1 do
                local p=row+floor((i-x)*q.tw/w)
                if q.blend then blend(q,m,j*q.w+i,p-q.tex,m[p])
                else m[q.color+j*q.w+i]=m[p] end
            end
        end
    end
    return 0,n*4+total
end

-- Сетка освещённости на повторяющейся текстуре. Интерполяция сначала по
-- вертикали, затем справа налево. Один ряд таблицы на каждые 256 единиц света
local function lightmap(q,m,size,u,v)
    local w,h,b=q.w,q.h,q.count
    local dst,src,lut=q.color,q.tex,q.shades
    local total=w*h
    if dst==0 or q.depth~=0 or total>pixels or (b~=2 and b~=4 and b~=8 and b~=16)
        or w%b~=0 or h%b~=0 or q.tw%b~=0 or q.th%b~=0 or u%b~=0 or v%b~=0
        or not range(lut,16384,size) or overlap(lut,16384,dst,total) then return -2,0 end
    local pitch=w/b+1
    local n=pitch*(h/b+1)
    if not range(q.list,n*4,size) then return -2,0 end
    local grid=q.grid
    if not grid then grid={} q.grid=grid end
    for i=1,n do
        local light=word(m,q.list+4*(i-1))
        if light<0 or light>16383 then return -2,i end
        grid[i]=light
    end
    local last=0
    for top=0,h-1,b do
        if top*w-last>=8192 then
            last=top*w
            coroutine.yield(nil,n+last)
        end
        local row=src+((v+top)%q.th)*q.tw
        local k=top/b*pitch+1
        for x=0,w-1,b do
            local a,c=grid[k],grid[k+1]
            local da,dc=floor((grid[k+pitch]-a)/b),floor((grid[k+pitch+1]-c)/b)
            local read,write=row+(u+x)%q.tw,dst+top*w+x
            for y=1,b do
                local light,delta=c,floor((a-c)/b)
                for j=b-1,0,-1 do
                    m[write+j]=m[lut+band(max(0,light),16128)+m[read+j]]
                    light=light+delta
                end
                a,c,read,write=a+da,c+dc,read+q.tw,write+w
            end
            k=k+1
        end
    end
    return 0,n+total
end

-- Один запрос принадлежит одной задаче. Между частями занята только карта,
-- планировщик мира может передать управление следующему ПК
function Raster.step(pc)
    local job=pc.rasterJob
    local code,work=job.run()
    local delta=math.max(1,work-job.spent)
    job.spent=work
    if code then
        job.cpu:resume(code)
        pc.rasterJob=nil
    end
    return delta
end

local function batch(pc,fn,...)
    pc.rasterJob={cpu=pc.cpu,run=coroutine.wrap(fn),spent=0}
    local code,work=pc.rasterJob.run(...)
    if code then pc.rasterJob=nil else pc.rasterJob.spent=work end
    return code,work
end

local function blendParams(q,m,p,size,area)
    local function valid(addr,n)
        return range(addr,n,size) and not overlap(addr,n,q.color,area)
            and (q.depth==0 or not overlap(addr,n,q.depth,area*2))
    end
    if q.color==0 or not valid(p,16) then return false end
    q.palette,q.lookup,q.mask,q.opacity=word(m,p),word(m,p+4),word(m,p+8),word(m,p+12)
    return q.opacity>=0 and q.opacity<=255 and valid(q.palette,768) and valid(q.lookup,32768)
        and (q.mask==0 or valid(q.mask,q.tw*q.th))
end

function Raster.request(pc,addr)
    if pc.hardware and not pc.hardware.raster then return -1,0 end
    if addr==-1 then return Raster.caps,0 end
    local cpu=pc.cpu
    if not bounded(addr,0,cpu.size-96) then return -2,0 end
    local m,size=cpu.owner.bytes,cpu.size
    if word(m,addr)~=96 or word(m,addr+4)~=1 then return -2,0 end
    local op=word(m,addr+8)
    local q=pc.rasterScratch
    if not q then q={x={},y={},len={}} pc.rasterScratch=q end
    q.w,q.h=word(m,addr+12),word(m,addr+16)
    q.color,q.depth,q.tex=word(m,addr+20),word(m,addr+24),word(m,addr+28)
    q.tw,q.th=word(m,addr+32),word(m,addr+36)
    q.list,q.count=word(m,addr+40),word(m,addr+44)
    if q.w<1 or q.w>640 or q.h<1 or q.h>480 then return -2,0 end
    q.blend=band(op,256)~=0
    if q.blend then
        op=op-256
        if op~=2 and op~=32 and op~=4 then return -2,0 end
    end
    q.shades=word(m,addr+92)
    if q.shades~=0 and op~=32 and op~=128 then return -2,0 end
    if op==64 then
        if q.count>128 then return batch(pc,transform,q,m,size) end
        return transform(q,m,size)
    end
    if op==16 then return batch(pc,project,q,m,size) end
    if op==8 then return batch(pc,coverage,q,m,size) end
    if q.color==0 and q.depth==0 then return -2,0 end
    local area=q.w*q.h
    if q.depth~=0 and not range(q.depth,area*2,size) then return -2,0 end
    if q.color~=0 then
        if q.tw<1 or q.tw>2048 or q.th<1 or q.th>2048 or not range(q.tex,q.tw*q.th,size)
            or not range(q.color,area,size) or overlap(q.color,area,q.tex,q.tw*q.th)
            or q.depth~=0 and (overlap(q.color,area,q.depth,area*2)
                or overlap(q.depth,area*2,q.tex,q.tw*q.th)) then return -2,0 end
    end
    if q.blend and not blendParams(q,m,word(m,addr+84),size,area) then return -2,0 end
    if op==128 then
        local u,v=word(m,addr+84),word(m,addr+88)
        if area>8192 then return batch(pc,lightmap,q,m,size,u,v) end
        return lightmap(q,m,size,u,v)
    end
    if op==2 or op==32 then
        if q.count>32 then return batch(pc,triangles,q,m,size,op) end
        return triangles(q,m,size,op)
    end
    if op==4 then return scale(q,m,size) end
    if op==1 then
        for i=1,9 do
            local f=Float.value(word(m,addr+44+i*4))
            if not (f>=-1e12 and f<=1e12) then return -2,0 end
            q[i]=f
        end
        q.s,q.t=word(m,addr+84),word(m,addr+88)
        return spans(q,m,size)
    end
    return -2,0
end

-- Пакеты с разным устройством данных быстро заполняют общий кэш трасс.
-- Оставляем LuaJIT численные циклы внутри конкретных операций
if jit and jit.off then jit.off(Raster.request) end
return Raster
