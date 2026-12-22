-- Привилегии выдаются только первому образу с диска. Порядок запуска задаёт гостевое ядро
local bounded=require("vm.verify").bounded
local maxImage=require("vm.isa").limits.file
local keyboard=require("machine.keyboard")
local Tasks={limit=16,rights=15}
local band=bit.band
-- Биты разрешают доступ к портам видео, ввода, звука и последовательного порта
local access={[1]=8,[2]=1,[3]=2,[5]=2,[8]=1,[9]=1,[26]=1,[28]=2,[29]=2,[30]=2,[34]=1,[35]=4,[36]=1,[40]=4}
for port=11,21 do access[port]=4 end
local capacity=32768
-- Поле value при D2_FAULT. Код ошибки нельзя смешивать с ошибками файловой системы
local faults={memory=-201,division=-202,conversion=-203,stack=-204,signature=-205,context=-206,trap=-207}

local function word(s,i)
    local a,b,c,d=s:byte(i,i+3)
    return a+256*b+65536*c+16777216*d
end

local function put(n)
    return string.char(n%256,math.floor(n/256)%256,math.floor(n/65536)%256,math.floor(n/16777216)%256)
end

function Tasks.init(pc,bios)
    pc.system={pool=bios.pool,loader=bios.loader,cpu=pc.cpu,bytes=pc.cpu.size,slots={}}
end

local function available(pc)
    local sys=pc.system
    return math.min(pc.hardware.ram-sys.bytes,sys.pool.ram_limit-sys.pool.bytes)
end

local function reset(pc,rights)
    if band(rights,1)~=0 then pc.indexed,pc.video8,pc.card=nil,nil,nil end
    if band(rights,2)~=0 then
        pc:releaseKeys()
        pc.inputMode,pc.mouseQueue,pc.textMode,pc.guestPaste=0,nil,nil,nil
        pc.pointerSpeed=nil
    end
    if band(rights,4)~=0 and pc.sound then pc.sound:reset() end
end

-- Новая программа видит удерживаемые клавиши, но не нажатия из предыдущей
local function takeInput(pc)
    keyboard.clear(pc.keyboardState,true)
    pc.mouseQueue=nil
end

local function load(pc,r)
    local sys=pc.system
    local image=sys.pool.images[r.binary]
    if not image then
        r.next=r.next or sys.loader(r.binary,sys.cpu.image.mode)
        image=r.next()
        if not image then return end
    end
    local entry=image.funcs[image.entry]
    if entry.params~=0 or entry.result~="i" then return -9 end
    sys.pool.images[r.binary]=image
    if not r.id then return image.ram end
    local free,world=pc.hardware.ram-sys.bytes,sys.pool.ram_limit-sys.pool.bytes
    if image.ram>free or image.ram>world then
        local localLimit=image.ram>free
        sys.cpu:write(r.reply,put(localLimit and free or world)..put(image.ram))
        return localLimit and -10 or -14
    end
    local cpu=image:spawn()
    if band(r.rights,2)~=0 then takeInput(pc) end
    sys.slots[r.id]={cpu=cpu,rights=r.rights}
    sys.bytes=sys.bytes+cpu.size
    sys.pool.bytes=sys.pool.bytes+cpu.size
    return 0
end

