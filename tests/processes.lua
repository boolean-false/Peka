-- Ядро из двух команд позволяет проверить границы портов без сборки ОС
return function(lab)
    local vm=lab.vm
    local function image(code,ram,data)
        return vm.encode({{types="iiii",params=0,result="i",code=code}},{ram=ram,data=data or ""})
    end
    local function put(n)
        local f=math.floor
        return string.char(n%256,f(n/256)%256,f(n/65536)%256,f(n/16777216)%256)
    end
    local root=vm.prepare(image({{"sys",2,32,1},{"jmp",1}},65536))
    local pool=lab.pool.new(root,131072)
    local pc=pool:acquire("tasks")
    pc.hardware=lab.hardware.configure(lab.hardware.factory)
    local now=1
    pc:startClock(function() return now end)
    pc.bus=lab.bus.new(pc,pc.hardware,nil,nil)
    pc.bios={pool=pool,loader=vm.loader}
    assert(pool:boot(pc,root,pc.bus.drive)==0)
    local cpu=pc.cpu
    local function request(op,id,addr,n,value,flags)
        cpu:write(0,put(32)..put(2)..put(op)..put(id)..put(addr or 0)..put(n or 0)..put(value or 0)..put(flags or 0))
        if cpu.stack[1].pc==2 then pc:run(1) end
        for i=1,1000 do
            local grant=i==1 and 1 or 7
            local state,used=pc:run(grant)
            assert(state=="budget" and used<=grant)
            if cpu.status=="budget" and cpu.stack[1].pc==2 then return cpu.stack[1].r[2] end
        end
        error("Нет ответа на команду "..op)
    end
    local function spawn(id,data,rights)
        cpu:write(128,data)
        return request(1,id,128,#data,0,rights)
    end
    local function run(id,grant) return request(2,id,1024,32800,grant or 50) end
    local client=image({{"sys",2,23,1},{"sys",3,32,1},{"sys",4,33,1},{"ret",4}},16384,
        put(1)..put(99)..put(0)..put(0)..put(0)..put(32)..put(4)..put(3).."TEST")
    assert(request(5,0)==65536)
    pc.inputMode=3
    assert(request(7,0,0,0,0,16)==-2 and request(7,0,0,0,0,1)==0 and pc.inputMode==3)
    assert(request(7,0,0,0,0,2)==0 and pc.inputMode==0)
    assert(spawn(1,("a"):rep(32))==-9 and pool.bytes==65536)
    assert(spawn(1,client,16)==-2 and spawn(17,client)==-2)
    assert(spawn(1,client,1)==0 and spawn(2,client,1)==0 and pc.system.slots[2].rights==1)
    assert(not pc:pressPower(),"Дочерние процессы не включают обработку Power")
    assert(request(6,2,0,0,0,16)==-2 and request(6,2)==0 and pc.system.slots[2].rights==0)
    pc:keyboard(1,1)
    assert(request(6,2,0,0,0,2)==0 and pc.keyboardState.count==0)
    assert(pc.keyboardState[1].mask==1 and #pc.keyboardState[1]==0)
    pc:keyboard(0,1)
    assert(request(6,2)==0)
    local large=image({{"ret",1}},32769)
    assert(spawn(3,large)==-14 and request(5,0)==32768)
    assert(request(9,0,128,#large)==32769 and pool.bytes==98304 and not pc.system.slots[3])
    assert(request(9,1,128,#large)==-2 and request(9,0,128,17)==-9)
    local ram=pc.hardware.ram
    pc.hardware.ram=131072
    assert(spawn(3,large)==-10 and cpu:read(20,8)==put(32768)..put(32769))
    assert(request(5,0)==32768)
    pc.hardware.ram=ram
    assert(run(1,1)==0 and run(2)==3 and cpu:read(1056,4)=="TEST")
    local a,b=pc.system.slots[1].cpu,pc.system.slots[2].cpu
    assert(a.image==b.image and a.owner~=b.owner)
    assert(b.stack[1].r[2]==-1 and b.stack[1].r[3]==-1)
    assert(request(3,2,1056,4,0)==-2 and run(2)==-2)
    cpu:write(1056,"ABC")
    assert(request(3,2,1056,3,-7)==0 and b:read(32,4)=="ABCT" and a:read(32,4)=="TEST")
    assert(run(2)==1 and cpu:read(24,4)==put(-7))
    assert(request(4,2)==0 and request(4,1)==0 and pool.bytes==65536)
    assert(not next(pc.system.slots))
    -- Даже с доступом ко всем обычным устройствам питание меняет только ядро
    local power=image({{"iconst",1,2},{"sys",2,39,1},{"ret",2}},32)
    assert(spawn(1,power,15)==0 and pc.keyboardState.count==0 and run(1)==1 and not pc.powerRequest)
    assert(cpu:read(24,4)==put(-1) and request(4,1)==0)
    local video=image({{"iconst",1,-1},{"sys",2,36,1},{"ret",2}},32)
    pc.hardware.raster=true
    for rights=0,1 do
        assert(spawn(1,video,rights)==0 and run(1)==1)
        local result=cpu:read(24,4)
        if rights==0 then assert(result==put(-1))
        else assert(result~=put(-1) and result~=put(0)) end
        assert(request(4,1)==0)
    end
    local mask=image({{"sys",2,1,1},{"sys",3,1,1},{"sys",4,23,1},{"ret",4}},16)
    assert(spawn(16,mask,2)==0 and run(16,1)==0)
    assert(pc.system.slots[16].cpu.stack[1].r[2]==-1)
    assert(request(6,16,0,0,0,8)==0 and run(16)==1 and #pc.serial==1)
    assert(cpu:read(24,4)==put(-1) and request(4,16)==0)
    for _,sample in ipairs({
        {{{"trap",9}},-207},
        {{{"load32",1,1,13},{"ret",1}},-201},
        {{{"div",1,1,1},{"ret",1}},-202}
    }) do
        assert(spawn(1,image(sample[1],16))==0 and run(1)==2)
        assert(cpu:read(24,4)==put(sample[2]) and request(4,1)==0)
    end
    local conversion=vm.encode({{types="di",params=0,result="i",
        code={{"dconst",1,2147483648},{"dtoi",2,1},{"ret",2}}}},{ram=16})
    assert(spawn(1,conversion)==0 and run(1)==2)
    assert(cpu:read(24,4)==put(-203) and request(4,1)==0)
    assert(spawn(1,image({{"iconst",1,100},{"sys",2,10,1},{"ret",2}},16))==0)
    assert(run(1)==4 and run(1)==4 and not pc.wakeAt)
    now=now+0.2
    assert(run(1)==1 and request(4,1)==0)
    assert(spawn(1,image({{"jmp",1}},65536))==0 and run(1,103)==0)
    assert(pc.system.slots[1].cpu.steps==103)
    pool:clear()
    assert(pool.bytes==0)
    lab.record("Процессы","кванты, квота, память, вызов ядра, отказ в прямом доступе к диску, сон и авария")
end
