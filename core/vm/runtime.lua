local codec = require("vm.codec")
local verify = require("vm.verify")
local interpret = require("vm.reference")
local generate = require("vm.generate")

local isa = require("vm.isa")
local limits = isa.limits
local Image, CPU = {}, {}
Image.__index = Image
CPU.__index = CPU
local bounded = verify.bounded

-- Один образ можно использовать в нескольких экземплярах VM
local function build(memory,program,mode,checkpoint)
    mode = mode or "auto"
    assert(mode=="auto" or mode=="ref","Неизвестный исполнитель")
    local header={entry=1,ram=1,data=""}
    local binary=type(program)=="string" and program or nil
    if binary then program,header=codec.decode(binary,checkpoint) end
    local funcs,rounds = verify.program(program,checkpoint)
    local info = {compact=rounds>=1024 and #funcs>=512,selective=0,instructions=0,blocks=0,bytes=0,batches=0,loops=0,inlined=0,bulk=0,parts=0,fallback=0}
    for _,f in ipairs(funcs) do
        info.instructions = info.instructions + f.len
        info.blocks = info.blocks + #f.blocks
        if mode=="auto" then generate(f,funcs,info,checkpoint) end
    end
    return setmetatable({funcs=funcs,mode=mode,info=info,entry=header.entry,
        ram=header.ram,data=header.data,memory=memory,binary=binary},Image)
end

local function new(memory)
    assert(type(memory)=="table" and type(memory.allocate)=="function"
        and type(memory.read)=="function" and type(memory.write)=="function","Нужен адаптер памяти")
    local vm={encode=codec.encode,decode=codec.decode}

    function vm.prepare(program,mode)
        return build(memory,program,mode)
    end

    -- Между порциями работы можно отдать управление игре
    function vm.loader(binary,mode)
        assert(type(binary)=="string","Пошаговая загрузка принимает только D2IR")
        local co=coroutine.create(function()
            return build(memory,binary,mode,coroutine.yield)
        end)
        return function()
            local ok,value=coroutine.resume(co)
            if not ok then error(value,2) end
            if coroutine.status(co)=="dead" then return value,"ready" end
            return nil,value
        end
    end
    return vm
end

local function enter(cpu, target, args, start)
    local depth = cpu.depth + 1
    local frame = cpu.stack[depth]
    if not frame then
        frame = {r={}}
        cpu.stack[depth] = frame
    end
    local f = cpu.image.funcs[target]
    frame.fid,frame.pc = target,1
    local r = frame.r
    for i=1,f.params do r[i] = args[start+i-1] end
    for i=f.params+1,f.n do r[i] = 0 end
    cpu.depth = depth
end

function Image:spawn(size, args, depth_limit)
    args = args or {}
    size = size or self.ram
    depth_limit = depth_limit or 128
    verify.arguments(self.funcs[self.entry],args)
    assert(bounded(size,self.ram,limits.ram), "Неверный размер памяти в байтах")
    assert(bounded(depth_limit,1,limits.depth), "Неверный лимит глубины стека")
    local owner = self.memory.allocate(size)
    local cpu = setmetatable({image=self,owner=owner,size=size,stack={},depth=0,
        limit=depth_limit,steps=0,status="budget",progress=0},CPU)
    if #self.data>0 then cpu:write(0,self.data) end
    enter(cpu,self.entry,args,1)
    return cpu
end

local function range(cpu, address, count)
    assert(bounded(count,0,cpu.size) and bounded(address,0,cpu.size-count), "Выход за границу памяти")
end

function CPU:write(address, data)
    assert(type(data)=="string", "Нужна двоичная строка")
    range(self,address,#data)
    if #data > 0 then self.image.memory.write(self.owner,address,data) end
end

function CPU:read(address, count)
    range(self,address,count)
    if count == 0 then return "" end
    return self.image.memory.read(self.owner,address,count)
end

-- Пока запрос не обработан, повторные вызовы run ничего не списывают
function CPU:resume(value)
    assert(self.status=="wait","Нет ожидающего запроса")
    assert(verify.i32(value),"Устройство должно вернуть i32")
    local frame=self.stack[self.depth]
    local ins=self.image.funcs[frame.fid].code[frame.pc]
    frame.r[ins[2]]=value
    frame.pc=frame.pc+1
    self.status,self.value,self.argument="budget",nil,nil
end

-- Точка возврата хранится в ОЗУ гостя и попадает в обычный снимок памяти.
-- Возврат допустим только в capture существующего кадра этой же машины
local float=require("vm.float")
local function checkpoint(cpu,frame,ins,m,addr,restore)
    if addr<0 or addr>cpu.size-528 then return "memory" end
    local depth=cpu.depth
    local value
    if restore then
        value=frame.r[ins[3]]
        depth=float.load(m,addr)
        if not bounded(depth,1,cpu.depth) then return "context" end
        frame=cpu.stack[depth]
        local key=float.load(m,addr+8)
        if not bounded(key,1,limits.functions*65536+limits.code) then return "context" end
        local pc=key%65536
        if math.floor(key/65536)~=frame.fid then return "context" end
        ins=cpu.image.funcs[frame.fid].code[pc]
        if not ins or ins[1]~="capture" then return "context" end
        cpu.depth=depth
        frame.pc=pc
    else
        float.store(m,addr,depth)
        float.store(m,addr+8,frame.fid*65536+frame.pc)
    end
    local f=cpu.image.funcs[frame.fid]
    for i=1,f.n do
        local p=addr+8+8*i
        if restore then
            local x=float.load(m,p)
            frame.r[i]=f.types:sub(i,i)=="d" and x or bit.tobit(x)
        else float.store(m,p,frame.r[i]) end
    end
    frame.r[ins[2]]=restore and (value==0 and 1 or value) or 0
    frame.pc=frame.pc+1
end

-- Первая единица уже списана. Перекрывающиеся диапазоны переносим от дальнего края
local function transfer(cpu,ins,r,fuel)
    local dest,src,len=r[ins[2]],r[ins[3]],r[ins[4]]
    local move=ins[1]=="move"
    if len<0 or dest<0 or dest>cpu.size-len or
        (move and (src<0 or src>cpu.size-len)) then
        return nil
    end
    local offset=cpu.progress
    local count=math.min(len-offset,(fuel+1)*isa.chunk)
    if count>0 then
        if move then
            local start=dest>src and len-offset-count or offset
            cpu.owner:move(src+start+1,dest+start+1,count)
        else
            cpu.owner:fill(dest+offset+1,count,bit.band(src,255))
        end
        fuel=fuel+1-math.ceil(count/isa.chunk)
    end
    cpu.progress=offset+count
    if cpu.progress==len then
        cpu.progress=0
        local frame=cpu.stack[cpu.depth]
        frame.pc=frame.pc+1
    end
    return fuel
end

-- Выходы из ускоренного кода происходят только с полностью сохранёнными регистрами.
local function execute(self,grant,partial)
    assert(bounded(grant,0,limits.grant), "Неверный бюджет")
    if self.status=="halt" or self.status=="fault" or self.status=="wait" or grant==0 then
        return self.status,0,self.value
    end
    local memory,size,stack,funcs = self.owner.bytes,self.size,self.stack,self.image.funcs
    local fuel,status,value = grant,"budget",nil
    repeat
        local frame = stack[self.depth]
        local pc,r = frame.pc,frame.r
        local f = funcs[frame.fid]
        local action
        if partial and fuel<grant and f.start[pc] and fuel<=f.finish[pc]-pc then break end
        -- При возобновлении move/fill нельзя повторить уже записанную часть
        if self.progress==0 and f.fast and f.start[pc] and f.finish[pc]-pc < fuel then
            pc,fuel,action = f.fast(f,r,memory,size,pc,fuel,self.depth<self.limit,self.owner)
        else
            pc,fuel,action = interpret(f,r,memory,size,pc,fuel)
        end
        frame.pc = pc
        if action then
            local ins = f.code[pc]
            if action == "move" or action == "fill" then
                local remaining=transfer(self,ins,r,fuel)
                if not remaining then status,value="fault","memory" break end
                fuel=remaining
            elseif action=="capture" or action=="unwind" then
                local restore=action=="unwind"
                local err=checkpoint(self,frame,ins,memory,r[ins[restore and 2 or 3]],restore)
                if err then status,value="fault",err break end
            elseif action == "sys" then
                status,value,self.argument="wait",ins[3],r[ins[4]]
                break
            elseif action == "call" or action == "calli" then
                local target=ins[3]
                if action == "calli" then
                    target=r[target]
                    if not funcs[target] or funcs[target].signature~=funcs[ins[5]].signature then
                        status,value="fault","signature"
                        break
                    end
                end
                if self.depth == self.limit then status,value = "fault","stack" break end
                frame.pc = pc+1
                enter(self,target,r,ins[4])
            elseif action == "halt" then
                status,value="halt",r[ins[2]]
                break
            elseif action == "ret" then
                local result = r[ins[2]]
                if self.depth == 1 then status,value = "halt",result break end
                self.depth = self.depth-1
                local caller = stack[self.depth]
                local call = funcs[caller.fid].code[caller.pc-1]
                caller.r[call[2]] = result
            elseif action == "out" then
                frame.pc = pc+1
                status,value = "out",r[ins[2]]
                break
            else
                status,value = "fault",action
                break
            end
        end
    until fuel == 0
    local used = grant-fuel
    self.status,self.value,self.steps = status,value,self.steps+used
    return status,used,value
end

-- Отладка и точный учёт до отдельной инструкции.
function CPU:run(grant)
    return execute(self,grant,false)
end

-- Возвращаем остаток кванта перед целым блоком. Если не помещается даже
-- первый блок, выполняем его по инструкциям, чтобы не застрять на месте
function CPU:slice(grant)
    return execute(self,grant,true)
end

function CPU:snapshot()
    local frames = {}
    for i=1,self.depth do
        local frame = self.stack[i]
        local regs = {}
        for j=1,self.image.funcs[frame.fid].n do regs[j] = frame.r[j] end
        frames[i] = {func=frame.fid,pc=frame.pc,regs=regs}
    end
    return {frames=frames,steps=self.steps,status=self.status,value=self.value,argument=self.argument,
        progress=self.progress,bytes=self:read(0,self.size)}
end

return {new=new}
