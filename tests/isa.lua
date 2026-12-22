-- Дополнительные инструкции D2IR v2 проверяем по внешним данным и побайтно
return function(lab)
    local vm=lab.vm
    local function fn(code,types,params)
        return {code=code,types=types or "iii",params=params or 0,result="i"}
    end
    local function reject(f,...) assert(not pcall(f,...),"Нужен отказ") end
    local main=fn({{"iconst",1,123},{"sys",1,7,1},{"addi",1,1,1},{"ret",1}})
    local unused=fn({{"ret",1}})
    local program={unused,main}
    local data="Peka\0"
    local raw=vm.encode(program,{entry=2,ram=512,data=data})
    assert(raw==vm.encode(vm.decode(raw)))
    reject(vm.encode,program,{entry=0})
    reject(vm.encode,program,{entry=3})
    reject(vm.encode,program,{ram=2,data=data})
    reject(vm.encode,program,{ram=67108865})
    reject(vm.encode,{fn({{"sys",1,-1,1},{"ret",1}})})
    reject(vm.encode,{fn({{"sys",1,65536,1},{"ret",1}})})
    reject(vm.encode,{fn({{"calli",1,2,1,4},{"ret",1}})})
    reject(vm.encode,{fn({{"calli",1,2,3,2},{"ret",1}}),fn({{"ret",1}},"ii",2)})

    local rows=lab.read("integer.txt")
    local arithmetic=vm.encode({fn({
        {"mul",3,1,2},{"mulh",4,1,2},{"mulhu",5,1,2},{"udiv",6,1,2},{"urem",7,1,2},{"ret",3}
    },"iiiiiii",2)})
    local inputs={}
    for line in rows:gmatch("[^\n]+") do
        local row={}
        for n in line:gmatch("%-?%d+") do row[#row+1]=tonumber(n) end
        assert(#row==7)
        inputs[#inputs+1]=row
    end
    assert(#inputs>1000)
    local moved=0
    local bytes={}
    for i=1,512 do bytes[i]=string.char((i*57+13)%256) end
    local initial=table.concat(bytes)
    for _,mode in ipairs({"ref","auto"}) do
        for _,op in ipairs({"halt","trap"}) do
            local terminal=vm.encode({fn({{"call",1,2,1},{"ret",1}}),
                fn({{"iconst",1,42},{op,1}})})
            assert(terminal:byte(5)==3 and vm.encode(vm.decode(terminal))==terminal)
            reject(vm.decode,raw:sub(1,5)..terminal:sub(6))
            local child=vm.prepare(terminal,mode):spawn()
            assert(child:run(2)=="budget" and child.depth==2)
            local state,used,value=child:run(5)
            assert(used==1 and child.depth==2)
            if op=="halt" then assert(state=="halt" and value==42)
            else assert(state=="fault" and value=="trap") end
            assert(select(2,child:run(5))==0)
        end
        -- Буфер setjmp лежит в обычной памяти. Гость может повредить любую его часть
        local jump=vm.encode({fn({{"capture",2,1},{"beq",2,3,4},{"ret",2},
            {"unwind",1,3},{"ret",3}},"iii",1)},{ram=528})
        assert(jump:byte(5)==4 and vm.encode(vm.decode(jump))==jump)
        local jumps=vm.prepare(jump,mode)
        for _,address in ipairs({1,-1,2147483647}) do
            local bad=jumps:spawn(nil,{address})
            assert(bad:run(1)=="fault" and bad.value=="memory")
        end
        for _,at in ipairs({0,8}) do
            local bad=jumps:spawn(nil,{0})
            assert(bad:run(1)=="budget")
            bad:write(at,string.rep("\0",8))
            assert(bad:run(5)=="fault" and bad.value=="context")
        end
        local resumed=jumps:spawn(nil,{0})
        for i=1,4 do assert(resumed:run(1)=="budget") end
        assert(resumed:run(1)=="halt" and resumed.value==1)

        local image=vm.prepare(raw,mode)
        reject(image.spawn,image,511)
        local m=image:spawn()
        assert(m:read(0,512)==data..string.rep("\0",512-#data))
        reject(m.resume,m,0)
        local status,used,port=m:run(500)
        assert(status=="wait" and used==2 and port==7 and m.argument==123)
        local again,ticks=m:slice(10)
        assert(again=="wait" and ticks==0 and m.steps==2)
        reject(m.resume,m,0.5)
        reject(m.resume,m,2147483648)
        m:resume(41)
        assert(m:run(10)=="halt" and m.value==42 and m.steps==4)
        reject(m.resume,m,10)
        local a=vm.prepare(arithmetic,mode)
        for i,row in ipairs(inputs) do
            local c=a:spawn(1,{row[1],row[2]})
            assert(c:run(6)=="halt")
            for j=3,7 do
                assert(c.stack[1].r[j]==row[j],"Арифметика "..mode.." строка "..i.." регистр "..j)
            end
        end
        local zero=a:spawn(1,{42,0})
        assert(zero:run(6)=="fault" and zero.value=="division" and zero.steps==4)

        local tablecall=vm.prepare(vm.encode({
            fn({{"calli",2,1,2,2},{"ret",2}},"ii",2),
            fn({{"addi",1,1,1},{"ret",1}},"i",1),
            fn({{"muli",1,1,2},{"ret",1}},"ii",1),
            fn({{"ret",1}},"i",0)
        }),mode)
        for _,id in ipairs({-1,0,1,2,3,4,5}) do
            local cpu=tablecall:spawn(1,{id,21})
            cpu:run(20)
            if id==2 or id==3 then
                assert(cpu.status=="halt" and cpu.value==(id==2 and 22 or 42) and cpu.steps==4)
            else
                assert(cpu.status=="fault" and cpu.value=="signature" and cpu.steps==1)
            end
        end
        for _,op in ipairs({"move","fill"}) do
            local img=vm.prepare(vm.encode({fn({{op,1,2,3},{"ret",3}},"iii",3)}),mode)
            for _,pair in ipairs({{0,0},{1,0},{0,1},{30,125},{231,100},{512,512},{0,-1},{-1,0}}) do
                for _,n in ipairs({-1,0,1,2,63,64,65,128,255,281,511,512,513,2147483647}) do
                    local dst,src=pair[1],pair[2]
                    local cpu=img:spawn(512,{dst,src,n})
                    cpu:write(0,initial)
                    local state,cost=cpu:run(1)
                    if dst<0 or n<0 or dst+n>512 or (op=="move" and (src<0 or src+n>512)) then
                        assert(state=="fault" and cost==1 and cpu.value=="memory")
                        assert(cpu:read(0,512)==initial)
                    else
                        local piece=op=="move" and initial:sub(src+1,src+n) or string.rep(string.char(src%256),n)
                        assert(state=="budget" and cost==1)
                        assert(cpu.progress==(n>64 and 64 or 0))
                        while cpu.status=="budget" do cpu:slice(2) end
                        assert(cpu.status=="halt" and cpu.steps==1+math.max(1,math.ceil(n/64)))
                        local expected=initial:sub(1,dst)..piece..initial:sub(dst+n+1)
                        assert(cpu:read(0,512)==expected)
                        -- Полная пересылка внутри блока с выходом точно перед ret
                        local whole=img:spawn(512,{dst,src,n})
                        whole:write(0,initial)
                        local state,cost=whole:run(cpu.steps-1)
                        assert(state=="budget" and cost==cpu.steps-1 and whole.progress==0)
                        assert(whole:read(0,512)==expected and whole:run(1)=="halt")
                    end
                    moved=moved+1
                end
            end
        end
    end
    lab.record("D2IR v2","пар целых",#inputs,"проверок move и fill",moved,"запрос и косвенный вызов прошли")
end