-- Копирование и проверка D2IR делятся на кванты, как при загрузке из BIOS
function Tasks.step(pc,r,grant)
    if not r.binary then
        local n=math.min(grant*64,16384,r.left)
        r.chunks[#r.chunks+1]=pc.cpu:read(r.addr,n)
        r.addr,r.left=r.addr+n,r.left-n
        if r.left==0 then
            r.binary=table.concat(r.chunks)
            r.chunks=nil
        end
        return math.ceil(n/64)
    end
    local ok,result=pcall(load,pc,r)
    if not ok then result=-9 end
    if result then
        pc.pending=nil
        pc.cpu:resume(result)
    end
    return 1
end

-- Порт 32. Чужой указатель никогда не разыменовывается в памяти ядра
function Tasks.control(pc,arg)
    local sys=pc.system
    if not sys or pc.current then return -1 end
    local cpu=sys.cpu
    if not bounded(arg,0,cpu.size-32) then return -2 end
    local s=cpu:read(arg,32)
    if word(s,1)~=32 or word(s,5)~=2 then return -2 end
    local op,id=word(s,9),word(s,13)
    if op==5 then return available(pc) end
    local addr,n,value,flags=word(s,17),word(s,21),word(s,25),word(s,29)
    if op==7 then
        if flags>Tasks.rights then return -2 end
        reset(pc,flags)
        return 0
    end
    if op==9 or op==1 then
        if op==9 then
            if id~=0 or flags~=0 then return -2 end
            id=nil
        elseif id<1 or id>Tasks.limit or sys.slots[id] or flags>Tasks.rights then return -2 end
        if n<17 or n>maxImage or addr>cpu.size-n then return -2 end
        pc.pending={task=true,id=id,rights=flags,addr=addr,left=n,chunks={},reply=arg+20}
        return
    end
    if id<1 or id>Tasks.limit then return -2 end
    local t=sys.slots[id]
    if not t then return -1 end
    if (op==4 or op==6 and flags<=Tasks.rights and band(flags,4)==0) and pc.sound
        and pc.sound.capture and pc.sound.capture.owner==t.cpu then pc.sound.capture=nil end
    if op==8 then
        if n~=12 or addr>cpu.size-n then return -2 end
        local steps=t.cpu.steps
        cpu:write(addr,put(t.cpu.size)..put(steps)..put(math.floor(steps/4294967296)))
        return 0
    end
    if op==2 then
        if t.call or t.done or n~=32+capacity or addr>cpu.size-n or value<1 or value>262144 then return -2 end
        if t.wake and t.wake>pc:seconds() then
            cpu:write(arg+24,put(math.ceil((t.wake-pc:seconds())*1000)))
            return 4
        end
        t.budget,t.reply,t.mailbox=value,arg+24,addr
        t.wake=nil
        pc.current,pc.cpu=t,t.cpu
        return
    elseif op==3 then
        if not t.call or n>t.call.max or addr>cpu.size-n then return -2 end
        if n>0 then t.cpu:write(t.call.addr,cpu:read(addr,n)) end
        t.cpu:resume(bit.tobit(value))
        t.call=nil
        return 0
    elseif op==4 then
        if pc.nic then pc.nic:release(id) end
        sys.pool.bytes=sys.pool.bytes-t.cpu.size
        sys.bytes=sys.bytes-t.cpu.size
        sys.slots[id]=nil
        return 0
    elseif op==6 and flags<=Tasks.rights then
        if band(flags,2)~=0 and band(t.rights,2)==0 then takeInput(pc) end
        t.rights=flags
        return 0
    end
    return -2
end

function Tasks.allowed(pc,port)
    if port==4 or port==10 or port==31 or port==33 or port==38 or port==41 or port==43 then return true end
    local mask=access[port]
    return mask and band(pc.current.rights,mask)~=0
end

function Tasks.call(pc,arg)
    local t=pc.current
    if not t then return -1 end
    if arg==-1 then return 1 end
    if not bounded(arg,0,t.cpu.size-32) then return -22 end
    local s=t.cpu:read(arg,32)
    local addr,n,max=word(s,21),word(s,25),word(s,29)
    if word(s,1)~=1 or n>capacity or max>capacity or addr>t.cpu.size-math.max(n,max) then return -22 end
    local kernel=pc.system.cpu
    kernel:write(t.mailbox,s:sub(1,20)..put(t.mailbox+32)..s:sub(25))
    if n>0 then kernel:write(t.mailbox+32,t.cpu:read(addr,n)) end
    t.call={addr=addr,max=max}
end

function Tasks.slice(pc,grant,stop,run)
    local t=pc.current
    local state,used,value=run(pc,math.min(grant,t.budget),stop)
    t.budget=t.budget-used
    if state=="budget" and t.budget>0 then return state,used end
    local result,code=0,0
    if state=="call" then result=3
    elseif state=="sleep" then
        t.wake,pc.wakeAt=pc.wakeAt,nil
        result,code=4,math.ceil(value*1000)
    elseif state=="halt" then
        t.done,result,code=true,1,value
    elseif state~="budget" and state~="frame" then
        t.done,result,code=true,2,faults[value] or -200
    end
    pc.cpu,pc.current=pc.system.cpu,nil
    pc.cpu:write(t.reply,put(code))
    pc.cpu:resume(result)
    if state=="frame" then return state,used,value end
    return "budget",used
end

return Tasks
