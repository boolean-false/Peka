-- Один и тот же снимок должен работать с памятью LuaJIT и Bytearray
return function(lab)
    local vm,H,Disk=lab.vm,lab.hibernate,lab.sectors
    local function put(n)
        local f=math.floor
        return string.char(n%256,f(n/256)%256,f(n/65536)%256,f(n/16777216)%256)
    end
    local now=1
    local function new(image,disk,extra)
        local pool=lab.pool.new(image,131072)
        local pc=pool:acquire("case")
        pc.box={inv=42,parts={unpack(lab.hardware.factory)}}
        pc.hardware=lab.hardware.configure(pc.box.parts)
        pc:startClock(function() return now end)
        pc:attach(0,"D2")
        pc:attach(65535,extra or "asset")
        pc.sound=lab.sound.new({
            load=function(slot,rate,data) return {slot,rate,data} end,
            stream=function(rate,samples)
                pc.audio=samples
                return 1,function(s) pc.audio=pc.audio..s end
            end,
            time=function() return pc.played or 0 end,
            stop=function() end
        })
        pc.bus=lab.bus.new(pc,pc.hardware,disk)
        if disk then pc.bios={pool=pool,loader=vm.loader} end
        return pc,pool
    end
    local function reject(data,part,pc,pool)
        local cpu,bytes,sequence=pc.cpu,pool.bytes,pc.bus.sequence
        local ok,reason=pcall(H.restore,data,pc,pool,vm.loader)
        assert(not ok and tostring(reason):find(part,1,true),tostring(reason))
        assert(not pc.restored and pc.cpu==cpu and pool.bytes==bytes and pc.bus.sequence==sequence)
    end

    local image=vm.prepare(vm.encode({
        {types="iid",params=0,result="i",code={
            {"dconst",3,1.25},{"iconst",1,-7},{"call",2,2,1},{"ret",2}}},
        {types="iii",params=1,result="i",code={
            {"iconst",2,510},{"iconst",3,777},{"fill",2,1,3},{"ret",1}}}
    },{ram=65537,data=("x"):rep(8192)}))
    local pc,pool=new(image)
    local cpu=pc.cpu
    cpu:write(0,lab.load("fm")(false,true))
    cpu:write(256,put(27)..put(12000)..put(5)..put(272).."notes")
    pc.sound:suspend()
    assert(pc.sound:request(cpu,11,256)==0 and pc.sound:request(cpu,21,0)==0)
    assert(pc.sound:request(cpu,20,0)==9 and pc.sound:request(cpu,19,3)==1)
    pc.sound:update()
    assert(not pc.audio and pc.sound.song.fm.generated==0)
    local silent=H.save(pc,pool)
    local waiting,waitingPool=new(image)
    waiting.sound:suspend()
    local adapter=table.remove(pc.bus.devices)
    assert(adapter.kind==12)
    reject(H.save(pc,pool),"Изменился состав устройств",waiting,waitingPool)
    table.insert(pc.bus.devices,adapter)
    H.restore(silent,waiting,waitingPool,vm.loader)
    assert(not waiting.audio and waiting.sound.samples[27] and waiting.sound.song.fm.generated==0)
    waiting.sound:resume()
    pc.sound:resume()
    assert(pc.audio and waiting.audio==pc.audio)
    waitingPool:clear()
    cpu:write(4096,("\0"):rep(4096))
    local row=("abc1xyz2"):rep(512)
    cpu:write(8192,row..row..row)
    local sparse="a"..("\0"):rep(256).."b"..("\0"):rep(3837).."z"
    cpu:write(20480,sparse..sparse)
    pc.width,pc.height,pc.frames=320,200,7
    pc.frame=("\0"):rep(65536)..row:rep(46)..("rgba"):rep(512)
    assert(#pc.frame==pc.width*pc.height*4)
    cpu:write(65536,"!")
    pc:keyboard(128)
    assert(cpu:run(6)=="budget" and cpu.depth==2 and cpu.progress==64)
    now=3.25
    pc.played=0.1
    pc.sound:update()
    pc.played=0.125
    local lan=require(lab.game and "peka:machine/lan" or "machine.lan").new()
    local card=lan:attach(pc,"case",42)
    local port=card:bind(1,"udp",5050)
    assert(port>0 and card.sockets[port]:poll(1,true)==0)
    pc.softPower=true
    assert(pc:pressPower())
    pc.wakeAt=30
    local bytes=H.save(pc,pool)
    if lab.game then assert(bytes==H.save(pc,pool,crc32)) end
    -- Микшер доиграл первый блок только частично. Порт 21 уже отдал ему и второй
    local nextBlock=pc.audio:sub(2800*4+1)..pc.sound.song.fm:render(560)
    assert(#nextBlock==4480*4)
    local fresh,other=new(image)
    reject(bytes:sub(1,-2),"контрольная сумма",fresh,other)
    reject(bytes,"ресурсы",new(image,nil,"other"))
    fresh.box.parts[2]="d2_cpu50"
    reject(bytes,"комплектующие",fresh,other)
    fresh.box.parts[2]="d2_cpu100"
    cpu.stack[1].pc=2
    reject(H.save(pc,pool),"цепочка вызовов",fresh,other)
    cpu.stack[1].pc=4
    now=1000
    H.restore(bytes,fresh,other,vm.loader)
    local restoredCard=lan:attach(fresh,"case",42)
    assert(not fresh.wakeAt and not restoredCard.sockets[port] and restoredCard:bind(1,"udp",5050)>port)
    assert(not pc.nic and card.count==0)
    local restored=fresh.cpu
    assert(restored:read(20480,8192)==sparse..sparse)
    assert(fresh.frame==pc.frame and fresh.frames==7 and #bytes<#pc.frame/2)
    assert(fresh.restored and fresh:seconds()==2.25 and fresh.keyboardState[0].mask==0)
    assert(fresh.softPower and fresh.powerButton)
    assert(restored.stack[1].r[3]==1.25 and restored.stack[2].r[1]==-7 and restored.progress==64)
    assert(fresh.sound.samples[27][3]=="notes" and fresh.audio==nextBlock)
    assert(cpu:run(64)=="halt" and restored:run(64)=="halt" and restored.value==-7)
    assert(cpu.steps==restored.steps and cpu:read(0,cpu.size)==restored:read(0,cpu.size))

    -- Прерываем ядро на передаче кванта приложению и гостевой вызов на ожидании ответа
    local function binary(code,ram,data)
        return vm.encode({{types="ii",params=0,result="i",code=code}},{ram=ram,data=data or ""})
    end
    -- Первый фрагмент ресурса затирает собственный запрос. После сна нужен
    -- исходный диапазон, повторное чтение заголовка из ОЗУ даст неверные поля
    local data=("abc"):rep(60)
    local reader=vm.prepare(binary({{"sys",2,7,1},{"ret",2}},256,put(65535)..put(3)..put(0)..put(136)))
    pc,pool=new(reader,nil,data)
    assert(pc:run(1)=="budget" and pc.pending.done==64)
    fresh,other=new(reader,nil,data)
    H.restore(H.save(pc,pool),fresh,other,vm.loader)
    assert(fresh:run(3)=="halt" and fresh.cpu.value==136 and fresh.bytesRead==136)
    assert(fresh.cpu:read(0,136)==data:sub(4,139))

    -- Сохранение не ждёт конца копирования. После сна старая операция не повторяется
    local writer=vm.prepare(binary({{"sys",2,42,1},{"ret",2}},256))
    local folder={id=1,revision=1,cancel=function() end}
    function folder:commit(_,charge)
        charge(65536)
        self.saved=true
        return 0
    end
    pc,pool=new(writer)
    pc.bus=lab.bus.new(pc,pc.hardware,nil,nil,{{folder=folder}})
    local stick=pc.bus.usb[1]
    pc.cpu:write(0,put(40)..put(1)..put(stick.handle)..put(stick.generation)..put(6)..put(1))
    assert(pc:run(1)=="budget" and pc.shareJob)
    fresh,other=new(writer)
    fresh.bus=lab.bus.new(fresh,fresh.hardware,nil,nil,{{folder=folder}})
    H.restore(H.save(pc,pool),fresh,other,vm.loader)
    assert(pc.shareJob and not folder.saved)
    assert(fresh:run(16384)=="budget" and fresh:run(8)=="halt" and fresh.cpu.value==-116)
    assert(not folder.saved and not fresh.shareJob)
    pc:run(16384)
    pc:run(16384)
    assert(pc:run(8)=="halt" and pc.cpu.value==0 and folder.saved)

    -- Вставленную на ходу память и встроенное видео плата включит только после сброса
    local video=vm.prepare(binary({{"sys",2,26,1},{"ret",2}},256))
    pc,pool=new(video)
    pc.bus=lab.bus.new(pc,pc.hardware,nil,nil,{})
    local old=pc.bus.usb[1].handle
    pc.box.parts[4],pc.box.parts[5]="d2_ram8",false
    lab.hardware.replace(pc,4,pc.box.parts[4])
    lab.hardware.replace(pc,5)
    assert(not pc.stalled and pc.hardware.banks==1 and pc.hardware.outputs==0)
    fresh,other=new(video)
    fresh.box.parts={unpack(pc.box.parts)}
    fresh.hardware=assert(lab.hardware.configure(fresh.box.parts))
    local emit
    fresh.bus=lab.bus.new(fresh,fresh.hardware,nil,nil,{{protocol="pad",version=1,open=function(send)
        emit=send
        return {request=function() return "" end}
    end}})
    local before=emit
    assert(fresh.hardware.outputs==1 and fresh.hardware.banks==3)
    H.restore(H.save(pc,pool),fresh,other,vm.loader)
    assert(fresh.hardware.outputs==0 and fresh.hardware.ram==16*1024*1024)
    assert(not fresh.bus.handles[old] and fresh.bus.usb[1].model=="pad")
    assert(not before("old") and emit("new") and #fresh.bus.changes==0)
    assert(fresh:run(2)=="halt" and fresh.cpu.value==-1 and not fresh:output(0))
    for _,dev in ipairs(fresh.bus.devices) do assert(dev.kind~=3) end
    lab.hardware.replace(fresh,4)
    assert(not fresh.stalled)

    local root=vm.prepare(binary({{"sys",2,32,1},{"jmp",1}},65536))
    local app=binary({{"sys",2,33,1},{"ret",2}},16384,
        put(1)..put(99)..("\0"):rep(12)..put(32)..put(4)..put(3).."TEST")
    local store={fresh=true,base="D2B1"..put(1)..put(1)..put(#root.binary)..put(Disk.adler(root.binary))
        ..("\0"):rep(492)..root.binary}
    local pages={}
    function store.read(k) return pages[k] end
    function store.write(k,v) pages[k]=v return 0 end
    local hdd=Disk.open(store,65536)
    pc,pool=new(image,hdd)
    assert(pool:boot(pc,root,pc.bus.hdd)==0)
    local handle=pc.bus:bootDevice()
    local function command(op,addr,n,value)
        local kernel=pc.system.cpu
        kernel:write(0,put(32)..put(2)..put(op)..put(1)..put(addr)..put(n)..put(value)..put(5))
        assert(pc:run(2)=="budget")
    end
    pc.cpu:write(64,app)
    command(1,64,#app,0)
    for i=1,100 do
        if not pc.pending then break end
        pc:run(64)
    end
    command(2,1024,32800,50)
    assert(pc.current and pc.system.cpu.status=="wait")
    local function wake(busy)
        bytes=H.save(pc,pool)
        pc,pool=new(image,hdd)
        if busy then
            pool.ram_limit=2*image.ram
            assert(pool:acquire("busy"))
            local ok,reason=pcall(H.restore,bytes,pc,pool,vm.loader)
            assert(not ok and reason==H.capacity and not pc.restored and pc.bios and pool.bytes==pool.ram_limit)
            pool:remove("busy")
        end
        H.restore(bytes,pc,pool,vm.loader)
        assert(pc.bus:bootDevice()==handle and pool.bytes==81920)
        assert(pc.system.slots[1].rights==5)
    end
    wake(true)
    assert(pc:run(1)=="budget" and not pc.current and pc.cpu:read(1056,4)=="TEST")
    wake()
    pc.cpu:write(1056,"ABC")
    command(3,1056,3,-7)
    local child=pc.system.slots[1].cpu
    assert(child:read(32,4)=="ABCT" and child:run(1)=="halt" and child.value==-7)

    reject(bytes,"прошивка",new(root,hdd))
    assert(hdd:transfer(24,1,("a"):rep(512)))
    reject(bytes,"поколение диска",new(image,hdd))
    assert(hdd:transfer(1,1,("b"):rep(512)))
    reject(H.save(pc,pool),"загрузочная программа",new(image,hdd))
    lab.record("Гибернация","стек, ОЗУ, PCM и FM, порт 32/33, сброс сокетов, проверка образа, носителя и версии")
end
