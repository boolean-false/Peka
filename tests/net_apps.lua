-- Две независимые ОС. Команды и ходы вводим с клавиатуры, ответ читаем с экрана M1
return function(lab)
    local Lan=require("machine.lan")
    local screen=lab.screen
    local f=assert(io.open(os.getenv("D2_NET_HDD"),"rb"))
    local base=f:read("*a")
    f:close()
    local now=0
    local network=Lan.new()
    local pool=lab.pool.new(lab.vm.prepare(lab.program("bios.d2")))
    local function boot(id)
        local pc=pool:acquire(id)
        pc.hardware=assert(lab.hardware.configure({"d2_m1","d2_cpu100","d2_ram16",false,"d2_video",false,"d2_hd32","d2_fdd"}))
        local pages={}
        local disk=lab.sectors.open({fresh=true,base=base,
            read=function(key) return pages[key] end,
            write=function(key,data) pages[key]=data return 0 end},pc.hardware.hdd)
        pc:startClock(function() return now end)
        pc.bus=lab.bus.new(pc,pc.hardware,assert(disk))
        pc.bios={pool=pool,loader=lab.vm.loader,settings=3}
        network:attach(pc,id,tonumber(id))
        return pc
    end
    local a,b=boot("1"),boot("2")
    local line={count=2}
    local links={["1"]=line,["2"]=line}
    network:connect(links)
    local function run(pc)
        local state,n=pc:run(65536)
        if state~="sleep" and state~="budget" and state~="frame" then
            error(state.."   "..pc.serial.."\n"..screen(pc))
        end
        now=now+n/100000000
        return state=="sleep"
    end
    local function match(pc,s)
        local text=screen(pc)
        if s==true then return text:match("C:/>%s*$") end
        return text:find(s,1,true)
    end
    local function wait(wantA,wantB)
        for i=1,24000 do
            local idleA=run(a)
            local idleB=run(b)
            if idleA and idleB then
                if (not wantA or match(a,wantA)) and (not wantB or match(b,wantB)) then return end
                now=now+.018
            end
        end
        error(("Нет события %s / %s\n%s\n%s"):format(tostring(wantA),tostring(wantB),screen(a),screen(b)))
    end
    local function cmd(pc,text)
        pc:input(text.."\r")
        now=now+.08
    end
    local function check(pc,needle)
        assert(match(pc,needle),needle.."\n"..screen(pc))
    end
    wait(true,true)
    if os.getenv("D2_NET_APPS")=="quake" then
        local function untilGame(label,condition)
            for i=1,38000 do
                local idleA=run(a)
                local idleB=run(b)
                if idleA and idleB then now=now+.004 end
                if condition() then return end
                if i>800 and (not a.system.slots[3] and not a.pending or
                    label~="Сервер" and not b.system.slots[3] and not b.pending) then break end
            end
            error(label.."\n"..a.serial.."\n"..screen(a).."\n"..b.serial.."\n"..screen(b))
        end
        cmd(a,"cd games") cmd(b,"cd games")
        wait("C:/games>","C:/games>")
        cmd(a,"quake -d2status -nosound -listen 2 +map e1m1")
        untilGame("Сервер",function() return a.serial:find("[D2 map maps/e1m1.bsp]",1,true) end)
        cmd(b,"quake -d2status -nosound +connect pc-1")
        untilGame("Второй игрок",function()
            return a.serial:find("[D2 LAN 2]",1,true) and b.serial:find("[D2 map maps/e1m1.bsp]",1,true)
        end)
        local sent,received,fa,fb=a.nic.tx,b.nic.tx,a.frames,b.frames
        untilGame("Обмен после входа",function()
            return a.frames>=fa+3 and b.frames>=fb+3 and a.nic.tx>sent and b.nic.tx>received
        end)
        assert(a.nic.rx==b.nic.tx and b.nic.rx==a.nic.tx and a.nic.lost+b.nic.lost==0)
        lab.record("Quake LAN","Два игрока на E1M1, двусторонний обмен, байт",a.nic.tx,b.nic.tx)
        pool:clear()
        return
    elseif os.getenv("D2_NET_APPS")=="sdk" then
        cmd(a,"cc ex/hello_net.c -o greet.d2")
        cmd(b,"lua ex/reply.lua")
        wait(true,"Ожидаю приветствие")
        cmd(a,"greet")
        wait(true,true)
        check(a,"Ответ из Lua!")
        check(b,"Привет из C!")
        lab.record("Peka Dev","собранный в PekOS C и Lua на другом ПК обменялись двоичными сообщениями UDP")
    else
        cmd(a,"ipconfig")
        cmd(b,"ping pc-1")
        wait(true,true)
        check(a,"10.0.0.1")
        check(b,"Ответ от pc-1")
        cmd(b,"net recv copy.d2")
        wait(true,"NET SEND pc-2")
        cmd(a,"net send pc-2 bin/net.d2")
        wait(true,true)
        check(a,"Отправлено")
        check(b,"Получено")
        cmd(b,"copy.d2 peers")
        wait(true,true)
        check(b,"10.0.0.1")
        cmd(a,"net serve bin/hello.d2")
        wait("NET FETCH pc-1",true)
        cmd(b,"net fetch 10.0.0.1 test.d2")
        wait(true,true)
        cmd(b,"net recv test.d2")
        wait(true,true)
        check(b,"Имя уже занято")
        lab.record("NET","проверка связи, отправка и получение файла, запуск переданной программы, защита от замены")
        cmd(a,"net term /s pc-2")
        wait("NET TERM pc-1",true)
        cmd(b,"net term pc-1")
        wait("Подключён pc-2","pc-1>")
        cmd(b,"net")
        wait(nil,"10.0.0.1    Приём")
        cmd(b,"ps")
        wait(nil,"net.d2")
        cmd(b,"exit")
        wait(true,true)
        check(a,"Сеанс завершён")
        lab.record("NET TERM","просмотр адреса и процессов другой PekOS по кабелю")
        cmd(a,"chat")
        wait("CHAT pc-1",true)
        cmd(b,"chat pc-1")
        wait("Отправить","Отправить")
        local empty=b.frame
        cmd(a,"Уже в сети")
        wait("Уже в сети","Уже в сети")
        assert(b.frame~=empty,"После сообщения не обновился кадр получателя")
        cmd(b,"Вижу тебя")
        wait("Вижу тебя","Вижу тебя")
        lab.write("net-chat.bin",a.frame)
        network:connect({})
        wait(true,true)
        check(b,"Собеседник отключился")
        network:connect(links)
        lab.record("CHAT","сообщения на русском в обе стороны и возврат в обе оболочки при обрыве")
        cmd(a,"five")
        wait("FIVE pc-1",true)
        cmd(b,"five pc-1")
        wait("Ваш ход","Ход соперника")
        for i=1,5 do
            if i>1 then a:input(0x110001) end
            a:input(13)
            if i==5 then break end
            wait("Ход соперника","Ваш ход")
            if i==1 then b:input(0x110002) else b:input(0x110001) end
            b:input(13)
            wait("Ваш ход","Ход соперника")
        end
        wait("Вы выиграли","Соперник выиграл")
        lab.write("net-five.bin",a.frame)
        a:input(27) b:input(27)
        wait(true,true)
        cmd(a,"net recv cancelled")
        wait("NET SEND pc-1",true)
        a:input(3)
        wait(true,true)
        lab.record("FIVE","партия из девяти ходов с одинаковым результатом. Ожидание файла прервано Ctrl+C")
    end
    assert(a.nic.count==0 and b.nic.count==0,"Процесс оставил сокеты")
    pool:clear()
    assert(not next(network.nodes) and pool.bytes==0)
end
