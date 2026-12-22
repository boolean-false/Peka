-- Свой воспроизводимый генератор, не меняет общее состояние math.random в игре.
return function(lab)
    local VM = lab.vm
    -- В этом отдельном процессе покомандный эталон остаётся без JIT.
    jit.off(lab.reference,true)
    local seed = 95129*lab.round+179
    local function random(n)
        seed = (seed*48271)%2147483647
        return seed%n+1
    end
    local function pick(t) return t[random(#t)] end
    local edge = {-2147483648,-2147483647,-65536,-257,-1,0,1,7,31,32,63,255,65535,65536,
        123456789,2147483646,2147483647}
    local function integer()
        if random(2)==1 then return pick(edge) end
        return random(2147483646)*pick({1,-1})
    end
    local alu = {"add","sub","mul","mulh","mulhu","band","bor","bxor","shl","shr","sar"}
    local imm = {"addi","muli","andi","shli","shri","sari"}
    local branch = {"blt","bge","beq","bne","bltu","bgeu"}
    local mem = {"store8","store16","store32","load8","load8s","load16","load16s","load32"}
    local function randomop(d,x,y)
        local k=random(5)
        if k<=2 then return {pick(alu),d,x,y} end
        if k==3 then return {pick(imm),d,x,integer()} end
        if k==4 then return {"mov",d,y} end
        return {"iconst",d,integer()}
    end
    local function build(shape)
        local code = {}
        local function op(t) code[#code+1] = t end
        local reverse = random(3)==1
        local step = pick({1,1,2,3,4,8,16,128,65536})
        local start = pick({0,0,-1,-17,1,12,2147483630,-2147483648})
        local limit = pick({1,4,73,125,129,244,4096,2147483647})
        for i=1,6 do op({"iconst",i,integer()}) end
        op({"iconst",7,start})
        op({"iconst",8,limit})
        local head=#code+1
        for pc=1,random(16)+2 do
            local k = random(15)
            local a,b,c = random(6),random(6),random(6)
            if shape==1 and k<=4 then
                op({pick(mem),a,7,random(12)-5})
            elseif shape==2 and k<=3 then
                op({"andi",a,b,pick({0,1,7,31,63,127,255})})
                op({pick(mem),b,a,random(4)-1})
            elseif shape==3 and k<=5 then
                op({pick(branch),a,b,random(#code+2)})
            elseif shape==4 and k<=5 then
                op({"call",a,2,random(5)})
            elseif shape==5 and k<=3 then
                op({pick({"div","rem","udiv","urem"}),a,b,c})
            elseif shape==6 and k<=5 then
                op({"andi",6,b,127})
                op({pick(mem),a,6,random(8)-1})
            elseif shape==7 and k<=5 then
                op({"jmp",random(#code+1)})
            else
                op(randomop(a,b,c))
            end
        end
        op({"addi",7,7,step})
        if reverse then op({"store8",random(6),7,-1}) end
        op({"blt",7,8,head})
        op({"out",random(6)})
        op({"ret",random(6)})
        if shape==7 then
            for _,ins in ipairs(code) do if ins[1]=="jmp" then ins[2]=random(#code) end end
        end
        local leaf = {randomop(3,1,2),randomop(4,3,1),{"ret",random(4)}}
        return {{types="iiiiiiii",params=0,result="i",code=code},
                {types="iiii",params=2,result="i",code=leaf}}
    end

    local function compare(x,y)
        if x.steps~=y.steps or x.depth~=y.depth or x.status~=y.status or x.value~=y.value then return false end
        for i=1,x.depth do
            local a,b=x.stack[i],y.stack[i]
            if a.pc~=b.pc or a.fid~=b.fid then return false end
            for j=1,x.image.funcs[a.fid].n do if a.r[j]~=b.r[j] then return false end end
        end
        return x:read(0,x.size)==y:read(0,y.size)
    end
    local checked,ticks,batches,inline,loops = 0,0,0,0,0
    local trials = 700
    for i=1,trials do
        local program=build((i-1)%7+1)
        local size = pick({4,16,123,128,137,256,512})
        local ref=VM.prepare(program,"ref"):spawn(size)
        local ok,img=pcall(VM.prepare,VM.encode(program),"auto")
        if not ok then
            print("Серия",lab.round,"программа",i)
            error(img)
        end
        local m=img:spawn(size)
        batches=batches+img.info.batches
        inline=inline+img.info.inlined
        loops=loops+img.info.loops
        local bytes=string.rep(string.char(random(256)-1),size)
        ref:write(0,bytes)
        m:write(0,bytes)
        for turn=1,20 do
            local grant = turn%3==0 and random(4096) or random(46)-1
            local _,got
            if i%2==0 then _,got=m:slice(grant) else _,got=m:run(grant) end
            assert(got<=grant and (got>0 or grant==0))
            local _,cost = ref:run(i%2==0 and got or grant)
            if cost~=got or not compare(ref,m) then
                print("Серия",lab.round,"программа",i)
                print("ref",ref.status,ref.value,ref.steps,ref.stack[ref.depth].pc)
                print("auto",m.status,m.value,m.steps,m.stack[m.depth].pc)
                error("Расхождение на программе "..i..", шаг "..turn..", бюджет "..grant)
            end
            checked=checked+1
            ticks=ticks+cost
            if m.status=="halt" or m.status=="fault" then break end
        end
        if i%50==0 then collectgarbage("collect") end
    end
    lab.record("Серия",lab.round,"программ",trials,"состояний",checked,"команд",ticks,
        "циклов",loops,"пакетных",batches,"встроено вызовов",inline)
end
