local bounded=require("vm.verify").bounded
local Keyboard={}
local band,bxor,rshift=bit.band,bit.bxor,bit.rshift

function Keyboard.new()
    local k={events={},head=0,count=0}
    for i=0,3 do k[i]={mask=0} end
    return k
end

function Keyboard.clear(k,keepHeld)
    k.head,k.count=0,0
    for i=0,3 do
        local group=k[i]
        if not keepHeld then group.mask=0 end
        for j=1,#group do group[j]=nil end
    end
end

-- Маски хранят короткие клики для опроса по кадрам. Очередь событий общая для всех групп
function Keyboard.update(k,bank,mask)
    assert(bounded(bank,0,3) and bounded(mask,0,2147483647),"Неверное состояние клавиатуры")
    local group=k[bank]
    if group.mask==mask then return end
    local changed=bxor(group.mask,mask)
    group.mask=mask
    if #group==32 then table.remove(group,1) end
    group[#group+1]=mask
    local scan=bank*31+1
    while changed~=0 do
        if band(changed,1)~=0 then
            k.events[(k.head+k.count)%64]=band(mask,1)==1 and scan or scan+256
            if k.count==64 then k.head=(k.head+1)%64 else k.count=k.count+1 end
        end
        changed,mask,scan=rshift(changed,1),rshift(mask,1),scan+1
    end
end

function Keyboard.read(k,arg)
    if arg==-1 then
        if k.count==0 then return 0 end
        local event=k.events[k.head]
        k.count,k.head=k.count-1,(k.head+1)%64
        return event
    end
    if arg<0 or arg>7 then return -2 end
    local group=k[arg%4]
    if arg<4 and #group>0 then return table.remove(group,1) end
    return group.mask
end

return Keyboard
