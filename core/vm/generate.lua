local isa = require("vm.isa")
local actions = isa.actions
local batch = require("vm.batch")
local regions = require("vm.regions")
-- На вход попадает только проверенная копия IR. Текст гостя никогда не исполняется.
local widths = {load8=1,load8s=1,load16=2,load16s=2,load32=4,store8=1,store16=2,store32=4,
                loadf64=8,storef64=8}
local compare = {blt="<",bge=">=",beq="==",bne="~=",bltu="<",bgeu=">="}
local bits = {band="band",bor="bor",bxor="bxor",shl="shl",shr="shr",sar="sar",
              andi="band",shli="shl",shri="shr",sari="sar"}
local arithmetic = {dadd="+",dsub="-",dmul="*",ddiv="/"}
local unary={sqrt=true,sin=true,cos=true,tan=true,atan=true,floor=true,ceil=true}
local safe = {
    sin=math.sin,cos=math.cos,tan=math.tan,atan=math.atan,atan2=math.atan2,
    fround=require("vm.float").round, fbits=require("vm.float").bits, fvalue=require("vm.float").value,
    loadf64=require("vm.float").load, storef64=require("vm.float").store,
    high=require("vm.integer").high, int=bit.tobit, band=bit.band,bor=bit.bor,bxor=bit.bxor,
    shl=bit.lshift,shr=bit.rshift,sar=bit.arshift,
    min=math.min,floor=math.floor,ceil=math.ceil,sqrt=math.sqrt
}

-- Малые функции чтения и записи могут получить свои трассы LuaJIT даже тогда,
-- когда большой вызывающий фрагмент исполняется как байткод. Границы уже проверены
local band,bor,shl,shr,sar=bit.band,bit.bor,bit.lshift,bit.rshift,bit.arshift
function safe.load32(m,i) return bor(m[i],shl(m[i+1],8),shl(m[i+2],16),shl(m[i+3],24)) end
function safe.load16(m,i) return bor(m[i],shl(m[i+1],8)) end
function safe.load16s(m,i) return sar(bor(shl(m[i],16),shl(m[i+1],24)),16) end
function safe.store32(m,i,x)
    m[i]=band(x,255)
    m[i+1]=band(shr(x,8),255)
    m[i+2]=band(shr(x,16),255)
    m[i+3]=shr(x,24)
end
function safe.store16(m,i,x)
    m[i]=band(x,255)
    m[i+1]=band(shr(x,8),255)
end

local function reg(index) return "v"..index end
local function number(n) return string.format("%.0f",n) end

