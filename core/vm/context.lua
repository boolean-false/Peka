-- Состояние исполнения на границе кванта. Код остаётся в проверенном образе D2IR
local isa=require("vm.isa")
local Context={}

function Context.save(cpu,w)
    w:d(cpu.steps)
    w:u(cpu.progress)
    w:u(cpu.depth)
    for i=1,cpu.depth do
        local frame=cpu.stack[i]
        local f=cpu.image.funcs[frame.fid]
        w:u(frame.fid)
        w:u(frame.pc)
        for k=1,f.n do
            if f.types:sub(k,k)=="d" then w:d(frame.r[k])
            else w:u(frame.r[k]%4294967296) end
        end
    end
    w:pages(cpu.size,function(offset,n) return cpu:read(offset,n) end)
end

function Context.wait(cpu,port)
    local frame=cpu.stack[cpu.depth]
    local ins=cpu.image.funcs[frame.fid].code[frame.pc]
    assert(ins[1]=="sys" and ins[3]==port,"Потерян ожидающий системный вызов")
    cpu.status,cpu.value,cpu.argument="wait",port,frame.r[ins[4]]
end

local function checkCall(funcs,parent,fid)
    local call=funcs[parent.fid].code[parent.pc-1]
    if call and call[1]=="call" then return call[3]==fid end
    return call and call[1]=="calli" and parent.r[call[3]]==fid
        and funcs[fid].signature==funcs[call[5]].signature
end

-- Применяем только к заново созданному процессору, до публикации в планировщике
function Context.restore(cpu,r,waiting)
    local image=cpu.image
    local steps=r:number()
    assert(steps%1==0,"Неверный счётчик команд")
    local progress,depth=r:u(cpu.size),r:u(cpu.limit)
    assert(depth>=1,"Пустой стек D2IR")
    local stack={}
    for i=1,depth do
        local fid=r:u(#image.funcs)
        local f=assert(image.funcs[fid],"Неверный номер функции")
        local pc=r:u(f.len)
        assert(pc>=1,"Неверный адрес команды")
        if i==1 then assert(fid==image.entry,"Изменилась точка входа")
        else assert(checkCall(image.funcs,stack[i-1],fid),"Неверная цепочка вызовов") end
        local regs={}
        for k=1,f.n do
            if f.types:sub(k,k)=="d" then regs[k]=r:d() else regs[k]=bit.tobit(r:u()) end
        end
        stack[i]={fid=fid,pc=pc,r=regs}
    end
    local top=stack[depth]
    local ins=image.funcs[top.fid].code[top.pc]
    if progress~=0 then
        assert((ins[1]=="move" or ins[1]=="fill") and progress%isa.chunk==0 and
            progress<top.r[ins[4]],"Неверное продолжение копирования памяти")
    end
    cpu.stack,cpu.depth,cpu.steps,cpu.progress=stack,depth,steps,progress
    if waiting then Context.wait(cpu,waiting) end
    -- spawn уже скопировал секцию данных. После сна она могла быть обнулена гостем
    if #image.data>0 then cpu.owner:fill(1,#image.data,0) end
    r:pages(cpu.size,function(offset,bytes) cpu:write(offset,bytes) end)
end

return Context
