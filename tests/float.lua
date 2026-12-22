-- Независимый эталон IEEE 754 записан Python в команде numbers()
return function(lab)
    local vm=lab.vm
    local function fn(code,types)
        return {{code=code,types=types or "di",params=0,result="i"}}
    end
    local bytes=lab.read("numbers.d2")
    local count=#vm.decode(bytes)[1].code-1
    local image=vm.encode(fn({{"loadf64",1,2,1},{"storef64",1,2,9},{"ret",2}}),{ram=17})
    assert(bytes:byte(5)==2 and image:byte(5)==3)
    assert(vm.encode(vm.decode(image))==image)
    assert(not pcall(vm.decode,bytes:sub(1,5)..image:sub(6)))
    assert(not pcall(vm.encode,fn({{"storef64",1,2,0},{"ret",2}},"ii")))
    assert(not pcall(vm.encode,fn({{"loadf64",1,1,0},{"ret",2}})))
    for _,mode in ipairs({"ref","auto"}) do
        local compiled=vm.prepare(image,mode)
        local function check(input,expected)
            local cpu=compiled:spawn()
            cpu:write(1,input)
            assert(cpu:run(1)=="budget" and cpu:read(9,8)==string.rep("\0",8))
            assert(cpu:run(2)=="halt" and cpu:read(9,8)==(expected or input),"Ошибка чтения f64 в "..mode)
            local fast=compiled:spawn()
            fast:write(1,input)
            assert(fast:run(3)=="halt" and fast:read(9,8)==(expected or input))
        end
        for i=1,count do
            local start=26+10*(i-1)
            check(bytes:sub(start,start+7))
        end
        check(string.rep("\0",6).."\240\127")
        check(string.rep("\0",6).."\240\255")
        check("\1"..string.rep("\0",5).."\240\127",string.rep("\0",6).."\248\127")
        for _,op in ipairs({"loadf64","storef64"}) do
            for _,offset in ipairs({-1,1}) do
                local binary=vm.encode(fn({{op,1,2,offset},{"ret",2}}),{ram=8,data="12345678"})
                local m=vm.prepare(binary,mode):spawn()
                assert(m:run(3)=="fault" and m.value=="memory" and m:read(0,8)=="12345678")
            end
        end
    end
    local raw=lab.read("numbers32.bin")
    local code={{"loadf64",1,2,0},{"fround",3,1},{"storef64",3,2,8},
                {"fbits",4,1},{"store32",4,2,16},{"fvalue",3,4},{"storef64",3,2,20},{"ret",2}}
    local single=vm.encode(fn(code,"didi"),{ram=28})
    assert(single:byte(5)==4 and vm.encode(vm.decode(single))==single)
    assert(not pcall(vm.decode,image:sub(1,5)..single:sub(6)))
    assert(not pcall(vm.decode,single:sub(1,5)..image:sub(6)))
    assert(not pcall(vm.encode,fn({{"fround",2,1},{"ret",2}})))
    for _,mode in ipairs({"ref","auto"}) do
        local compiled=vm.prepare(single,mode)
        for i=1,#raw,20 do
            local input=raw:sub(i,i+7)
            local bits,wide=raw:sub(i+8,i+11),raw:sub(i+12,i+19)
            local cpu=compiled:spawn()
            cpu:write(0,input)
            if i%3==0 then assert(cpu:run(3)=="budget" and cpu:read(8,8)==wide) end
            assert(cpu:run(8)=="halt" and cpu:read(8,20)==wide..bits..wide,mode.." f32 "..i)
        end
    end
    -- Фрагменты большого образа используют общие функции чтения и записи.
    -- Сверяем границы блока, остановку внутри него и невыравненные адреса
    local many=fn({{"iconst",2,-1234567},{"store32",2,1,1},{"load32",3,1,1},
        {"store16",3,1,5},{"load16",4,1,5},{"load16s",5,1,5},{"fvalue",6,2},
        {"fround",6,6},{"jmp",10},{"store32",4,1,7},{"store32",5,1,11},
        {"load32",2,1,13},{"ret",3}},"iiiiid")
    for i=2,512 do
        many[i]={code={{"fvalue",2,1},{"fround",2,2},{"ret",1}},types="id",params=0,result="i"}
    end
    local compact=vm.encode(many,{ram=16})
    local fast,slow=vm.prepare(compact),vm.prepare(compact,"ref")
    assert(fast.info.compact and fast.info.fallback==0)
    for _,grant in ipairs({1,3,9,10,12,16}) do
        local a,b=fast:spawn(),slow:spawn()
        repeat
            local state,used=a:slice(grant)
            assert(used>0 and used<=grant)
            if grant==10 and a.steps<=10 then assert(used==9) end
            assert(b:run(used)==state and a.steps==b.steps and a.stack[1].pc==b.stack[1].pc)
            assert(a:read(0,16)==b:read(0,16))
            for i=1,6 do
                local x,y=a.stack[1].r[i],b.stack[1].r[i]
                assert(x==y or x~=x and y~=y)
            end
        until state~="budget"
        assert(a.status=="fault" and a.value=="memory" and b.value==a.value)
    end
    lab.record("Большой образ","сверены границы блоков и обращения к памяти")
    lab.record("D2IR v4, binary32","значений",#raw/20)
    lab.record("D2IR v3, память f64","значений",count+3)
end