local function emit_op(emit, ins, pc, last, checked, compact)
    local op,a,b,c = ins[1],ins[2],ins[3],ins[4]
    local dst = reg(a)
    local function assign(expr) emit(dst.."="..expr) end
    local function fail(test, why)
        -- Возвращаем бюджет команд, которые идут в блоке после сбоя.
        emit("if "..test.." then left=left+"..(last-pc).." pc="..pc.." why='"..why.."' goto stop end")
    end
    if op == "iconst" then assign(number(b))
    elseif op == "dconst" then assign("f.code["..pc.."][3]")
    elseif op == "mov" or op == "itod" then assign(reg(b))
    elseif op == "add" or op == "sub" or op == "addi" then
        local sign = op == "sub" and " - " or " + "
        assign("int("..reg(b)..sign..(op=="addi" and number(c) or reg(c))..")")
    elseif op == "mul" or op == "muli" then
        local x,y = reg(b),op=="mul" and reg(c) or number(c)
        if op == "muli" and math.abs(c) <= 65535 then
            assign("int("..x.."*"..y..")")
        else
            assign("int("..x.."*band("..y..",65535)+shl(band("..x..",65535)*shr("..y..",16),16))")
        end
    elseif op == "mulh" or op == "mulhu" then
        assign("high("..reg(b)..","..reg(c)..","..tostring(op=="mulhu")..")")
    elseif op == "udiv" or op == "urem" then
        local x,y = reg(b),reg(c)
        fail(y.."==0","division")
        local operator = op=="udiv" and "/" or "%"
        assign("int(floor(("..x.."%4294967296)"..operator.."("..y.."%4294967296)))")
    elseif op == "div" or op == "rem" then
        local x,y = reg(b),reg(c)
        fail(y.."==0","division")
        emit("tmp="..x.."/"..y)
        emit("tmp=tmp<0 and ceil(tmp) or floor(tmp)")
        assign(op=="div" and "int(tmp)" or "int("..x.."-tmp*"..y..")")
    elseif bits[op] then
        local y = op:sub(-1)=="i" and number(c) or reg(c)
        assign(bits[op].."("..reg(b)..","..y..")")
    elseif arithmetic[op] then assign(reg(b)..arithmetic[op]..reg(c))
    elseif op=="fround" or op=="fbits" or op=="fvalue" then assign(op.."("..reg(b)..")")
    elseif unary[op] then assign(op.."("..reg(b)..")")
    elseif op=="atan2" then assign("atan2("..reg(b)..","..reg(c)..")")
    elseif op=="pow" then assign(reg(b).."^"..reg(c))
    elseif op == "dtoi" then
        local x = reg(b)
        emit("tmp="..x.."<0 and ceil("..x..") or floor("..x..")")
        fail("not (tmp>=-2147483648 and tmp<=2147483647)","conversion")
        assign("int(tmp)")
    elseif widths[op] then
        local width = widths[op]
        emit("addr="..reg(b).." + "..number(c))
        if not checked then fail("addr<0 or addr>size-"..width,"memory") end
        if op=="loadf64" then assign("loadf64(m,addr)")
        elseif op=="storef64" then emit("storef64(m,addr,"..dst..")")
        elseif compact and width>1 then
            if op:sub(1,5)=="store" then emit(op.."(m,addr,"..dst..")")
            else assign(op.."(m,addr)") end
        elseif op:sub(1,5) == "store" then
            emit("m[addr]=band("..dst..",255)")
            for i=1,width-1 do
                emit("m[addr+"..i.."]=band(shr("..dst..","..(8*i).."),255)")
            end
        else
            local expr = "m[addr]"
            if width > 1 then
                local terms = {expr}
                for i=1,width-1 do terms[i+1] = "shl(m[addr+"..i.."],"..(8*i)..")" end
                expr = "bor("..table.concat(terms,",")..")"
            end
            if op:sub(-1) == "s" then
                local shift = 32-width*8
                expr = "sar(shl("..expr..","..shift.."),"..shift..")"
            end
            assign(expr)
        end
    else
        error("Нет генератора для операции "..op)
    end
end

local function condition(ins)
    local op,x,y = ins[1],reg(ins[2]),reg(ins[3])
    if op=="bltu" or op=="bgeu" then
        x,y = "bxor("..x..",-2147483648)", "bxor("..y..",-2147483648)"
    end
    return x..compare[op]..y
end

-- Для листа с памятью проверяем все диапазоны до первой записи.
-- Если адрес изменяется внутри вызова, оставляем отдельный кадр стека.
local function leaf(f)
    if f.len>16 or f.n>16 or #f.blocks~=1 or f.code[f.len][1]~="ret" then return end
    local guards,written={},{}
    for i=1,f.len-1 do
        local ins=f.code[i]
        local op,a,b,c = ins[1],ins[2],ins[3],ins[4]
        if op=="udiv" or op=="urem" or op=="div" or op=="rem" or op=="dtoi" or op=="dconst" then return end
        if widths[op] then
            if b>f.params or written[b] then return end
            local range=guards[b]
            if not range then range={low=c,high=c+widths[op]} guards[b]=range end
            range.low=math.min(range.low,c)
            range.high=math.max(range.high,c+widths[op])
        end
        if op:sub(1,5)~="store" then written[a]=true end
    end
    return guards
end

