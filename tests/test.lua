return function(lab)
    local VM = lab.vm
    local kernels = lab.load("kernels")
    local modes = {"auto"}
    local comparisons, programs, rejected, variants = 0,0,0,0
    local function expect_fail(f,...)
        local ok = pcall(f,...)
        assert(not ok,"Допущен некорректный ввод")
        rejected=rejected+1
    end
    local function check_eq(a,b,path)
        if type(a)=="table" and type(b)=="table" then
            for k,v in pairs(a) do check_eq(v,b[k],path.."/"..k) end
            for k in pairs(b) do assert(a[k]~=nil,path.."/"..k) end
        elseif a~=b and not (a~=a and b~=b) then
            if path:sub(-5)=="bytes" then error(path.." память отличается") end
            error(path.." "..tostring(a).." вместо "..tostring(b))
        end
    end
    local function check(name,prog,args,size,grants,init,depth,selected)
        programs=programs+1
        local ref = VM.prepare(prog,"ref")
        local machines = {}
        for _,mode in ipairs(selected or modes) do
            local image = VM.prepare(VM.encode(prog),mode)
            variants = variants+1
            machines[mode] = image:spawn(size,args,depth)
        end
        local expected = ref:spawn(size,args,depth)
        if init then
            expected:write(0,init)
            for _,m in pairs(machines) do m:write(0,init) end
        end
        for seq,g in ipairs(grants) do
            local a,u,v = expected:run(g)
            assert(u<=g and u>=0 and (a~="budget" or u==g))
            local snapshot = expected:snapshot()
            for mode,m in pairs(machines) do
                local path = name.."/"..mode.."/"..seq.."/"..g
                local kind,used,out=m:run(g)
                assert(kind==a and used==u and (out==v or (v~=v and out~=out)),path)
                check_eq(m:snapshot(),snapshot,path)
                comparisons=comparisons+1
            end
        end
        return expected
    end

    local function one(code,types,params,result)
        return {{code=code,types=types or "iiii",params=params or 0,result=result or "i"}}
    end
    local function reject(ins)
        expect_fail(VM.prepare,one({ins,{"ret",1}}))
    end
    reject({"iconst",0,42})
    reject({"iconst",2,3.14})
    reject({"iconst",2,math.huge})
    reject({"iconst",1,0/0})
    reject({"iconst",2,"1; error()"})
    reject({"store32",1,0,0})
    reject({"mul",1,2})
    reject({"shr",1,1,6})
    reject({"call",1,2,1})
    reject({"jmp",3})
    reject({"blt",1,2,-1})
    reject({"store32",1,2,2147483648})
    reject({"add",1,1,1,1})
    reject({"itod",1,2})
    reject({"oops",1})
    reject(setmetatable({"out",1},{}))
    expect_fail(VM.prepare,one({{"addi",1,1,1}}))
    expect_fail(VM.prepare,one({{"ret",1}},"d"))
    expect_fail(VM.prepare,one({{"ret",1}},"x"))
    expect_fail(VM.prepare,one({{"ret",1}},string.rep("i",65)))
    expect_fail(VM.prepare,one({{"call",1,1,4},{"ret",1}},"iiii",3))
    expect_fail(VM.prepare,one({{"call",1,1,2},{"ret",1}},"id",1))
    expect_fail(VM.prepare,one({{"mov",1,2},{"ret",1}},"id"))

    local codec=VM
    local fixture=lab.read("numbers.d2")
    local decoded=codec.decode(fixture)
    local rebuilt=VM.encode(decoded)
    for i=1,#fixture do
        assert(fixture:byte(i)==rebuilt:byte(i),"Расхождение при упаковке f64, байт "..i)
    end
    assert(VM.prepare(fixture):spawn(1):run(1000)=="halt")
    for _,k in ipairs(kernels) do
        local binary=VM.encode(k.program)
        assert(VM.encode(codec.decode(binary))==binary)
        assert(VM.prepare(binary).info.instructions>0)
    end
    local binary=VM.encode(kernels.calls.program)
    for i=0,#binary-1 do expect_fail(VM.prepare,binary:sub(1,i)) end
    expect_fail(VM.prepare,binary.."!")
    expect_fail(VM.prepare,binary:sub(1,16)..string.char(255)..binary:sub(18))
    expect_fail(VM.prepare,"D2IR"..string.char(1)..binary:sub(6))
    expect_fail(VM.prepare,"D2IR"..string.char(2)..string.rep("A",4194304))
    lab.record("Проверено эталонных f64",#decoded[1].code-1,"байт",#fixture)

    local prog = one({{"iconst",1,7},{"ret",1}})
    local img = VM.prepare(prog)
    prog[1].code[1][3]=33
    local machine = img:spawn(8)
    expect_fail(img.spawn,img,0)
    expect_fail(img.spawn,img,16,{3})
    expect_fail(img.spawn,img,16,{},0)
    expect_fail(machine.run,machine,-1)
    expect_fail(machine.run,machine,1.5)
    expect_fail(machine.write,machine,-1,"z")
    expect_fail(machine.read,machine,5,4)
    machine:write(1,"a\0bc")
    assert(machine:read(1,4)=="a\0bc" and machine:read(8,0)=="")
    assert(machine:run(1)=="budget" and machine:run(1)=="halt" and machine.value==7)
    lab.record("Отказов на некорректном вводе",rejected)

    local grants = {0,1,1,2,3,7,13,16,17,31,77,1024,32768,100000,100000}
    for _,k in ipairs(kernels) do
        local n = 4003
        local b = kernels.memory(n,k.name,lab.memory.allocate)
        local mem = lab.memory.read(b,0,k.name=="copy" and 1048576+n or n*4+4352)
        local m = check(k.name,k.program,{n},#mem,grants,mem)
        local x = k.direct(n,b.bytes)
        assert(m.status=="out" and m.value==x and m:read(0,#mem)==lab.memory.read(b,0,k.name=="copy" and 1048576+n or n*4+4352),k.name)
    end
    for grant=0,30 do
        check("вызов",kernels.calls.program,{3},1,{grant,2,1,100})
    end
    local recursive = one({
        {"iconst",2,1},{"bge",2,1,7},{"addi",3,1,-1},
        {"call",4,1,3},{"mul",1,1,4},{"ret",1},{"ret",2},
    },"iiii",1)
    assert(check("рекурсия",recursive,{9},8,grants).value==362880)
    assert(check("стек",recursive,{9},8,grants,nil,4).value=="stack")
    assert(check("вставка",kernels.calls.program,{4},8,{500},nil,1).value=="stack")
    local infinite = check("бесконечный цикл",one({{"jmp",1}}),{},1,{0,1,3,7,10000})
    assert(infinite.steps==10011 and infinite.status=="budget")
    local broken = one({
        {"iconst",1,0x76543210},{"store32",1,2,1},{"load8",3,2,4},
        {"store32",2,2,2},{"iconst",1,0},{"ret",1},
    })
    for grant=0,10 do
        local m = check("ошибка памяти",broken,{},5,{grant,8,7})
        assert(m.value=="memory" and m.steps==4 and m.stack[1].pc==4)
        assert(m:read(0,5)=="\0\16\50\84\118")
    end
    for _,offset in ipairs({-2147483648,-1,0,1,2147483647}) do
        for _,base in ipairs({-2147483648,-1,0,1,2147483647}) do
            check("адрес",one({{"load32",1,1,offset},{"ret",1}},"i",1),
                {base},5,{10},"ABCDE")
        end
    end
    local half = one({
        {"iconst",2,-128},{"store16",2,1,1},{"load8s",3,1,1},{"load16s",4,1,1},
        {"load16",2,1,1},{"ret",4}
    })
    local short = check("знак",half,{},3,{10})
    assert(short.value==-128 and short.stack[1].r[2]==65408 and short.stack[1].r[3]==-128)
    local faults = {
        {one({{"div",1,1,2},{"ret",1}}),"division"},
        {one({{"rem",1,1,2},{"ret",1}}),"division"},
        {one({{"ddiv",1,1,1},{"dtoi",2,1},{"ret",2}},"di"),"conversion"},
        {one({{"dconst",1,-1},{"sqrt",1,1},{"dtoi",2,1},{"ret",2}},"di"),"conversion"},
        {one({{"dconst",1,1e99},{"dtoi",2,1},{"ret",2}},"di"),"conversion"}
    }
    for i,case in ipairs(faults) do
        assert(check("сбой"..i,case[1],{},8,{10}).value==case[2])
    end

    local arithmetic = one({
        {"mul",3,1,2},{"muli",4,1,2147483647},{"shl",5,1,2},{"sar",6,1,2},
        {"shr",7,1,2},{"div",8,1,2},{"rem",9,1,2},{"sub",10,1,2},{"add",11,1,2},
        {"bltu",1,2,12},{"iconst",12,1},{"ret",3}
    },string.rep("i",12),2)
    for _,x in ipairs({-2147483648,-2147483647,-1,0,1,65536,2147483647}) do
        for _,y in ipairs({-2147483648,-74981,-1,1,32,2147483647}) do
            check("арифметика",arithmetic,{x,y},8,{64})
        end
    end
    local nested = one({
        {"iconst",1,19},{"iconst",2,0},{"iconst",3,0},
        {"addi",4,4,1},{"addi",3,3,1},{"blt",3,1,4},
        {"addi",2,2,1},{"blt",2,1,3},{"ret",4}
    })
    assert(check("вложенные циклы",nested,{},1,grants).value==361)
    local lateral = one({
        {"iconst",1,3},{"jmp",5},{"addi",2,2,1},{"addi",4,4,1},
        {"addi",3,3,1},{"blt",3,1,3},{"ret",4}
    })
    assert(check("вход в середину",lateral,{},1,{100}).value==2)
    local source={}
    for i=0,511 do source[i+1]=string.char((i*37+9)%251) end
    local initial=table.concat(source)
    for _,pair in ipairs({{0,0},{1,0},{0,1},{0,63},{0,64},{0,110},{127,1},{256,0},{-1,0},{0,320}}) do
        local copy=one({
            {"load8",3,2,pair[1]},{"store8",3,2,pair[2]},
            {"addi",2,2,1},{"blt",2,1,1},{"ret",3},
        },"iii",1)
        local fast=VM.prepare(copy)
        assert(fast.info.bulk==1)
        for _,span in ipairs({63,64,65,112,256}) do
            check("копирование",copy,{256},512,{span*4,1,10000},initial,nil,{"auto"})
        end
    end
    local counted=one({
        {"store8",3,2,0},{"addi",2,2,1},{"blt",2,1,1},{"ret",3}
    },"iii",3)
    for _,len in ipairs({1,63,64,65,127,256,257}) do
        check("заполнение",counted,{len,0,-13},256,{10000},nil,nil,{"auto"})
    end
    -- Частичные кванты, перекрытия и последний прочитанный регистр
    for _,step in ipairs({2,4}) do
        local width=step*8
        for _,value in ipairs({0,-1,-2139062144,0x12345678,0x4141,0x41414141}) do
            local paint=one({
                {"store"..width,3,2,1},{"addi",2,2,step},{"blt",2,1,1},{"ret",3}
            },"iii",3)
            assert(VM.prepare(paint).info.bulk==1)
            check("заливка слова",paint,{256,0,value},512,{111,2,7,5000},initial)
        end
        for _,src in ipairs({0,1,64,256}) do
            for _,dst in ipairs({0,1,2,4,63,64,129,256,257}) do
                local op=step==2 and dst%2==0 and "load16s" or "load"..width
                local word=one({
                    {op,3,2,src},{"store"..width,3,2,dst},
                    {"addi",2,2,step},{"blt",2,1,1},{"ret",3}
                },"iii",1)
                assert(VM.prepare(word).info.bulk==1)
                for _,grant in ipairs({64/step*4-1,64/step*4,128/step*4+1,10000}) do
                    check("перенос слов",word,{256},512,{grant,2,1,5000},initial)
                end
            end
        end
    end
    local wrap=one({
        {"addi",2,2,3},{"addi",3,3,7},{"blt",2,1,1},{"ret",3}
    },"iii",2)
    check("переполнение",wrap,{2147483647,2147483646},1,{1,2,17,1000})
    local second=one({
        {"andi",5,2,7},{"add",5,5,4},{"load8",6,5,0},{"store8",6,3,0},
        {"addi",3,3,2},{"addi",2,2,1},{"blt",2,1,1},{"ret",6}
    },"iiiiii",4)
    for _,address in ipairs({0,1,254,255,503,504,505,-1,2147483647}) do
        check("диапазон",second,{256,0,1,address},512,{513,2,7,5000},initial,nil,{"auto"})
    end
    local writer = {
        {types="iiii",params=2,result="i",code={
            {"call",3,2,2},{"addi",2,2,4},{"blt",2,1,1},{"ret",3}
        }},
        {types="iii",params=1,result="i",code={
            {"iconst",2,87},{"store8",2,1,0},{"load32",3,1,1},{"ret",3}
        }},
    }
    local fast=VM.prepare(writer)
    assert(fast.info.batches==1 and fast.info.inlined==1)
    for _,grant in ipairs({0,1,2,3,7,8,11,45,300,999,1700}) do
        for _,size in ipairs({5,25,61,64,65,123,128,321,512}) do
            local m=check("границы вызова",writer,{128,0},size,{grant,1,1000},initial:sub(1,size),
                nil,{"auto"})
            if size<=128 then
                assert(m.value=="memory" and m.depth==2 and m.stack[2].pc==3)
                assert(m:read(math.floor((size-1)/4)*4,1)=="W")
            end
        end
    end
    local timer=fast:spawn(512,{128,0})
    local baseline=VM.prepare(writer,"ref"):spawn(512,{128,0})
    for i=1,512 do
        local grant=(i*17)%47+1
        local reason,used=timer:slice(grant)
        assert(used>0 and used<=grant)
        assert(baseline:run(used)==reason)
        check_eq(timer:snapshot(),baseline:snapshot(),"остаток кванта")
        comparisons=comparisons+1
        if reason=="halt" then break end
    end
    assert(timer.status=="halt")
    lab.load("mixed")(lab)
    lab.record("Сценариев",programs,"вариантов",variants,"сравнений состояния",comparisons)
end
