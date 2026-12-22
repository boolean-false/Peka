-- Прошивка читает загрузочную запись. Контроллер переносит тело по частям
local Disk=require("machine.sectors")
local access=require("machine.bus").access
local Boot={}

local function advance(pc,r)
    local d=r.device
    if d.generation~=r.epoch or not d.disk then return -4 end
    local bios=pc.bios
    if r.left>0 then
        local bytes=math.min(r.left,Disk.limit*Disk.sector)
        local sectors=math.ceil(bytes/Disk.sector)
        local data,err=d.disk:transfer(r.sector,sectors)
        if not data then return err end
        access(d,r.sector,sectors)
        data=data:sub(1,bytes)
        r.chunks[#r.chunks+1]=data
        r.sum=Disk.adler(data,r.sum)
        r.sector,r.left=r.sector+sectors,r.left-bytes
        if r.left>0 then return end
        if r.sum~=r.expected then return -8 end
        r.binary=table.concat(r.chunks)
        r.chunks=nil
        return
    end

    -- Один вызов пошагового загрузчика. Ключ кэша - все байты, включая данные
    local pool=bios.pool
    local image=pool.images[r.binary]
    if not image then
        r.load=r.load or bios.loader(r.binary,pc.cpu.image.mode)
        image=r.load()
        if not image then return end
        if image.funcs[image.entry].params~=0 then return -9 end
        pool.images[r.binary]=image
    end
    return pool:boot(pc,image,d)
end

function Boot.step(pc,r,credit)
    if not r.cost then
        r.cost=r.left>0 and math.min(Disk.limit,math.ceil(r.left/Disk.sector))*8 or 1
    end
    local cost=math.min(credit,r.cost)
    r.cost=r.cost-cost
    if r.cost>0 then return cost,false end
    r.cost=nil
    local ok,result=pcall(advance,pc,r)
    if not ok then result=r.left>0 and -6 or -9 end
    if not result then return cost,false end
    if result~=0 then pc.cpu:resume(result) end
    return cost,true
end

return Boot