local function inline(emit,callee,ins,pc,guards)
    local names,inputs = {},{}
    for j=1,callee.n do
        names[j] = reg(j)
        inputs[j] = j<=callee.params and reg(ins[4]+j-1) or "0"
    end
    if guards then
        local test="not cancall or left<"..callee.len
        for j=1,callee.params do
            local range=guards[j]
            if range then
                local value=inputs[j]
                test=test.." or "..value.."<"..number(-range.low).." or "..value.." + "..number(range.high)..">size"
            end
        end
        emit("if "..test.." then pc="..pc.." why='call' goto stop end")
        emit("left=left-"..callee.len)
    end
    emit("do local "..table.concat(names,",").."="..table.concat(inputs,","))
    for j=1,callee.len-1 do emit_op(emit,callee.code[j],j,callee.len,true) end
    emit("tmp="..reg(callee.code[callee.len][2]).." end")
    emit(reg(ins[2]).."=tmp")
end

-- Короткую пересылку заканчиваем в том же блоке. Для неполного кванта
-- и ошибки памяти действуют общие правила runtime.transfer
local function transfer(emit,ins,pc)
    local op=ins[1]
    local dst,src,n=reg(ins[2]),reg(ins[3]),reg(ins[4])
    local fail=n.."<0 or "..n..">(left+1)*"..isa.chunk.." or "..dst.."<0 or "..dst..">size-"..n
    if op=="move" then fail=fail.." or "..src.."<0 or "..src..">size-"..n end
    emit("if "..fail.." then pc="..pc.." why='"..op.."' goto stop end")
    emit("if "..n..">0 then")
    if op=="move" then
        emit("ram:move("..src.."+1,"..dst.."+1,"..n..")")
    else
        emit("ram:fill("..dst.."+1,"..n..",band("..src..",255))")
    end
    emit("left=left-floor(("..n.."-1)/"..isa.chunk..") end")
end

local function block(emit,f,first,tree,funcs,info)
    local last = f.finish[first]
    local cost = last-first+1
    local function jump(to)
        if to<f.blocks[1] or to>f.hi then return "pc="..to.." goto stop" end
        return regions.jump(tree,first,to)
    end
    do
        emit("::L"..first.."::")
        if tree.ends[first] then
            info.loops = info.loops+1
            emit("while true do")
            regions.dispatch(emit,tree,first)
        end
        emit("if left<"..cost.." then pc="..first.." goto stop end")
    end
    if tree.ends[first] then
        local p = batch.plan(f,first,widths,tree.ends[first],funcs,leaf)
        if p then
            info.batches = info.batches+1
            if p.bulk then info.bulk = info.bulk+1 end
            batch.generate(emit,f,first,p,reg,emit_op,inline)
        end
    end
    emit("left=left-"..cost)
    for pc=first,last do
        local ins = f.code[pc]
        local op = ins[1]
        local guards = op=="call" and leaf(funcs[ins[3]])
        if tree.closing[pc] then
            if compare[op] then emit("if not ("..condition(ins)..") then break end") end
            emit("end")
            return
        elseif compare[op] then
            emit("if "..condition(ins).." then "..jump(ins[4]).." end")
        elseif op=="jmp" then
            emit(jump(ins[2]))
            return
        elseif guards then
            info.inlined = info.inlined+1
            inline(emit,funcs[ins[3]],ins,pc,guards)
        elseif op=="move" or op=="fill" then
            transfer(emit,ins,pc)
        elseif actions[op] then
            emit("pc="..pc.." why='"..op.."' goto stop")
            return
        else
            emit_op(emit,ins,pc,last,false,tree.compact)
        end
    end
end

