local actions = require("vm.isa").actions
-- Проверка монотонного цикла. Каждая итерация имеет одну и ту же цену.
-- Разрешены только доказанные диапазоны памяти, иначе остаётся обычный цикл.
local stores = {store8=true,store16=true,store32=true,storef64=true}
-- В обычном цикле копирования значение последнего чтения остаётся в регистре.
local function transfer(f,first,last,counter,step)
    if step~=1 and step~=2 and step~=4 then return end
    local a,b = f.code[first],f.code[first+1]
    local store,load="store"..step*8,"load"..step*8
    if last-first==2 and a[1]==store and a[3]==counter and a[2]~=counter then
        return {to=a[4],value=a[2]}
    elseif last-first==3 and (a[1]==load or a[1]==load.."s") and b[1]==store
        and a[3]==counter and b[3]==counter and b[2]==a[2] then
        return {from=a[4],to=b[4],value=a[2],read=a[1]}
    end
end

local function plan(f,first,widths,last,funcs,leaf)
    if last~=f.finish[first] and last-first>32 then return end
    local calls,extra={},0
    local branch = f.code[last]
    local counter,limit = branch[2],branch[3]
    if branch[1]~="blt" or branch[4]~=first or counter==limit
        or f.types:sub(counter,counter)~="i" then return end
    local step,update,lower,upper,required = nil,nil,nil,nil,0
    local accesses = 0
    local masks,base,limitGuards,progress = {},{},{},{}
    local writes = {}
    for pc=first,last-1 do
        local ins = f.code[pc]
        if not stores[ins[1]] then writes[ins[2]]=writes[ins[2]] and -1 or pc end
    end
    for pc=first,last-1 do
        local ins = f.code[pc]
        local op,a,b,c = ins[1],ins[2],ins[3],ins[4]
        -- В линейной цепочке допускается только переход через встроенный вызов.
        if op=="call" then
            local callee=funcs[b]
            local checks=leaf(callee)
            if not checks then return end
            calls[pc]=callee
            extra=extra+callee.len
            if last-first+1+extra>48 then return end
            for arg,range in pairs(checks) do
                if c+arg-1~=counter then return end
                accesses=accesses+1
                local low,high=range.low+(step or 0),range.high+(step or 0)
                lower=math.min(lower or low,low)
                upper=math.max(upper or high,high)
            end
        elseif actions[op] or f.start[pc+1] then
            return
        end
        if op:sub(1,1)=="d" or op=="sqrt" or op=="itod" then return end
        if op=="udiv" or op=="urem" or op=="div" or op=="rem" or op=="dtoi" then return end
        if widths[op] then
            accesses=accesses+1
            local width = widths[op]
            if b==counter then
                local offset = c+(step or 0)
                lower = math.min(lower or offset,offset)
                upper = math.max(upper or offset+width,offset+width)
            elseif masks[b] and c>=0 then
                required = math.max(required,masks[b]+c+width)
            elseif base[b] and c>=0 then
                -- Адрес равен неизменному регистру плюс неотрицательное смещение.
                local info=base[b]
                limitGuards[info.id] = math.max(limitGuards[info.id] or 0,info.mask+c+width)
            elseif writes[b] and writes[b]>pc and c>=0 then
                -- Второй счётчик растёт с постоянным шагом после чтения адреса.
                local update = f.code[writes[b]]
                if update[1]~="addi" or update[3]~=b or update[4]<1 or update[4]>65536 then return end
                progress[b] = {delta=update[4],max=math.max(progress[b] and progress[b].max or 0,c+width)}
            else
                return
            end
        end
        if not stores[op] then
            if a==limit then return end
            if a==counter then
                if step or op~="addi" or b~=counter or c<=0 or c>65536 then return end
                step,update = c,pc
            end
            local mask
            if op=="andi" and c>=0 then mask=c
            elseif op=="load8" then mask=255
            elseif op=="load16" then mask=65535
            elseif op=="bor" and masks[b] and masks[c] then mask=bit.bor(masks[b],masks[c])
            elseif op=="mov" then mask=masks[b] end
            local bound
            if op=="add" then
                if masks[b] and not writes[c] then bound={id=c,mask=masks[b]}
                elseif masks[c] and not writes[b] then bound={id=b,mask=masks[c]} end
            end
            base[a],masks[a] = bound,mask
        end
    end
    if step then
        return {step=step,update=update,lower=lower,upper=upper,required=required,last=last,calls=calls,extra=extra,
            counter=counter,limit=limit,guards=limitGuards,progress=progress,
            unroll=accesses>=2,bulk=transfer(f,first,last,counter,step)}
    end
