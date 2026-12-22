return function(lab)
    local Disk=lab.sectors
    local function store()
        local files={}
        local backend={fresh=true,files=files}
        backend.read=function(k)
            if backend.short==k and backend.left>0 then
                backend.left=backend.left-1
                return nil,-6
            end
            return files[k]
        end
        backend.remove=function(k) files[k]=nil end
        backend.write=function(k,s)
            if backend.quota then return -7 end
            if backend.failed==k then s=s:sub(1,8) end
            files[k]=s
            backend.fresh=false
            return 0
        end
        return backend
    end
    local s=store()
    local d=assert(Disk.open(s,262144))
    local a,b=string.rep("A",512),string.rep("B",512)
    local z=string.rep("\0",512)
    assert(d:transfer(262143,1)==z and not next(s.files))
    assert(not d:transfer(-1,1) and not d:transfer(262143,2))
    assert(not d:transfer(0,0) and not d:transfer(0,33))
    assert(not d:transfer(0,1,"") and not d:transfer(4294967295,1))
    assert(d:transfer(31,2,a..b))
    assert(d:transfer(30,4)==z..a..b..z)
    assert(d:transfer(262143,1,b))
    assert(d:transfer(262142,2)==z..b)
    s.failed="p2_2"
    assert(select(2,d:transfer(31,2,b..a))==-6)
    assert(d:transfer(31,2)==a..b)
    d:close()
    d=assert(Disk.open(s,262144))
    assert(d:transfer(31,2)==a..b and d:transfer(262143,1)==b)
    local prior=s.files.h1
    s.failed="h1"
    assert(select(2,d:transfer(31,2,b..a))==-6)
    d=assert(Disk.open(s,262144))
    assert(d.recovery and d:transfer(31,2)==a..b and select(2,d:transfer(31,2,b..a))==-5)
    s.files.h1=prior
    s.failed=nil
    d=assert(Disk.open(s,262144))
    assert(d:transfer(31,2,b..a))
    assert(d:transfer(31,2)==b..a)
    s.readonly=true
    assert(select(2,d:transfer(0,1,a))==-5)
    s.readonly,s.quota=false,true
    assert(select(2,d:transfer(0,1,a))==-7)
    s.quota=false
    assert(d:transfer(31,2,z..z))
    assert(d:transfer(31,2)==z..z)
    assert(not Disk.open(s,2880))
    s.files.h0=s.files.h0:sub(1,-2)
    d=assert(Disk.open(s,262144))
    assert(d:transfer(31,2)==b..a)
    s.files.p2_2=s.files.p2_2:sub(2).."!"
    d=assert(Disk.open(s,262144))
    assert(select(2,d:transfer(31,2))==-6)
    s.files.h1="broken"
    assert(not Disk.open(s,262144))

    -- Короткое чтение при подключении и сразу после записи индекса
    local t=store()
    d=assert(Disk.open(t,256))
    assert(d:transfer(31,2,a..a))
    t.short,t.left="h0",1
    assert(d:transfer(31,2,b..b) and d.generation==2)
    t.left=1
    d=assert(Disk.open(t,256))
    -- После обрыва третьей записи резервный индекс должен вернуть обе A
    t.failed="p2_3"
    assert(select(2,d:transfer(31,2,string.rep("C",1024)))==-6)
    local saved=t.files.h0
    t.files.h0,t.failed="broken",nil
    local rescue=assert(Disk.open(t,256))
    assert(rescue.recovery and rescue:transfer(31,2)==a..a)
    t.files.h0=saved
    d=assert(Disk.open(t,256))
    assert(d:transfer(128,1,a) and d:transfer(31,2)==b..b)
    t.short,t.left="h1",2
    assert(not Disk.open(t,256))
    d=assert(Disk.open(t,256))
    t.short,t.left="h0",2
    assert(select(2,d:transfer(31,2,a..a))==-6)
    assert(d.uncertain and select(2,d:transfer(31,2))==-6)
    assert(select(2,d:transfer(128,1,z))==-6)
    assert(Disk.open(t,256):transfer(31,2)==a..a)
    local gc=store()
    d=assert(Disk.open(gc,128))
    assert(d:transfer(0,1,a) and d:transfer(0,1,b))
    assert(gc.files.p1_1 and gc.files.p1_2)
    d=assert(Disk.open(gc,128))
    assert(d:transfer(32,1,b))
    assert(not gc.files.p1_1 and gc.files.p1_2)
    assert(d:transfer(0,1,a) and d:transfer(0,1,b))
    assert(d:transfer(0,1)==b and gc.files.p1_1 and not gc.files.p1_2 and gc.files.p1_3)
    assert(d:transfer(0,1,z) and d:transfer(32,1,z))
    assert(not gc.files.p1_1 and not gc.files.p1_2 and not gc.files.p1_3)
    lab.record("Сектора","границы, нули, квота, две страницы, обрыв записи и восстановление индекса")

    -- Стирание исходных данных должно пережить повторное открытие диска
    local factory=store()
    factory.base=a:rep(32)..b
    d=assert(Disk.open(factory,128))
    assert(d:transfer(31,3)==a..b..z and not next(factory.files))
    assert(d:transfer(0,32,z:rep(32)))
    assert(d:transfer(33,1,a))
    d:close()
    d=assert(Disk.open(factory,128))
    assert(d:transfer(0,32)==z:rep(32) and d:transfer(32,3)==b..a..z)
    assert(factory.base==a:rep(32)..b)
    lab.record("Заводская основа","разреженное чтение, замена нулями и сохранение изменённых страниц")

    -- Детерминированное сравнение с плоской моделью с частым закрытием носителя
    local media,model=store(),{}
    for i=1,97 do model[i]=z end
    local seed=57
    local function random(m)
        seed=seed*16807%2147483647
        return seed%m
    end
    for i=1,180 do
        if i%7==1 then d=assert(Disk.open(media,#model)) end
        local n=random(32)+1
        local index=random(#model-n+1)+1
        if random(2)==0 then
            for j=index,index+n-1 do model[j]=string.rep(string.char(random(256)),512) end
            assert(d:transfer(index-1,n,table.concat(model,"",index,index+n-1)))
        else
            assert(d:transfer(index-1,n)==table.concat(model,"",index,index+n-1))
        end
    end

    local function word(n)
        local f=math.floor
        return string.char(n%256,f(n/256)%256,f(n/65536)%256,f(n/16777216)%256)
    end
    local function request(handle,op,gen,sector,n,addr)
        return word(32)..word(1)..word(handle)..word(op)..word(gen)..word(sector)..word(n)..word(addr)
    end
    local function exercise(mode,eject)
        local code={{"sys",2,22,1},{"sys",3,23,1},{"sys",4,23,1},{"ret",4}}
        local blob=lab.vm.encode({{types="iiii",params=0,result="i",code=code}},{ram=16416})
        local pc=lab.computer.new(lab.vm.prepare(blob,mode))
        local cpu=pc.cpu
        local disk=assert(Disk.open(store(),2880))
        local bus=lab.bus.new(pc,lab.hardware.configure(lab.hardware.factory),nil,disk)
        pc.bus=bus
        local dev=bus.drive
        local handle,gen=dev.handle,dev.generation
        local function req(op,sector,n,addr)
            return request(handle,op,gen,sector,n,addr)
        end
        local function direct(port,desc)
            cpu:write(0,desc)
            return bus:request(cpu,port,0)
        end
        assert(bus:request(cpu,22,-1)==-2 and bus:request(cpu,23,cpu.size-31)==-2)
        assert(direct(23,request(0,1,1,0,1,32))==-4)
        assert(direct(23,req(1,0,1,32):sub(1,4)..word(2))==-2)
        assert(direct(23,word(0))==-2)
        assert(direct(23,req(2,2879,2,32))==-2)
        assert(direct(23,req(2,0,32,33))==-2)
        assert(direct(23,req(1,0,1,4294967295))==-2)
        assert(direct(23,req(3,0,0,0))==0)
        assert(direct(22,req(1,0,1,32):sub(1,8)..word(4294967295))==-1)
        cpu:write(0,word(32)..word(1)..word(3))
        assert(pc:run(1)=="budget")
        assert(cpu:read(12,20)==word(handle)..word(6)..word(7)..word(2880)..word(gen))
        cpu:write(0,req(2,17,32,32)..a:rep(32))
        assert(pc:run(1)=="budget" and cpu.status=="wait" and pc.pending)
        assert(disk:transfer(17,1)==z)
        cpu:write(0,req(2,81,1,32))
        local elapsed=1
        while pc.pending do
            local state,used=pc:run(7)
            assert(state=="budget" and used>0 and used<=7)
            elapsed=elapsed+used
        end
        assert(elapsed==256 and disk:transfer(17,32)==a:rep(32) and disk:transfer(81,1)==z)
        cpu:write(0,req(1,17,32,32)..b:rep(32))
        assert(pc:run(3)=="budget" and pc.pending)
        if eject then
            bus:replace(nil)
            assert(direct(23,req(1,0,1,32))==-4)
            assert(direct(23,request(handle,1,dev.generation,0,1,32))==-3)
        end
        while pc.pending do pc:run(9) end
        assert(pc:run(1)=="halt")
        if eject then
            assert(cpu.value==-4 and cpu:read(32,16384)==b:rep(32))
        else
            assert(cpu.value==32 and cpu:read(32,16384)==a:rep(32))
        end
        bus:close()
        assert(not disk:transfer(0,1))
    end
    for _,mode in ipairs({"ref","auto"}) do
        exercise(mode,false)
        exercise(mode,true)
    end
    -- Смена диска в середине сквозной записи. Оба носителя остаются целы
    local code={{"sys",2,23,1},{"ret",2}}
    local blob=lab.vm.encode({{types="ii",params=0,result="i",code=code}},{ram=544})
    local pc=lab.computer.new(lab.vm.prepare(blob))
    local old,nextDisk=store(),store()
    pc.hardware=lab.hardware.configure(lab.hardware.factory)
    pc.bus=lab.bus.new(pc,pc.hardware,assert(Disk.open(old,262144)))
    local bus=pc.bus
    bus:handoff(bus.hdd)
    local handle=bus:bootDevice()
    local write=request(handle,2,bus.hdd.generation,5,1,32)
    pc.cpu:write(0,write..a)
    assert(pc:run(1)=="budget" and pc.pending)
    lab.hardware.replace(pc,7,"d2_hd32",assert(Disk.open(nextDisk,65536)))
    assert(bus:bootDevice()==-4 and not bus.handles[handle] and bus.hdd.handle~=handle)
    assert(pc:run(8)=="budget" and pc:run(1)=="halt" and pc.cpu.value==-4)
    assert(bus.hdd.disk:transfer(5,1)==z and Disk.open(old,262144):transfer(5,1)==z)
    assert(not lab.hibernate.canSave(pc) and bus:request(pc.cpu,23,0)==-4)
    bus:close()
    lab.record("Шина","перечисление устройств, отложенная операция, смена поколения и отзыв дескрипторов")
end