-- Тысячи коротких трасс гостя вытесняют трассы хоста из кэша LuaJIT.
-- Разрешаем трассировку простых циклов записи и коротких обходов данных
local function traceLoop(f,tree)
    if f.len<=96 and f.n<=16 and next(tree.ends) then
        local reads=0
        for i=1,f.len do
            local op=f.code[i][1]
            if op:sub(1,5)=="store" or op=="sys" then reads=0 break end
            if op=="load32" then reads=reads+1 end
        end
        if reads>=4 then return true end
    end
    for first,last in pairs(tree.ends) do
        if last-first<=96 then
            local write=false
            for i=first,last do
                local op=f.code[i][1]
                if op=="store8" or op=="store16" or op=="store32" then write=true end
                if actions[op] or op=="fround" then write=false break end
            end
            if write then return true end
        end
    end
    return false
end

local function compile(f,info,funcs)
    local source = {}
    local function emit(line) source[#source+1] = line end
    emit("return function(f,r,m,size,pc,left,cancall,ram)")
    emit("local addr,tmp,why")
    for j=1,f.n do emit("local "..reg(j).."=r["..j.."]") end
    local tree = regions.plan(f)
    tree.compact=info.compact and not traceLoop(f,tree)
    do
        regions.dispatch(emit,tree,0)
        for _,id in ipairs(f.blocks) do block(emit,f,id,tree,funcs,info) end
        if f.hi<f.len then emit("pc="..(f.hi+1)) end
    end
    emit("::stop::")
    for j=1,f.n do emit("r["..j.."]="..reg(j)) end
    emit("return pc,left,why end")
    local code = table.concat(source,"\n")
    info.bytes = info.bytes + #code
    local factory,problem = loadstring(code,"@d2/compiled")
    if not factory and problem:find("control structure too long",1,true) then return nil end
    assert(factory,problem)
    info.parts=info.parts+1
    setfenv(factory,safe)
    local run=factory()
    if tree.compact and jit and jit.off then
        jit.off(run)
        info.selective=info.selective+1
    end
    return run
end

local function dispatch(f,r,m,size,pc,left,cancall,ram)
    return f.parts[pc](f,r,m,size,pc,left,cancall,ram)
end

-- В LuaJIT есть предел дальности перехода. Режем по границам блоков,
-- учитывая объём встраиваемых функций. Пересечение границы сохраняет pc.
local part_limit=192
local function segments(f,funcs,checkpoint)
    local list,current,used = {},nil,0
    local weights,offsets,loops = {},{},{}
    local total = 0
    for index,id in ipairs(f.blocks) do
        if checkpoint and index%64==0 then checkpoint("split") end
        local last=f.finish[id]
        local tail=f.code[last]
        local weight=last-id+1
        if tail[1]=="call" and leaf(funcs[tail[3]]) then
            weight=weight+funcs[tail[3]].len*2
        end
        offsets[id],weights[id]=total,weight
        total=total+weight
        local to
        if tail[1]=="jmp" then to=tail[2]
        elseif compare[tail[1]] then to=tail[4] end
        if to and to<=id and total-offsets[to]<=part_limit then
            loops[to]=total-offsets[to]
        end
    end
    -- Сохраняем короткие циклы целиком, даже если придётся начать часть раньше
    for index,id in ipairs(f.blocks) do
        if checkpoint and index%64==0 then checkpoint("split") end
        local last,weight=f.finish[id],weights[id]
        if not current or used+(loops[id] or weight)>part_limit then
            current={n=f.n,types=f.types,start=f.start,code=f.code,finish=f.finish,
                len=f.len,blocks={}}
            list[#list+1]=current
            used=0
        end
        current.hi=last
        current.blocks[#current.blocks+1]=id
        used=used+weight
    end
    return list
end

return function(f,funcs,info,checkpoint)
    local list=segments(f,funcs,checkpoint)
    for _,part in ipairs(list) do
        local run=compile(part,info,funcs)
        if checkpoint then checkpoint("compile") end
        if not run then
            -- Предел генератора не мешает исполнению корректного образа
            f.fast,f.parts=nil,nil
            info.fallback=info.fallback+1
            return
        end
        if #list==1 then
            f.fast=run
        else
            f.parts=f.parts or {}
            for _,id in ipairs(part.blocks) do f.parts[id]=run end
            f.fast=dispatch
        end
    end
end