end

local function generate(emit,f,first,p,reg,emit_op,inline)
    local last,step = p.last,p.step
    local cost = last-first+1+p.extra
    local v,endreg = reg(p.counter),reg(p.limit)
    local guard = v.."<"..endreg
    if p.extra>0 then guard=guard.." and cancall and left>="..cost end
    if step>1 then guard = guard.." and "..endreg.."<="..(2147483648-step) end
    if p.required>0 then guard = guard.." and size>="..p.required end
    if p.lower then guard = guard.." and "..v..">="..(-p.lower) end
    for id=1,f.n do
        if p.guards[id] then
            local b=reg(id)
            guard=guard.." and "..b..">=0 and "..b.."+"..p.guards[id].."<=size"
        end
    end
    emit("if "..guard.." then")
    emit("local count=floor(left/"..cost..")")
    if step==1 then emit("count=min(count,"..endreg.."-"..v..")")
    else emit("count=min(count,floor(("..endreg.."-"..v.."+"..(step-1)..")/"..step.."))") end
    local guards={}
    if p.upper then guards[1]=v.."+(count-1)*"..step.." + "..p.upper.." <= size" end
    for id=1,f.n do
        local r=p.progress[id]
        if r then
            local b=reg(id)
            guards[#guards+1]=b..">=0 and "..b.."+(count-1)*"..r.delta.."+"..r.max.."<=size"
        end
    end
    if #guards>0 then emit("if "..table.concat(guards," and ").." then") end
    emit("left=left-count*"..cost)
    if p.bulk then
        local bulk = p.bulk
        local bytes=step==1 and "count" or "(count*"..step..")"
        local guard=bytes..">=64"
        local value=reg(bulk.value)
        if bulk.from and bulk.to>bulk.from then
            -- При перекрытии вперёд цикл читает собственные записи
            guard=guard.." and "..bytes.."<="..(bulk.to-bulk.from)
        elseif not bulk.from and step==2 then
            guard=guard.." and band("..value..",65535)==band("..value..",255)*257"
        elseif not bulk.from and step==4 then
            guard=guard.." and "..value.."==int(band("..value..",255)*16843009)"
        end
        local dest=v.." + "..(bulk.to+1)
        emit("if "..guard.." then")
        if bulk.from then
            emit("ram:move("..v.." + "..(bulk.from+1)..","..dest..","..bytes..")")
        else
            emit("ram:fill("..dest..","..bytes..",band("..value..",255))")
        end
        emit(v.."="..v.."+"..bytes)
        if bulk.from then
            -- Последнее прочитанное слово теперь лежит в конце приёмника
            emit_op(emit,{bulk.read,bulk.value,p.counter,bulk.to-step},first,last,true)
        end
        emit("else")
    end
    local function body()
        for pc=first,last-1 do
            local ins,prev = f.code[pc],f.code[pc-1]
            if p.calls[pc] then
                inline(emit,p.calls[pc],ins,pc,nil)
            elseif pc==p.update then
                emit(v.."="..v.."+"..step)
            elseif pc>first and ins[1]=="load32" and prev[1]=="store32" and
                ins[3]==prev[3] and ins[4]==prev[4] then
                -- Эти байты только что записаны и доступ к ним уже проверен.
                emit(reg(ins[2]).."="..reg(prev[2]))
            else
                emit_op(emit,ins,pc,last,true)
            end
        end
    end
    if p.unroll and not p.bulk and cost<=20 then
        emit("for iteration=1,count-1,2 do")
        body()
        body()
        emit("end")
        emit("if band(count,1)~=0 then")
    else
        emit("for iteration=1,count do")
    end
    body()
    emit("end")
    if p.bulk then emit("end") end
    emit("if "..v..">="..endreg.." then break end")
    emit("pc="..first.." goto stop")
    if #guards>0 then emit("end") end
    emit("end")
end

return {plan=plan,generate=generate}
