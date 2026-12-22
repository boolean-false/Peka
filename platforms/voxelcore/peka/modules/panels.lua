-- Проводка пересчитывается только при изменении блоков
local Panels={}
local sides={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}
local peripherals={keyboard=true,speakers=true}

function Panels.key(x,y,z)
    return x.."/"..y.."/"..z
end

local function neighbor(nodes,p,d,k)
    return nodes[Panels.key(p.x+k*d[1],p.y+k*d[2],p.z+k*d[3])]
end

local function project(p,axis)
    return p.x*axis[1]+p.y*axis[2]+p.z*axis[3]
end

local function contact(a,b)
    if a==false or b==false or (a and b and a~=b) then return false end
    return a or b
end

-- Две ветви к одному ПК дают один сигнал. При конфликте источников линия гаснет
local function wires(nodes)
    local buses={}
    for _,start in pairs(nodes) do
        if (start.kind=="cable" or start.kind=="desktop") and not buses[start] then
            local line,queue={},{start}
            buses[start]=line
            local i=1
            while i<=#queue do
                local p=queue[i]
                i=i+1
                for _,d in ipairs(sides) do
                    local n=neighbor(nodes,p,d,1)
                    if n and n.kind=="computer" then line.source=contact(line.source,n)
                    elseif n and not buses[n] and (n.kind=="cable" or
                            (p.kind=="cable" and n.kind=="desktop")) then
                        buses[n]=line
                        queue[#queue+1]=n
                    end
                end
            end
        end
    end
    return buses
end

local function signal(source,buses,p,n)
    if n.kind=="computer" then return contact(source,n) end
    if n.kind=="cable" or (peripherals[p.kind] and n.kind=="desktop") then
        return contact(source,buses[n].source)
    end
    return source
end

local function plane(nodes,buses,first,seen)
    local queue={first}
    local u,v=first.u,first.v
    seen[first]=true
    local minx,miny=project(first,u),project(first,v)
    local maxx,maxy=minx,miny
    local source,anchor=nil,first
    local i=1
    while i<=#queue do
        local p=queue[i]
        i=i+1
        local x,y=project(p,u),project(p,v)
        minx,maxx=math.min(minx,x),math.max(maxx,x)
        miny,maxy=math.min(miny,y),math.max(maxy,y)
        if p.key<anchor.key then anchor=p end
        for _,d in ipairs(sides) do
            local n=neighbor(nodes,p,d,1)
            if n then
                source=signal(source,buses,p,n)
                if n.kind=="monitor" and not seen[n] and n.orientation==first.orientation and
                    d[1]*p.normal[1]+d[2]*p.normal[2]+d[3]*p.normal[3]==0 then
                    seen[n]=true
                    queue[#queue+1]=n
                end
            end
        end
    end
    local w,h=maxx-minx+1,maxy-miny+1
    if w*h~=#queue then return end
    local dx=(minx+maxx)/2-project(first,u)
    local dy=(miny+maxy)/2-project(first,v)
    local center={first.x+0.5,first.y+0.5,first.z+0.5}
    for k=1,3 do center[k]=center[k]+dx*u[k]+dy*v[k] end
    local id=anchor.key..":"..first.orientation..":"..w.."x"..h
    return {id=id,w=w,h=h,cells=queue,center=center,u=u,v=v,normal=first.normal,
            source=source,output=anchor.output or 0}
end

-- Соседние DM 140 остаются независимыми. Через D-Link один DM 140
-- может передать сигнал дальше на кабель или прямо на клавиатуру
local function desktop(p,source)
    return {id="dm:"..p.key..":"..p.orientation,desktop=true,w=1,h=1,cells={p},
        center={p.x+0.5,p.y+0.5,p.z+0.5},u=p.u,v=p.v,normal=p.normal,source=source,output=p.output or 0}
end

function Panels.layout(nodes)
    local seen,buses={},wires(nodes)
    local groups,map,speakers={},{},{}
    for _,p in pairs(nodes) do
        if p.kind=="desktop" then
            local g=desktop(p,buses[p].source)
            groups[#groups+1]=g
            map[p.key]=g
        end
    end
    for _,p in pairs(nodes) do
        if p.kind=="monitor" and not seen[p] then
            local g=plane(nodes,buses,p,seen)
            if g then
                groups[#groups+1]=g
                for _,cell in ipairs(g.cells) do map[cell.key]=g end
            end
        elseif peripherals[p.kind] then
            local source
            for _,d in ipairs(sides) do
                local n=neighbor(nodes,p,d,1)
                if n then source=signal(source,buses,p,n) end
            end
            map[p.key]={kind=p.kind,source=source,output=0}
            if source and p.kind=="speakers" then
                local list=speakers[source.key] or {}
                list[#list+1]=p
                speakers[source.key]=list
            end
        end
    end
    table.sort(groups,function(a,b) return a.id<b.id end)
    return groups,map,speakers
end

-- Смотрим только на четыре блока вплотную к клавиатуре. Оба экрана
-- поворачиваются по горизонтали, у стены подходит любая её ячейка
function Panels.facing(map,x,y,z)
    local k=map[Panels.key(x,y,z)]
    if not k or k.kind~="keyboard" or not k.source then return end
    for _,d in ipairs(sides) do
        if d[2]==0 then
            local g=map[Panels.key(x-d[1],y,z-d[3])]
            if g and g.normal and g.source==k.source and g.normal[1]==d[1] and g.normal[3]==d[3] then
                return g
            end
        end
    end
end

-- Оба провода лежат на столе. Поворот pane сохраняет высоту над поверхностью
local turns={{1,2,3,4,5,6},{6,5,3,4,1,2},{2,1,3,4,6,5},{5,6,3,4,2,1}}
local sockets={}
for y=0,4,4 do
    for variant,mask in ipairs({0,1,3,17,19,51}) do
        for rotation,dirs in ipairs(turns) do
            local id=y
            for i,k in ipairs(dirs) do
                if bit.band(mask,2^(i-1))~=0 then id=id+2^(k-1) end
            end
            sockets[id]={variant-1+(y==4 and 6 or 0),rotation-1}
        end
    end
end

function Panels.cable(nodes,p)
    local mask=0
    for i,d in ipairs(sides) do
        local n=neighbor(nodes,p,d,1)
        -- Нижний контакт рисует блок под проводом
        if i~=4 and n then mask=mask+2^(i-1) end
    end
    if mask==0 and neighbor(nodes,p,sides[4],1) then return 12,0 end
    local shape=sockets[mask]
    return shape[1],shape[2]
end

return Panels
