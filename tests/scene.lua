-- Ресурсы тестового города собираются до запуска таймера. Изображение 8 бит на пиксель.
local floor, abs, sin, cos, pi = math.floor,math.abs,math.sin,math.cos,math.pi
local band, shr = bit.band,bit.rshift
local scene = {screen=98304,size=162304}
local map = {
    "1111111111111111",
    "1000000030000301",
    "1033200000022001",
    "1000004000000001",
    "1200004000030001",
    "1021000020000301",
    "1000330000000001",
    "1000000010000201",
    "1000000000000004",
    "1000000000200001",
    "1000220000044001",
    "1000110020000001",
    "1020000000020001",
    "1000000000020001",
    "1000003000000001",
    "1111111111111111",
}

local palette = {
    {{6,8,22},{47,69,105}}, {{8,15,34},{80,140,183}},
    {{17,10,35},{172,87,144}}, {{18,12,29},{232,121,68}},
    {{14,36,64},{93,245,242}}, {{66,25,46},{255,177,73}},
    {{68,21,76},{255,85,161}}, {{86,68,97},{255,238,175}},
    {{21,23,56},{89,75,139}}, {{96,78,141},{241,120,125}},
    {{253,136,108},{255,214,129}}, {{80,60,117},{151,87,132}},
    {{12,18,37},{45,65,112}}, {{16,12,32},{99,54,94}},
    {{32,29,55},{111,115,157}}, {{8,14,30},{180,183,226}},
}

local function mix(a,b,j) return floor(a+(b-a)*j/15+0.5) end
function scene.palette()
    local out={}
    for _,pair in ipairs(palette) do
        for j=0,15 do
            local a,b=pair[1],pair[2]
            out[#out+1]=string.char(mix(a[1],b[1],j),mix(a[2],b[2],j),mix(a[3],b[3],j))
        end
    end
    return table.concat(out)
end

local function noise(x,y)
    local n = sin(17*x+125*y)*78431
    return floor((n-floor(n))*65536)
end

local function sky(x,y)
    local n=noise(x,y)
    local color = 128+floor(31*y/96)
    if n%121==0 and y<44 then color=248+n%8 end
    if (x-204)^2+(y-53)^2<21*21 and (y<51 or y%5<3) then color=175-floor((y-32)/3) end
    local ridge=73+6*sin(0.06*x)+4*sin(0.18*x)+2*sin(0.36*x)
    if y>ridge then color = 179+floor((y-ridge)/4) end
    local col=floor(x/7)
    local line=90-noise(col,31)%18
    if y>line then color=x%7==0 and 192 or 198 end
    return color
end

local function wall(id,x,y)
    local light = 48+id*16
    local n=noise(x,y)
    local color = (id-1)*16+5+n%3
    if id==4 then color=10+n%3 end
    if x==0 or x==63 or y==0 or y==63 then return 1 end
    if x==1 or x==62 then return 14 end
    if y==3 or y==58 then return light+14 end
    if y>6 and y<46 then
        local u,v=x%16,(y-6)%10
        local cell=noise(floor(x/16),floor((y-6)/10)+id)
        if u>1 and u<14 and v>0 and v<9 then
            if u==2 or v==1 then return 0 end
            if u==8 or v==5 then return 4 end
            if cell%5==1 then return light+15-v end
            return 192+(cell%6)+9-v
        end
    end
    if y==48 or y==49 then return 1 end
    if y==50 then return 12 end
    if y>51 and y<57 and x%8<5 then return 2 end
    if y>59 and x%4<=1 then return 3 end
    return color
end

local function asphalt(x,y)
    local n = noise(x,y)
    if x==0 or y==0 then return 0 end
    if x==1 or y==1 then return 14 end
    if x>60 and y%8<4 then return 78 end
    if y>29 and y<33 and x<36 then return 90+n%4 end
    return 5+n%5
end

local function write32(m,offset,value)
    for i=0,3 do m[offset+i]=band(shr(value,8*i),255) end
end

local function direction(phase)
    local yaw=sin(phase*pi/16)*0.63
    return floor(65536*cos(yaw)),floor(65536*sin(yaw)),floor(yaw*80)
end

function scene.memory(allocate)
    local buf=allocate(scene.size)
    buf:fill(1,scene.size,0)
    local m=buf.bytes
    for y,row in ipairs(map) do
        assert(#row==16)
        for x=1,16 do m[(y-1)*16+x-1]=tonumber(row:sub(x,x)) end
    end
    for i=0,31 do
        local dx,dy,offset=direction(i)
        write32(m,256+i*12,dx)
        write32(m,260+i*12,dy)
        write32(m,264+i*12,offset)
    end
    for y=0,63 do
        for x=0,63 do
            for id=1,4 do m[4096*id+y*64+x]=wall(id,x,y) end
            m[20480+y*64+x]=asphalt(x,y)
        end
    end
    for level=0,15 do
        for index=0,255 do
            local lum=index%16
            local shade=level
            if index>=64 and index<128 then shade=math.max(shade,11) end
            m[24576+level*256+index]=index-lum+floor(lum*shade/15)
        end
    end
    for y=0,95 do for x=0,511 do m[32768+y*512+x]=sky(x,y) end end
    return buf
end

local function trunc(x) return x<0 and math.ceil(x) or floor(x) end

-- Независимый расчёт той же проекции. Данные и числа хранятся напрямую в Lua.
function scene.direct(m,phase)
    local dx,dy,offset=direction(phase)
    dx,dy=dx/65536,dy/65536
    local px,py=3.375,8.52
    local out=scene.screen
    for y=0,95 do
        for x=0,319 do
            m[out]=m[32768+y*512+band(x+offset,511)]
            out=out+1
        end
    end
    for y=96,199 do
        local depth=120/(y-95.5)
        local shade=math.min(15,2+floor(24/depth))*256
        local u = trunc((px+(dx+dy)*depth)*65536)
        local v = trunc((py+(dy-dx)*depth)*65536)
        local du,dv=trunc(-dy*(depth*65536/160)),trunc(dx*(depth*65536/160))
        for x=0,319 do
            local sample = 20480+band(shr(u,10),63)+band(shr(v,4),4032)
            m[out]=m[24576+shade+m[sample]]
            out=out+1
            u,v=u+du,v+dv
        end
    end
    for x=0,319 do
        local window=(x+0.5)/160-1
        local rx,ry=dx-window*dy,dy+window*dx
        local sx,sy=rx<0 and -1 or 1,ry<0 and -16 or 16
        local ix,iy=floor(px),floor(py)
        local ax,ay=abs(1/rx),abs(1/ry)
        local tx=(rx<0 and px-ix or 1-(px-ix))*ax
        local ty=(ry<0 and py-iy or 1-(py-iy))*ay
        local address = iy*16+ix
        local distance,side
        repeat
            if tx<ty then
                address,distance,side=address+sx,tx,0
                tx=tx+ax
            else
                address,distance,side=address+sy,ty,1
                ty=ty+ay
            end
        until m[address]~=0
        local hit=side==0 and py+distance*ry or px+distance*rx
        local tile=m[address]*4096+floor(hit*64)%64
        local shade=(math.min(15,4+floor(24/distance))-side*3)*256
        local half=floor(120/distance)
        local dv=floor(2097152/half)
        local v=math.max(0,half-96)*dv
        for y=math.max(0,96-half),math.min(200,96+half)-1 do
            local texel=m[tile+band(shr(v,10),4032)]
            m[scene.screen+y*320+x]=m[24576+shade+texel]
            v=v+dv
        end
    end
end

return scene
