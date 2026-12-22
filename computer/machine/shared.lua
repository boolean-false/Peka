-- Порт 42 доступен ядру. Пути хоста в память гостя не передаются
local bounded=require("vm.verify").bounded
local M={entries=2048,bytes=64*1024*1024}
local row=68

local function word(s,i)
    local a,b,c,d=s:byte(i,i+3)
    return a+256*b+65536*c+16777216*d
end

local function put(n)
    return string.char(n%256,math.floor(n/256)%256,math.floor(n/65536)%256,math.floor(n/16777216)%256)
end

-- Во время COMMIT поток гостя ждёт, но остальные ПК продолжают работать
function M.step(pc)
    local job=pc.shareJob
    local used=0
    local rc=-116
    if job.device.folder==job.folder and job.device.generation==job.generation then
        local ok,result=coroutine.resume(job.thread)
        used=math.ceil(job.bytes/8)
        job.bytes=0
        if not ok then
            job.folder:cancel()
            rc=-5
        elseif coroutine.status(job.thread)~="dead" then
            return nil,used+256
        else
            rc=result or -5
        end
    end
    pc.shareJob=nil
    return rc,used+256
end

local function commit(pc,d,changes)
    local job={folder=d.folder,device=d,generation=d.generation,bytes=0}
    local function charge(n)
        job.bytes=job.bytes+n
        if job.bytes>=65536 then coroutine.yield() end
    end
    job.thread=coroutine.create(function() return job.folder:commit(changes,charge) end)
    pc.shareJob=job
    return M.step(pc)
end

local function request(pc,d,cpu,r,n,addr)
    local f=d.folder
    local op,revision,id,pos=word(r,17),word(r,21),word(r,25),word(r,29)
    if op==1 then return f:scan(id~=0) end
    if op==7 then f:cancel() return 0 end
    if revision~=f.revision then return -116 end
    if op==2 then
        if id>M.entries or n<row then return -22 end
        local rows={}
        for i=id+1,M.entries do
            local e=f.files[i]
            if e then
                rows[#rows+1]=put(i)..put(e.parent)..put(e.type)..put(e.size)..put(e.revision)..
                    e.name..string.rep("\0",48-#e.name)
                if (#rows+1)*row>n then break end
            end
        end
        if #rows>0 then cpu:write(addr,table.concat(rows)) end
        return #rows
    end
    if op==6 then
        if n%row~=0 then return -22 end
        local s=cpu:read(addr,n)
        local changes={}
        for i=1,n,row do
            local key=word(s,i)
            if key<1 or key>M.entries or changes[key] then return -22 end
            local name=s:sub(i+20,i+row-1):match("^([^%z]*)%z")
            if not name then return -22 end
            changes[key]={parent=word(s,i+4),type=word(s,i+8),size=word(s,i+12),name=name}
        end
        return commit(pc,d,changes)
    end
    if id<1 or id>M.entries or n>65536 or pos>M.bytes-n then return -22 end
    if op==3 then
        local bytes,err=f:read(id,pos,n)
        if not bytes then return err end
        if #bytes>0 then cpu:write(addr,bytes) end
        return #bytes
    end
    if op==4 or op==5 then
        return f:stage(id,pos,n>0 and cpu:read(addr,n) or "",op==5)
    end
    return -22
end

function M.request(pc,arg)
    local cpu,bus=pc.cpu,pc.bus
    if not bus or not bus.usb then return -19 end
    if not bounded(arg,0,cpu.size-40) then return -22 end
    local r=cpu:read(arg,40)
    local size,addr=word(r,33),word(r,37)
    if word(r,1)~=40 or word(r,5)~=1 or size>M.entries*row or addr>cpu.size-size then return -22 end
    local d=bus.handles[word(r,9)]
    if not d or d.kind~=13 or d.generation~=word(r,13) then return -116 end
    if not d.folder then return -19 end
    local ok,result,cost=pcall(request,pc,d,cpu,r,size,addr)
    if not ok then
        d.folder:cancel()
        return -5,1024
    end
    return result,(cost or 256)+size
end

return M
