return function(lab)
    local h=lab.hardware
    local parts={unpack(h.factory)}
    local MiB=1024*1024
    local preset=assert(h.configure(parts,12*MiB))
    assert(preset.speed==100 and preset.ram==16*MiB and preset.hdd==262144 and preset.audio=="d2_fm")
    assert(preset.fdd and not preset.disk and not parts[9] and preset.outputs==2 and preset.raster)
    assert(not h.change({},2,"d2_cpu50") and h.change({},7,"d2_hd32"))
    assert(not h.change(parts,1,nil) and h.change(parts,1,"d2_m1"))
    assert(not h.change(parts,3,"d2_m1") and h.change(parts,4,"d2_ram32"))
    local entry=assert(h.configure({"d2_m1","d2_cpu50","d2_ram8",false,false,false,"d2_hd32"}))
    assert(entry.outputs==1 and not entry.raster and entry.hdd==65536 and entry.speed==50 and entry.ram==8*MiB)
    assert(not h.configure({}) and not h.configure(parts,16*MiB+1))
    for k=1,#h.slots do
        for model in pairs(h.parts) do
            local ok=h.fits(k,model)
            assert(ok==(h.parts[model][1]==h.slots[k][1]))
        end
        local copy={unpack(parts)}
        copy[k]="unknown"
        assert(not h.configure(copy))
    end
    for _,k in ipairs({1,2,3}) do
        local copy={unpack(parts)}
        copy[k]=false
        assert(not h.configure(copy))
    end
    parts[3],parts[4],parts[6],parts[7]=false,"d2_ram8",false,false
    assert(not h.configure(parts,12*MiB))
    assert(h.configure(parts).ram==8*MiB and not h.configure(parts).audio)
    parts[2],parts[3],parts[4]="d2_cpu200","d2_ram32","d2_ram32"
    assert(h.configure(parts).ram==64*MiB and h.configure(parts).speed==200)
    parts[9]="d2_disk"
    assert(h.configure(parts).disk==2880)
    parts[8]=false
    assert(not h.configure(parts))
    assert(preset.speed==100 and preset.audio=="d2_fm" and preset.ram==16*MiB)
    for _,speed in ipairs({50,100,200}) do
        for _,fps in ipairs({30,60,120}) do
            local grant=h.budget(speed,2000000)
            local spent=grant(0)
            local total=0
            for i=1,fps do
                spent=grant(i/fps,spent)
                total=total+spent
            end
            assert(math.abs(total-1200000*speed)<=1)
            assert(grant(300,spent)==40000*speed)
        end
    end
    lab.record("Сборка ПК","слоты, объём памяти, смена плат и бюджет при 30, 60 и 120 Гц")
    local function image(code)
        return lab.vm.prepare(lab.vm.encode({{types="i",params=0,result="i",code=code}},{ram=4}))
    end
    local pool=lab.pool.new(image({{"iconst",1,1},{"jmp",1}}))
    local clock=function() return 0 end
    local a,b,c=pool:acquire("a"),pool:acquire("b"),pool:acquire("c")
    pool:setBackground("a",true)
    pool:setBackground("a",true)
    pool:setBackground("b",true)
    assert(#pool.background==2 and pool:tick(clock,1,7)==7)
    assert(a.cpu.steps==7 and b.cpu.steps==0)
    assert(pool:tick(clock,1,7)==7 and b.cpu.steps==7)
    pool:setBackground("c",true)
    for i=1,30 do pool:tick(clock,1,11) end
    assert(a.cpu.steps==117 and b.cpu.steps==117 and c.cpu.steps==110)
    pool:setBackground("a",false)
    assert(pool:tick(clock,0,100)==0 and a.cpu.steps==117)
    c.hardware={speed=50}
    assert(pool:tick(clock,1,100000)==32768+16384)
    assert(a.cpu.steps==117 and c.cpu.steps==110+16384)
    local bad=pool:acquire("broken")
    bad.cpu=image({{"iconst",1,4},{"load32",1,1,0},{"ret",1}}):spawn()
    pool:setBackground("broken",true)
    local failed
    pool:tick(clock,1,100000,function(id,pc,state,reason)
        failed=id=="broken" and pc==bad and state=="fault" and reason=="memory"
    end)
    assert(failed and not pool.entries.broken and #pool.background==2 and pool.count==3)
    pool:clear()
    assert(#pool.background==0 and pool:tick(clock,1,10)==0)
    -- Ближний экран использует остаток только после первого обхода очереди
    local fast,slow=pool:acquire("visible"),pool:acquire("other")
    fast.nearScreen=true
    fast.priority,slow.priority=true,true
    pool:setBackground("visible",true)
    pool:setBackground("other",true)
    assert(pool:nextPriority()==fast and pool:nextPriority()==slow)
    assert(pool:nextPriority(fast)==slow and pool:nextPriority(slow)==fast)
    assert(pool:tick(clock,1,98304)==98304 and fast.cpu.steps==65536 and slow.cpu.steps==32768)
    local now=0
    local function timer() return now end
    fast:startClock(timer)
    fast.wakeAt=10
    assert(pool:nextPriority()==slow)
    local run=fast.run
    fast.run=function() error("Вход в VM до сигнала таймера") end
    fast.refreshScreen=true
    local refreshes=0
    local function present(pc) assert(pc==fast) refreshes=refreshes+1 end
    assert(pool:tick(timer,0,131072,nil,present)==0 and fast.refreshScreen)
    assert(pool:tick(timer,1,131072,nil,present)==32768 and pool.count==2)
    assert(pool:tick(timer,1,131072,nil,present)==32768 and refreshes==1)
    fast.run=run
    now=10
    assert(pool:tick(timer,1,98304)==98304 and fast.cpu.steps==131072)
    fast.fastUntil=now+.1
    assert(pool:tick(timer,1,98304)==32768 and fast.cpu.steps==131072)
    now=11
    assert(pool:tick(timer,1,98304)==98304 and fast.cpu.steps==196608)
    pool:clear()
    assert(pool.priorityCount==0 and not pool:nextPriority())
    -- Активный клиент даёт соседям не более трети кадра даже через общий сервер
    local peer={nic={}}
    local server={nic={partner=function() return peer end}}
    local client={nic={partner=function() return server end}}
    local called={}
    pool.backgroundFrame=function(_,pc,_,limit,_,_,serving)
        assert(serving and not called[pc])
        called[pc]=limit
    end
    local first,second=pool:networkFrame(client,timer,17)
    assert(first==server and second==peer and called[server]==12 and called[peer]==13)
    called={}
    server.nic.partner=function() end
    client.nic.partner=function(_,skip) if skip~=server then return server end end
    first,second=pool:networkFrame(client,timer,17)
    assert(first==server and not second and called[server]==13)
    pool.backgroundFrame=nil
    lab.record("Парк ПК","обычный и приоритетный фон, предел работы, снятие с очереди и изоляция ошибки")

    local pc=pool:acquire("case")
    pc.hardware=h.configure({"d2_m1","d2_cpu50","d2_ram8","d2_ram8","d2_video"})
    pc.bus=lab.bus.new(pc,pc.hardware)
    pc:startClock(timer)
    pc.frame,pc.softPower="saved",true
    pc.card={[1]={frame="second"}}
    pc.priority=true
    pool:setBackground("case",true)
    h.replace(pc,4,"d2_ram8")
    assert(pc.stalled=="ram" and not pc:pressPower() and not pc.clock)
    assert(pc:output(0)=="saved" and pc:output(1)=="second")
    pool:setBackground("case",true)
    assert(not pc.queued and pc:run(20)=="sleep" and not pc.cpu)
    assert(pool.bytes==0 and pool.priorityCount==0 and pool.count==1)
    assert(not lab.hibernate.canSave(pc))
    h.replace(pc,2)
    assert(pc.stalled=="cpu" and not pc:output(0) and not pc:output(1))
    pool:clear()
    assert(pool.bytes==0 and pool.count==0)
    lab.record("Под питанием","замена активной планки, оба выхода, остановка CPU и запрет возобновления")
end
