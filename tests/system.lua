return function(lab)
    local Disk=lab.sectors
    local screen=lab.screen
    local installer=lab.load("installer")
    local previousDisk
    if not lab.game and os.getenv("D2_UPGRADE_HDD") then previousDisk=lab.read("previous.img") end
    -- Готовый D2-100 с HD128 проходит установку в тесте с окном
    local config=assert(lab.hardware.configure({"d2_m1","d2_cpu50","d2_ram8",false,false,false,
                                                 previousDisk and "d2_hdd" or "d2_hd32","d2_fdd"}))
    local files,now={},0
    local function mount()
        return assert(Disk.open({fresh=not next(files),base=previousDisk,
            read=function(name) return files[name] end,
            write=function(name,data) files[name]=data return 0 end},config.hdd))
    end
    local function disk(base,n)
        return assert(Disk.open({fresh=true,readonly=true,base=base},n or 32768))
    end
    local pool=lab.pool.new(lab.vm.prepare(lab.program("bios.d2")))
    local pc
    local systemBytes=2621440+65536+131072
    local function untilIdle(want,desktop)
        now=now+0.02
        -- Проверка программ с дискеты отдаёт управление после каждой стадии загрузчика.
        -- Не считаем эти короткие возвраты полными квантами гостевого кода
        local rounds,loads=0,0
        while rounds<6000 and loads<24000 do
            if pc.pending and pc.pending.task then loads=loads+1 else rounds=rounds+1 end
            local state,used,info=pc:run(32768)
            now=now+used/120000000
            assert(used<=32768)
            if state=="frame" and pc.inputMode==11 then
                if desktop then return end
                local step=installer(pc)
                if step and step==want then return end
                assert(not step,"Установщик показал "..tostring(step).." вместо "..tostring(want))
            end
            if state=="sleep" and not pc.bios and pc.textMode and pc.card and pc.card[0] then
                local s=screen(pc)
                if desktop then error("Вместо рабочего стола открылась консоль\n"..s) end
                if not want or s:find(want,1,true) then return end
                -- Клиент может ждать сообщения с включённым текстовым вводом
                local waiting=false
                for _,job in pairs(pc.system.slots) do
                    if job.rights~=0 and job.wake then waiting=true end
                end
                if not waiting then error("Нет текста "..want.." на экране\n"..s) end
            end
            if state=="sleep" then now=now+info+0.01
            elseif state~="budget" and state~="frame" then
                error(state.." "..tostring(info).."   "..pc.serial.."\n"..screen(pc))
            end
        end
        local cpu=pc.cpu
        local top=cpu.stack[cpu.depth]
        error(("Нет ответа PekOS, %s, функция %d, команда %d, шагов %d, загрузчик %d\n%s"):format(
            pc.pending and "устройство" or pc.current and "процесс" or "ядро",top.fid,top.pc,cpu.steps,loads,screen(pc)))
    end
    local function boot(floppy,want,skip)
        pc=pool:acquire("os")
        pc.hardware=config
        pc:startClock(function() return now end)
        pc.bus=lab.bus.new(pc,pc.hardware,mount(),floppy)
        pc.bios={pool=pool,loader=lab.vm.loader,settings=floppy and 2 or 3}
        if skip then pc:keyboard(256) end
        untilIdle(want)
        if skip then pc:keyboard(0) end
    end
    local function keys(s,want)
        pc:input(s)
        untilIdle(want)
    end
    local function cmd(s,want) keys(s.."\r",want or "C:/>") end
    local function off()
        pool:clear()
        assert(pool.bytes==0)
    end
    local target=lab.read("os-boot.img")
    local function writeFile(path,value)
        cmd("edit "..path,"Pek Edit")
        keys(value)
        keys(0x11000a,"Записано")
        keys(27,"C:/>")
    end
    if previousDisk then
        boot(disk(target),"choose")
        keys("u","update")
        keys("y","done")
        off()
        boot(nil,"C:/>",true)
        cmd("cat games/user.txt","До обновления")
        cmd("cat home/config/panel.ini","pin1=C:/apps/guide")
        assert(pc.system.cpu.image.binary~=nil and pc.system.slots[2])
        cmd("ver","PekOS "..assert(os.getenv("PEK_VERSION")))
        cmd("dir apps","view.d2")
        cmd("dir apps/player","player.d2")
        pc:input("desk\r")
        untilIdle(nil,true)
        assert(pc.width==640 and pc.height==400,"После обновления не загрузился рабочий стол")
        lab.record("Обновление поставляемой ОС","Документ сохранён, Рабочий стол загрузился на D2-50 с 8 МиБ ОЗУ и M1")
        off()
        return
    end
    local function power(line,request)
        if line then pc:input(line.."\r") else assert(pc:pressPower()) end
        for i=1,300 do
            local state,used,reason=pc:run(32768)
            now=now+.01
            if state=="halt" then
                assert(reason==0 and pc.powerRequest==request,screen(pc))
                return
            end
        end
        error("Нет запроса питания "..request.."\n"..screen(pc))
    end
    boot(disk(target),"choose")
    keys(13,"format")
    power(nil,"off")
    assert(not next(files),"Кнопка питания в установщике изменила HDD")
    off()
    boot(disk(target),"choose")
    lab.pointer.push(pc,440,316,1,0)
    lab.pointer.push(pc,440,316,0,0)
    untilIdle("format")
    keys(27,"A:/>")
    assert(not next(files),"Отмена изменила HDD")
    cmd("setup","choose")
    keys(13,"format")
    keys("Н","done")
    assert(pc.system.bytes==systemBytes+512*1024)
    pc.bus:replace(nil)
    power("","restart")
    off()
    boot(nil,"Shift   AUTOEXEC.BAT",true)
    assert(pc.bus.source.kind==5)
    assert(pc.system.slots[1].rights==0 and pc.system.slots[2].rights==15)
    cmd("dev","M1")
    assert(screen(pc):find("32768 КиБ",1,true))
    cmd("cls")
    cmd("help","help bat")
    assert(not screen(pc):lower():find("install",1,true) and not screen(pc):lower():find("setup",1,true))
    cmd("help copy","copy откуда")
    cmd("help setup","Путь не найден")
    cmd("dir bin/s*.D2","shell.d2")
    cmd("dir bin/hello.d2","Путь не найден")
    pc.bus:replace(disk(lab.read("os-test.img")))
    -- После запуска install нет ни одного свободного байта для ещё одного процесса
    local original=pc.hardware.ram
    pc.hardware.ram=systemBytes+256*1024
    cmd("install A:","Установка завершена")
    pc.bus:replace(nil)
    pc.hardware.ram=systemBytes+8192
    cmd("timer 0","Нужно 256 КиБ, доступно 8 КиБ")
    assert(screen(pc):find("Недостаточно оперативной памяти",1,true))
    pc.hardware.ram=original
    local world=pool.ram_limit
    pool.ram_limit=systemBytes+4096
    cmd("timer 0","Нужно 256 КиБ, доступно 4 КиБ")
    assert(screen(pc):find("Достигнут лимит ОЗУ мира",1,true))
    pool.ram_limit=world
    cmd("set PERSON=Мир")
    cmd("hell\t %PERSON% > person.txt")
    cmd("echo Ещё >> person.txt")
    cmd("type person.txt","Привет, Мир!\n Ещё")
    cmd("md tools")
    cmd("copy bin/hello.d2 tools/hallo.d2")
    cmd("path C:/TOOLS;C:/BIN")
    cmd("hallo PATH","Привет, PATH!")
    writeFile("test.bat","@echo off\rrem test\rif exist person.txt echo %1 %PERSON% > out.txt\r"
        .."unknown\rif errorlevel 1 goto found\recho bad > out.txt\r:found\recho %2 >> out.txt")
    cmd("test Первый Второй")
    cmd("type out.txt","Первый Мир\n Второй")
    cmd('copy out.txt "Список дел.txt"')
    cmd('find "Первый Мир" "Список дел.txt" > found.txt')
    cmd("cls")
    cmd('type found.txt',"Первый Мир")
    cmd("copy *.txt tools")
    cmd("dir tools/*.txt","person.txt")
    cmd("del tools/*.txt","Удалить все файлы")
    keys(27,"C:/>")
    cmd("dir tools/*.txt","out.txt")
    cmd("cls")
    pc:input("timer 20000\r")
    for _=1,300 do
        local state,used,delay=pc:run(32768)
        now=now+used/120000000+(state=="sleep" and delay+.001 or 0)
        if pc.system.slots[3] and pc.system.slots[3].wake then break end
    end
    assert(pc.system.slots[3] and pc.system.slots[3].wake,screen(pc))
    keys(3,"Выполнение прервано")
    assert(not pc.system.slots[3])
    lab.record("Оболочка","HELP, Tab, окружение, PATH, BAT, маски, отмена удаления, вывод > и >>, Ctrl+C")
    cmd("dir","games")
    cmd("hello мир","Привет, мир!")
    cmd("edit story.txt","Pek Edit")
    keys("Тест\r123","123")
    keys(0x110000)
    keys(8)
    keys(0x11000a,"Записано")
    keys(6,"Найти")
    keys("Тест\r","Следующее совпадение")
    keys(0x11000c,"Сохранить как")
    keys("tmp-edit.txt\r","Записано")
    keys(27,"C:/>")
    cmd("type tmp-edit.txt","Тест")
    cmd("del tmp-edit.txt")
    cmd("copy story.txt games")
    cmd("del story.txt")
    cmd("cd C:\\games","C:/games>")
    cmd("type story.txt","13")
    cmd("pwd","C:/games")
    cmd("cd..")
    cmd("mkdir tmp")
    cmd("cp games/story.txt tmp")
    cmd("mv tmp/story.txt tmp/copy.txt")
    cmd("clear")
    cmd("ls tmp","copy.txt")
    cmd("cat tmp/copy.txt","Тест")
    cmd("rm tmp/copy.txt")
    cmd("rmdir tmp")
    cmd("ls tmp","Путь не найден")
    lab.record("PekOS","D2-50, 8 МиБ, M1, установка на HD32, оболочка, кириллица, редактор и приложение")
    pc.bus:replace(disk(lab.read("os-test.img"),32768))
    cmd("A:/setup","Введите папку")
    keys(13,"Y / Esc")
    keys(27,"C:/>")
    cmd("A:/setup","Введите папку")
    keys(13,"Y / Esc")
    keys("y","Установка завершена")
    -- Повторная установка заменяет испорченную программу и сохраняет соседний файл
    cmd("del probe.d2")
    cmd("copy games/story.txt probe.d2")
    cmd("type probe.d2","Тест")
    cmd("install A:","Установка завершена")
    cmd("type games/story.txt","Тест")
    cmd("probe -a -bc","D2FS ABI OK")
    cmd("cls")
    cmd("probe ansi","↘ 17 км/ч")
    local forecast=screen(pc)
    assert(forecast:find("│東京   🙂 е́ ☀  │",1,true) and not forecast:find("hidden"),forecast)
    local grid=pc.card[0].text.cells
    local function attribute(col,row,off)
        local i=(row*80+col)*16+off+1
        local a,b,c,d=grid:byte(i,i+3)
        return a+256*b+65536*c+16777216*d
    end
    assert(attribute(4,4,8)==0xffff00 and attribute(10,4,8)==0xbcbcbc)
    assert(attribute(2,11,8)==0x82d7c1 and attribute(12,11,4)==0x301 and attribute(1,13,12)==0x1b3c46)
    -- Широкие знаки и комбинируемый акцент не должны сдвинуть ни один край рамки
    for _,col in ipairs({1,17}) do
        local x=col*8+4
        for y=10*16+8,12*16+7 do
            local p=4*(pc.width*y+x)+1
            assert(pc.frame:byte(p)>100,("Разрыв рамки %d,%d"):format(x,y))
        end
    end
    lab.record("Терминал","Разрыв UTF-8 и ANSI, цвет ячеек, табуляция, диакритика, псевдографика, CR и OSC")
    cmd("probe wide > large.txt")
    cmd("find END- large.txt","END-OF-STREAM")
    cmd("del large.txt")
    lab.record("Поток вывода","Свыше 32 КиБ через перенаправление и поиск последней строки")
    cmd("probe fault","Программа остановлена командой trap")
    assert(pool.bytes==systemBytes and bit.band(pc.system.slots[2].rights,1)==1)
    cmd("type save.txt","original")
    cmd("del save.txt")
    cmd("start timer 1000","timer.d2")
    cmd("ps","PID")
    assert(pool.bytes==systemBytes+262144)
    now=now+1.1
    untilIdle()
    assert(pool.bytes==systemBytes)
    local blank={}
    local floppy=assert(Disk.open({fresh=true,
        read=function(name) return blank[name] end,
        write=function(name,data) blank[name]=data return 0 end},2880))
    pc.bus:replace(floppy)
    cmd("format A:","Удалить все данные")
    keys("y","Дискета отформатирована")
    cmd("start probe hold","PROBE.D2")
    assert(pc.system.slots[3] and pc.system.slots[3].wake)
    local revision=floppy.generation
    cmd("format A:","Удалить все данные")
    keys("y","Файл или устройство занято")
    assert(floppy.generation==revision)
    cmd("kill 3")
    assert(pool.bytes==systemBytes)
    pc.bus:replace(nil)
    lab.record("Защита файлов","Возврат после аварии без замены файла, отказ в форматировании занятого диска")
    cmd("echo @set USER=Саша > autoexec.bat")
    off()
    boot(nil,"C:/>")
    cmd("echo %USER%","Саша")
    cmd("type timer.txt"," ms")
    cmd("rm timer.txt")
    cmd("echo timer 25 >> autoexec.bat")
    cmd("ren HOME/DESKTOP/TRASH.LNK HOME/DESKTOP/BASKET.LNK")
    cmd("echo pin1=C:/apps/guide > home/config/panel.ini")
    cmd("echo accent=#abcdef > home/themes/palette.ini")
    cmd("mv apps/player home/player")
    cmd("del apps/clock.d2")
    pc.bus:replace(disk(target))
    cmd("update A:","без форматирования")
    keys(27,"C:/>")
    local hard=pc.bus.hdd.disk
    local previous=hard:transfer(0,1)
    local failed=false
    function hard:transfer(first,n,data)
        if data and first==0 then failed=true return nil,-6 end
        return Disk.transfer(self,first,n,data)
    end
    cmd("update A:","без форматирования")
    keys("y","Ошибка чтения или записи")
    assert(failed and hard:transfer(0,1)==previous)
    off()
    boot(nil,"C:/>")
    cmd("cat autoexec.bat","timer 25")
    cmd("cat timer.txt"," ms")
    pc.bus:replace(disk(target))
    cmd("update A:","без форматирования")
    keys("н","Обновление завершено")
    assert(pc.bus.hdd.disk:transfer(0,1)~=previous)
    off()
    boot(nil,"C:/>")
    cmd("type autoexec.bat","@set USER=Саша")
    cmd("dir HOME/DESKTOP","BASKET.LNK")
    assert(not screen(pc):find("TRASH.LNK",1,true),"Вернулся удалённый ярлык")
    cmd("dir apps/player","Путь не найден")
    cmd("dir apps/clock.d2","Путь не найден")
    cmd("dir home/player","player.d2")
    cmd("type home/config/panel.ini","pin1=C:/apps/guide")
    cmd("type home/themes/palette.ini","accent=#abcdef")
    lab.record("Обновление","Отмена, потеря последнего сектора, повтор, сохранение настроек и игровых файлов")
    cmd("type games/story.txt","Тест\n 13")
    cmd("del apps/notepad.d2")
    cmd("echo повреждено > apps/calc.d2")
    off()
    boot(disk(target),"choose")
    keys(13,"update")
    keys(27,"A:/>")
    cmd("setup","choose")
    keys(0x110003,"choose")
    lab.write("pekos-install.bin",pc.frame)
    keys(13,"update")
    keys("y","done")
    off()
    boot(nil,"C:/>",true)
    cmd("dir apps","notepad.d2")
    cmd("dir apps/player","player.d2")
    cmd("dir apps/clock.d2","clock.d2")
    cmd("type home/config/panel.ini","pin1=C:/apps/guide")
    cmd("type home/themes/palette.ini","accent=#abcdef")
    cmd("dir apps/calc.d2","calc.d2")
    assert(screen(pc):match("calc%.d2%s+%d+ КиБ"),"Калькулятор остался повреждён после восстановления")
    cmd("type games/story.txt","Тест\n 13")
    cmd("type autoexec.bat","@set USER=Саша")
    lab.record("Восстановление","Enter открывает обновление. Возвращены программы, оставлены документы и настройки")
    power("reboot","restart")
    off()
    boot(nil,"C:/>",true)
    power("shutdown","off")
    off()
    boot(nil,"C:/>",true)
    power(nil,"off")
    lab.record("Питание","reboot, shutdown и кнопка корпуса в командной строке")
    off()
    lab.record("Приложения","Установка со сменного носителя, libc, фоновый процесс и сохранение файлов после перезапуска")
end
