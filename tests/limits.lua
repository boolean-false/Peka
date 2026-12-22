return function(lab)
    local VM=lab.vm
    local function stress(name,program,steps)
        local binary=VM.encode(program)
        local before=lab.time()
        local img=VM.prepare(binary)
        local elapsed=lab.time()-before
        assert(img.info.parts>1 and img.info.fallback==0)
        local resume=VM.loader(binary)
        local times,total={},0
        local staged
        repeat
            local t=lab.time()
            staged=resume()
            local dt=lab.time()-t
            total=total+dt
            times[#times+1]=dt*1e3
        until staged
        table.sort(times)
        assert(staged.info.bytes==img.info.bytes)
        local cpu=img:spawn(1024)
        local s,count,x=cpu:run(steps)
        local r=VM.prepare(program,"ref"):spawn(1024)
        local slow=staged:spawn(1024)
        local left=steps
        local index=1
        local pattern={1,127,255,1,1,257,1000,513}
        repeat
            local budget=math.min(left,pattern[index])
            index=index%#pattern+1
            local expected,cost,result=r:run(budget)
            local reason,used,ret=slow:run(budget)
            assert(reason==expected and cost==used and ret==result and r.depth==slow.depth)
            assert(r:read(0,1024)==slow:read(0,1024))
            for z=1,r.depth do
                local a,b=r.stack[z],slow.stack[z]
                assert(a.pc==b.pc and a.fid==b.fid)
                for j=1,#program[a.fid].types do assert(a.r[j]==b.r[j]) end
            end
            left=left-cost
        until left==0 or r.status~="budget"
        assert(s==r.status and count==r.steps and x==r.value and r:read(0,1024)==cpu:read(0,1024))
        lab.record(name,"частей",img.info.parts,"команд",count,
            string.format("загрузка %.2f мс   по частям %.2f мс   p99 части %.3f мс",
            elapsed*1e3,total*1e3,times[math.ceil(#times*0.99)]))
    end
    local long,jumps,calls,leaves={},{},{},{}
    for i=1,1023 do
        long[i]={"store32",1,2,i%1020}
        jumps[i]={"jmp",i+1}
        calls[i]={"call",1,2,1}
    end
    for i=1,15 do leaves[i]={"mul",1,1,1} end
    leaves[16]={"ret",1}
    long[1024]={"ret",1}
    jumps[1024]={"ret",1}
    calls[1024]={"ret",1}
    local function fn(code) return {types=string.rep("i",64),code=code,params=0,result="i"} end
    stress("записи",{fn(long)},4096)
    stress("переходы",{fn(jumps)},4096)
    stress("вызовы",{fn(calls),{types=string.rep("i",16),code=leaves,params=1,result="i"}},30000)
    local program={}
    for i=1,16 do program[i]=fn(long) end
    stress("16 функций",program,4096)
    local loop={{"iconst",1,4}}
    for j=2,991 do loop[j]={"addi",4,4,1} end
    loop[992]={"addi",2,2,1}
    loop[993]={"blt",2,1,2}
    loop[994]={"ret",4}
    stress("дальний цикл",{fn(loop)},4096)
    local exact={}
    for i=1,4095 do exact[i]={"addi",1,1,1} end
    exact[4096]={"ret",1}
    local maximum=VM.prepare(VM.encode({fn(exact)})):spawn()
    assert(maximum:run(4096)=="halt" and maximum.value==4095)
    exact[4097]={"ret",1}
    assert(not pcall(VM.encode,{fn(exact)}))
    local functions={}
    local tiny={types="i",params=0,result="i",code={{"ret",1}}}
    for i=1,4096 do functions[i]=tiny end
    local many=VM.prepare(VM.encode(functions,{entry=4096}),"ref"):spawn()
    assert(many:run(1)=="halt")
    functions[4097]=tiny
    assert(not pcall(VM.encode,functions))
    assert(not pcall(VM.loader("неверный файл")))
    lab.record("Границы","4096 команд и 4096 функций, превышения отклонены")
end
