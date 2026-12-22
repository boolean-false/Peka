-- Настоящая прошивка, управляемое время и носители в памяти
return function(lab)
    local Disk=lab.sectors
    local vm=lab.vm
    local bios=vm.prepare(lab.program("bios.d2"))
    local system,floppy=lab.read("system1.img"),lab.program("service.img")
    local pool=lab.pool.new(bios)
    local now=0
    local function disk(base,n)
        return assert(Disk.open({fresh=true,readonly=true,base=base},n or 2880))
    end
    local function start(id,medium,hdd,settings,parts)
        local pc=assert(pool:acquire(id))
        pc.hardware=assert(lab.hardware.configure(parts or lab.hardware.factory))
        pc:startClock(function() return now end)
        pc.bus=lab.bus.new(pc,pc.hardware,hdd or disk(system,262144),medium and disk(medium))
        pc.bios={pool=pool,loader=vm.loader,settings=settings}
        return pc
    end
    local function untilState(pc,predicate)
        for i=1,600 do
            local state,used,info=pc:run(32768)
            assert(used<=32768)
            if predicate(state) then return end
            assert(state=="frame" or state=="sleep" or state=="budget",state.." "..tostring(info))
            if state=="sleep" then now=now+info+0.001 end
        end
        error("Нет ответа BIOS")
    end
    local function menu(pc)
        untilState(pc,function(state) return state=="sleep" end)
        assert(pc.cpu.image==bios and pc.bios and pc.width==640 and pc.height==400)
    end
    local function menuKey(pc,key)
        pc:keyboard(key)
        now=now+0.1
        menu(pc)
        pc:keyboard(0)
        now=now+0.1
        menu(pc)
    end
    local function launched(pc)
        untilState(pc,function() return not pc.bios end)
        assert(pc.cpu.steps==0 and pc.cpu.image~=bios and pc.cpu.status=="budget")
        assert(not pc.pending and pc.keyboardState[0].mask==0 and not pc.frame and not pc.video8 and pc.width==320)
        assert(pc.inputMode==0 and not pc.mouseQueue)
    end
    local function word(n)
        local f=math.floor
        return string.char(n%256,f(n/256)%256,f(n/65536)%256,f(n/16777216)%256)
    end
    local function pack(program)
        return "D2B1"..word(1)..word(2)..word(#program)..word(Disk.adler(program))
            ..string.rep("\0",1024-20)..program
    end
    local a=start("a")
    launched(a)
    local source=a.bus.handles[a.bus:bootDevice()]
    assert(source.kind==5 and a.cpu.image.data==vm.prepare(lab.game and lab.firmware() or lab.read("boot.d2"),"ref").data)
    untilState(a,function(state) return state=="frame" end)
    assert(a.serial=="D2\n")
    local b=start("b",floppy)
    local began=now
    menu(b)
    local splash=b.frame
    assert(b.frames==1)
    untilState(b,function(state) return state=="sleep" and b.frames==2 end)
    assert(now-began>=1.45 and now-began<1.6 and b.frame~=splash,"Длительность заставки M1")
    local post=b.frame
    local upgrade={unpack(lab.hardware.factory)}
    upgrade[5]=false
    local integrated=start("integrated",floppy,nil,nil,upgrade)
    menuKey(integrated,2^30)
    assert(integrated.frame~=splash and integrated.frame~=post,"POST не отличает встроенное видео M1")
    -- Меняем только носитель. Строка POST должна отражать реальную ёмкость
    local seen={}
    for _,n in ipairs({2880,32768,65536,0}) do
        if n~=2880 then
            integrated.bus:replace(n>0 and disk("",n) or nil)
            now=now+.1
            menu(integrated)
        end
        local row=integrated.frame:sub(186*640*4+1,202*640*4)
        assert(not seen[row],"POST не различает дискеты "..n.." и "..tostring(seen[row]))
        seen[row]=n
    end
    pool:remove("integrated")
    now=now+3
    menu(b)
    assert(b.frame==post and b.frames==2,"Меню перерисовалось или исчезло без ввода")
    local f2,space,down,enter=2^26,128,2,512
    local blue="\16\36\104\255"
    menuKey(b,f2)
    assert(b.frame:sub(1,4)==blue)
    menuKey(b,space)
    menuKey(b,1024)
    assert(b.frame==post and not b.bios.settings and b.inputMode==2)
    b:keyboard(enter)
    launched(b)
    assert(b.bus:bootDevice()==b.bus.drive.handle and b.cpu.image~=a.cpu.image)
    untilState(b,function(state) return state=="frame" end)
    assert(a.frame~=b.frame)
    b.bus:replace(nil)
    assert(b.bus:bootDevice()==-4)
    lab.record("BIOS","Тестовый HDD и загрузочная дискета запускают разные программы")
    local cfg=start("settings",floppy)
    cfg:keyboard(f2)
    menu(cfg)
    assert(cfg.frame:sub(1,4)==blue)
    menuKey(cfg,space)
    menuKey(cfg,down)
    menuKey(cfg,space)
    cfg.bios.save=function() return false end
    menuKey(cfg,enter)
    assert(not cfg.bios.settings and cfg.frame:sub(1,4)==blue)
    local savedFlags
    cfg.bios.save=function(_,v) savedFlags=v return true end
    menuKey(cfg,enter)
    assert(savedFlags==3 and cfg.bios.settings==3 and cfg.frame~=post)
    pool:remove("settings")
    cfg=start("settings",floppy,nil,savedFlags)
    cfg:keyboard(f2)
    menu(cfg)
    assert(cfg.frame:sub(1,4)==blue and cfg.inputMode==3,"F2 должен работать при отключённом меню")
    pool:remove("settings")
    -- Короткий F10 до первого кадра должен остановить и быстрый старт
    cfg=start("settings",floppy,nil,savedFlags)
    cfg:keyboard(2^30)
    cfg:keyboard(0)
    menu(cfg)
    assert(cfg.frames==2 and cfg.bios.settings==3 and cfg.frame~=splash)
    now=now+3
    menu(cfg)
    assert(cfg.bios and cfg.frames==2)
    cfg:keyboard(512)
    launched(cfg)
    assert(cfg.bus.source.kind==5)
    pool:remove("settings")
    cfg=start("settings",floppy,disk("",262144),savedFlags)
    launched(cfg)
    assert(cfg.bus.source.kind==6)
    pool:remove("settings")
    lab.record("Setup","Отмена, ошибка сохранения, приоритет HDD, быстрый запуск и резервная дискета")
    local payload=vm.encode({{types="iii",params=0,result="i",code={
        {"sys",2,24,1},{"sys",3,25,1},{"ret",3}}}},{ram=131072,data=("X"):rep(34000)})
    local c=start("c",pack(payload),nil,2)
    local old=c.bus.drive.handle
    launched(c)
    assert(not c.bus.handles[old] and c.cpu:read(33999,2)=="X\0")
    assert(c:run(10)=="halt" and c.cpu.stack[1].r[2]==-1 and c.cpu.value==c.bus.drive.handle)
    local d=start("d",pack(payload),nil,2)
    launched(d)
    assert(c.cpu.image==d.cpu.image and c.cpu.owner~=d.cpu.owner)
    assert(pool.bytes==a.cpu.size+b.cpu.size+c.cpu.size+d.cpu.size)
    pool:clear()
    assert(pool.bytes==0)
    lab.record("Загрузка","Смещение 2, чтение нескольких страниц, общий код, чистая ОЗУ и отзыв прав BIOS")

    local pc=start("failure","")
    menuKey(pc,2^30)
    local original=pc.cpu
    local function retry(base,attempt)
        pc.bus:replace(disk(base))
        pc:keyboard(4096*2+512)
        now=now+0.1
        local seen=false
        untilState(pc,function(state)
            if pc.pending and pc.pending.boot then seen=true end
            return state=="sleep"
        end)
        assert(seen==attempt and pc.cpu==original and pc.bios and pool.bytes==bios.ram)
        pc:keyboard(0)
        now=now+0.1
        menu(pc)
    end
    retry("D2B1"..word(1)..word(2880)..word(30),false)
    retry("D2B1"..word(1)..word(1)..word(4194305),false)
    retry(pack(payload):sub(1,-2).."!",true)
    retry(pack(("?"):rep(50)),true)
    retry(pack(vm.encode({{types="i",params=0,result="i",code={{"ret",1}}}},{ram=16777217})),true)
    pool.ram_limit=bios.ram
    retry(pack(vm.encode({{types="i",params=0,result="i",code={{"ret",1}}}},{ram=bios.ram+1})),true)
    pool.ram_limit=67108864
    pc.bus:replace(disk(pack(payload)))
    pc:keyboard(512)
    now=now+0.1
    untilState(pc,function() return pc.pending and pc.pending.boot end)
    local request=pc.pending
    local left=request.left
    assert(pc:run(1)=="budget" and request.left==left)
    assert(pc:run(255)=="budget" and request.left==left-16384)
    pc.bus:replace(nil)
    menu(pc)
    pc:keyboard(0)
    now=now+0.1
    menu(pc)
    pc:keyboard(4096+512)
    now=now+0.1
    launched(pc)
    assert(pc.bus.source.kind==5)
    pool:clear()
    lab.record("Восстановление","Пустой носитель, границы, сумма, D2IR, ОЗУ, квота, извлечение и повтор с HDD")

    -- Установка из запущенной диагностики на чистый диск, обрыв и повтор
    local files={}
    local store={fresh=true,read=function(name) return files[name] end}
    store.write=function(name,data)
        if name==store.fail then return -6 end
        store.fresh=false
        files[name]=data
        return 0
    end
    local function mount() return assert(Disk.open(store,262144)) end
    local hdd=mount()
    pc=start("install",floppy,hdd)
    launched(pc)
    local function frame()
        now=now+0.12
        untilState(pc,function(state) return state=="frame" end)
    end
    local function press(key)
        pc:keyboard(key)
        frame()
        pc:keyboard(0)
        frame()
    end
    local copy,yes,no=2^14,2^19,2^20
    frame()
    press(copy)
    press(no)
    assert(not next(files))
    press(copy)
    pc.bus:replace(disk(floppy))
    press(yes)
    assert(not next(files),"Смена источника не отменила подтверждение")
    press(copy)
    store.fail="p2_2"
    press(yes)
    assert(hdd:transfer(0,1)==("\0"):rep(512) and hdd:transfer(1,1)==floppy:sub(513,1024))
    store.fail=nil
    press(copy)
    press(yes)
    assert(hdd:transfer(0,32)..hdd:transfer(32,#floppy/512-32)==floppy)
    local saved=hdd.generation
    press(copy)
    press(yes)
    assert(hdd.generation==saved,"Программа перезаписала занятый диск")
    pool:clear()
    pc=start("reboot",nil,mount())
    launched(pc)
    frame()
    assert(pc.bus.source.kind==5 and pc.serial=="")
    pool:clear()
    lab.record("Установка","Отмена, смена дискеты, обрыв, повтор, защита занятого HDD и загрузка после отключения")
end
