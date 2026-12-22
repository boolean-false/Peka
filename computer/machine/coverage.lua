-- Разбиение экрана на видимые отрезки. Ни один адрес гостя не остаётся
-- рабочим указателем после возврата. До успеха выходные буферы не меняются
local Float=require("vm.float")
local mem=require("machine.raster_memory")
local word,range,overlap=mem.word,mem.range,mem.overlap
local put=mem.put
local band,shr=bit.band,bit.rshift
local floor=math.floor

local function closer(s,a,b,u,y)
    local x=Float.round(u-1048575)/1048576
    local z1=Float.round(s.z[a]+Float.round(y*s.dy[a]))+x*s.dx[a]
    local z2=Float.round(s.z[b]+Float.round(y*s.dy[b]))+x*s.dx[b]
    return z1*.99>=z2 or z1*1.01>=z2 and s.dx[a]>=s.dx[b]
end

local function emit(s,k,x,x2,y,id,base)
    k=k+1
    s.x0[k],s.y[k],s.len[k],s.link[k]=x,y,x2-x,s.head[id]
    s.head[id]=base+(k-1)*16
    return k
end

local function sweep(s,ne,left,top,right,bottom,base,limit,cost)
    local edge,nextRow,n,k=1,1,0,0
    local x,step,first,last=s.x,s.step,s.first,s.last
    local active,merged=s.active,s.merged
    local prev,next,key,state,stamp=s.prev,s.next,s.key,s.state,s.stamp
    local checkpoint=0
    for y=top,bottom-1 do
        if cost-checkpoint>=4096 then
            checkpoint=cost
            coroutine.yield(nil,cost)
        end
        -- Сдвиг и устойчивая сортировка. Новые рёбра идут раньше старых при равенстве x
        local count=0
        for i=1,n do
            local a=active[i]
            if last[a]>=y then
                local u=x[a]+step[a]
                x[a]=u
                count=count+1
                local j=count
                while j>1 and x[active[j-1]]>u do
                    cost=cost+1
                    if cost>131072 then return -1,cost end
                    if cost-checkpoint>=4096 then
                        checkpoint=cost
                        coroutine.yield(nil,cost)
                    end
                    active[j]=active[j-1]
                    j=j-1
                end
                active[j]=a
            end
        end
        while nextRow<=ne and first[nextRow]==y do nextRow=nextRow+1 end
        n=count+nextRow-edge
        if nextRow>edge then
            local i=1
            for j=1,n do
                if edge<nextRow and (i>count or x[edge]<=x[active[i]]) then
                    merged[j]=edge
                    edge=edge+1
                else
                    merged[j]=active[i]
                    i=i+1
                end
            end
            active,merged=merged,active
        end

        local begin=left
        next[1],prev[1]=1,1
        cost=cost+2*n+1
        if cost>131072 then return -1,cost end
        for i=1,n do
            local e=active[i]
            local old=next[1]
            local a=s.close[e]
            if a~=0 then
                if stamp[a]~=y then stamp[a],state[a]=y,0 end
                state[a]=state[a]-1
                if state[a]==0 then next[prev[a]],prev[next[a]]=next[a],prev[a] end
            end
            a=s.open[e]
            if a~=0 then
                if stamp[a]~=y then stamp[a],state[a]=y,0 end
                state[a]=state[a]+1
                if state[a]==1 then
                    local b=next[1]
                    while b~=1 and (key[a]>key[b] or (key[a]==key[b] and
                        not (s.compare[a] and closer(s,a,b,x[e],y)))) do
                        cost=cost+1
                        if cost>131072 then return -1,cost end
                        if cost-checkpoint>=4096 then
                            checkpoint=cost
                            coroutine.yield(nil,cost)
                        end
                        b=next[b]
                    end
                    local before=prev[b]
                    prev[a],next[a],next[before],prev[b]=before,b,a,a
                end
            end
            if old~=next[1] then
                local u=math.max(left,math.min(right,floor(x[e]/1048576)))
                if u>begin then
                    if k>=limit then return -1,cost end
                    k=emit(s,k,begin,u,y,old,base)
                    begin=u
                end
            end
        end
        if begin<right then
            if k>=limit then return -1,cost end
            k=emit(s,k,begin,right,y,next[1],base)
        end
    end
    return k,cost+4*k
end

-- Разный порядок пересечений на каждой строке порождает много боковых трасс
if jit and jit.off then jit.off(sweep) end

return function(q,m,size)
    local p=q.list
    if not range(p,40,size) or q.count~=0 then return -2,0 end
    local edges,ne,layers,n,base,limit=word(m,p),word(m,p+4),word(m,p+8),word(m,p+12),word(m,p+16),word(m,p+20)
    local left,top,right,bottom=word(m,p+24),word(m,p+28),word(m,p+32),word(m,p+36)
    if ne<0 or ne>2048 or n<2 or n>1024 or limit<1 or limit>8192 or
        left<0 or left>=right or top<0 or top>=bottom or right>q.w or bottom>q.h or
        not range(edges,ne*20,size) or not range(layers,n*24,size) or not range(base,limit*16,size) or
        overlap(base,limit*16,layers,n*24) or overlap(base,limit*16,edges,ne*20)
        or overlap(layers,n*24,edges,ne*20) then return -2,0 end
    local s=q.coverage
    if not s then
        s={x={},step={},first={},last={},close={},open={},active={},merged={},
            prev={},next={},key={},compare={},z={},dx={},dy={},stamp={},state={},head={},
            x0={},y={},len={},link={}}
        q.coverage=s
    end
    s.head[1]=0
    for i=2,n-1 do
        local a=layers+i*24
        s.head[i],s.stamp[i],s.key[i],s.compare[i]=0,-1,word(m,a),word(m,a+4)~=0
        local z,dx,dy=Float.value(word(m,a+8)),Float.value(word(m,a+12)),Float.value(word(m,a+16))
        if not (math.abs(z)<=1e12 and math.abs(dx)<=1e12 and math.abs(dy)<=1e12) then return -2,i*4 end
        s.z[i],s.dx[i],s.dy[i]=z,dx,dy
    end
    local work=4*n+4*ne
    for i=1,ne do
        local a=edges+(i-1)*20
        local x,y,last,ids=word(m,a),word(m,a+8),word(m,a+12),word(m,a+16)
        local close,open=band(ids,65535),shr(ids,16)
        if y<top or y>last or last>=bottom or close==1 or close>=n or open==1 or open>=n or
            i>1 and (y<s.first[i-1] or y==s.first[i-1] and x<s.x[i-1]) then return -2,work end
        s.x[i],s.step[i],s.first[i],s.last[i],s.close[i],s.open[i]=x,word(m,a+4),y,last,close,open
    end
    local k,cost=sweep(s,ne,left,top,right,bottom,base,limit,work)
    if k<0 then return -2,cost end
    for i=1,k do
        local a=base+(i-1)*16
        put(m,a,s.x0[i])
        put(m,a+4,s.y[i])
        put(m,a+8,s.len[i])
        put(m,a+12,s.link[i])
    end
    for i=1,n-1 do put(m,layers+i*24+20,s.head[i]) end
    return k,cost
end
