-- Роутер мода и сеть движка. Доступ к GitHub Pages только для test:update --live
return function(a,blank,pid,ticks,shoot,loadHdd,app,test,choose)
    local mode=os.getenv("D2_NET")
    local ethernet=require("peka:ethernet")
    local terminal=require("peka:terminal")
    local chassis=require("peka:chassis")
    local Net=require("peka:machine/network")
    local screen=require("peka:machine/console")
    local x,y,z=a.x,a.y,a.z
    local k=chassis.key(x+2,y,z)
    local function place(dx,dz,name)
        block.place(x+dx,y,z+dz,block.index("peka:"..name),0,pid)
    end
    local function untilReady(message,check,pc,timeout)
        local start=time.precise_time()
        local endAt=start+(timeout or (pc and 30 or 6))
        local steps=0
        repeat
            ticks(1)
            steps=steps+1
            local v=check()
            if v then return v end
        until time.precise_time()>=endAt
        local context=""
        if pc then
            context=("\n%s   %d тиков   %d кадров   %.2f с   %s\n%s\n%s"):format(pc.bios and "BIOS" or "ОС",
                steps,pc.frames,pc:seconds(),terminal.fault(pc.box) or tostring(pc.queued),pc.serial,screen(pc))
        end
        error("Нет события   "..message..context)
    end
    block.set(blank.x,blank.y,blank.z,0,0)
    for dx=-2,6 do
        for dz=-1,2 do block.set(x+dx,y-1,z+dz,block.index("base:planks"),0) end
    end
    chassis.cover(a,false)
    place(4,0,"t40")
    for dx=1,3 do place(dx,0,dx==2 and "router" or "net_cable") end
    if not vc.is_headless() then
        place(-1,0,"desktop") place(-1,1,"keyboard")
        place(5,0,"lcd") place(5,1,"keyboard_t")
        for i,name in ipairs({"net_cable","d_link","router"}) do
            inventory.set(player.get_inventory(pid),i+2,block.get_picking_item(block.index("peka:"..name)),1)
        end
        for dx=0,4 do
            for dz=2,5 do block.set(x+dx,y-1,z+dz,block.index("base:planks"),0) end
        end
        player.set_pos(pid,x+2.5,y+.2,z+4.7)
        player.set_rot(pid,0,-16)
    end
    ticks(8)
    local b=assert(chassis.get(x+4,y,z))
    if vc.is_headless() then terminal.configure({sound=false}) end
    for _,box in ipairs({a,b}) do
        assert(terminal.exchange(box,pid,9))
        if mode=="update" and os.getenv("PEK_LIVE")=="no" then
            inventory.set(player.get_inventory(pid),33,item.index("peka:d2_hd32"),1)
            choose(box,7,"d2_hd32")
        end
        loadHdd(box)
        if mode~="play" then assert(chassis.saveSettings(box,3)) end
        -- Во время проверки окна обе ОС запускаются без открытого монитора
        if mode=="display" or mode=="update" then assert(chassis.background(box,1)) end
        assert(terminal.start(box))
    end
    if mode=="play" then
        print("D2_OK","Два ПК с PekOS. NET PEERS покажет соседей. ПКМ по роутеру открывает разрешения.")
        app.sleep_until(function() return not world.is_open() or input.is_pressed("key:f8") end)
        return
    end
    local function view() return assert(ethernet.view(k,1)) end
    local v=untilReady("Два сетевых адаптера",function()
        local status=view()
        if #status.peers==2 then return status end
    end)
    if mode~="quake-world" then assert(v.online,"В этой сборке VoxelCore нет внешней сети") end
    assert(not v.internet)
    local n,m=v.peers[1],v.peers[2]
    if n.key~=a.key then n,m=m,n end
    assert(not n.gateway and not m.gateway and n:find(m.name)==m)
    local function prompt(pc,expected,after)
        untilReady(expected or "PekOS",function()
            if after and pc.frames==after then return end
            local text=screen(pc)
            return text:match("C:[/\\]>%s*$") and (not expected or text:find(expected,1,true))
        end,pc)
    end
    if mode=="quake-world" then
        assert(n:join(v.name,"")==0 and m:join(v.name,"")==0)
        block.destruct(x+1,y,z,pid)
        block.destruct(x+3,y,z,pid)
        untilReady("Оба игрока на Wi-Fi",function() return n.wifi and m.wifi and n:find(m.name)==m end)
        local function open(pc)
            if hud.is_inventory_open() then hud.close_inventory() ticks(2) end
            local box=pc.box
            player.set_selected_slot(pid,6)
            assert(events.emit(block.name(box.id)..".interact",box.x,box.y,box.z,pid))
            ticks(3)
            assert(not pc.queued and hud.is_inventory_open())
        end
        local function launch(pc,args)
            open(pc)
            prompt(pc)
            pc:input("cd games\r")
            untilReady("Каталог",function() return screen(pc):match("C:/games>%s*$") end,pc)
            pc:input("quake -d2status "..args.."\r")
            untilReady("E1M1",function() return pc.serial:find("[D2 map maps/e1m1.bsp]",1,true) end,pc)
        end
        launch(n.pc,"-listen 2 +map e1m1")
        launch(m.pc,"+connect "..n.name)
        untilReady("Оба игрока",function() return n.pc.serial:find("[D2 LAN 2]",1,true) end,n.pc)
        local clock=time.precise_time
        local function measure(mode)
            local start,frames,rx=clock(),m.pc.frames,m.rx
            local last,updates,worst=start,0,0
            repeat
                ticks(1)
                local now=clock()
                worst=math.max(worst,now-last)
                if m.rx~=rx then last,rx,updates=now,m.rx,updates+1 end
            until clock()-start>=2
            print("D2_OK","E1M1 Wi-Fi",mode,m.pc.frames-frames,"кадров клиента за 2 с",updates,"обновлений, макс. мс",math.ceil(worst*1000),n.lost+m.lost,"потерь")
            assert(updates>0 and frames<m.pc.frames and n.lost+m.lost==0)
            assert(worst<.3,"Пауза в передаче достигла порога индикатора Quake")
        end
        measure("Обычный фон")
        open(n.pc)
        local before=n.pc.frames
        untilReady("Экран сервера",function() return n.pc.frames>before end,n.pc)
        assert(terminal.setBackground(n.pc.box,1))
        assert(n.pc.priority)
        open(m.pc)
        measure("Приоритет")
        hud.close_inventory()
        print("D2_OK","После смены монитора сервер снова рисует кадры")
        return
    end
    if mode=="display" then
        local pid=hud.get_player()
        world.set_day_time(.52)
        player.set_selected_slot(pid,9)
        player.set_pos(pid,x+2.5,y+.6,z+3.55)
        player.set_rot(pid,0,-24)
        untilReady("Рабочий стол PekOS",function()
            return n.pc.inputMode==11 and m.pc.inputMode==11 and n.pc.frames>=7 and m.pc.frames>=7
        end,n.pc)
        assert(a.t40~=b.t40 and b.t40 and a.parts[5]==b.parts[5])
        assert(Net.command(n,77,23,0,0,m.ip.."\0peka",4)==4)
        untilReady("Индикаторы сети обеих плат",function()
            return bit.band(n.pc.indication or 0,4)>0 and bit.band(m.pc.indication or 0,4)>0
        end)
        assert(n.pc.fan and m.pc.fan)
        local d2,t40=audio.get_volume(n.pc.fan),audio.get_volume(m.pc.fan)
        assert(d2>t40 and t40>0 and d2*d2+t40*t40<.057^2,"Общий уровень механики")
        print("D2_OK","Два корпуса, индикаторы пакета, громкость вентиляторов D2 и T40",
            string.format("%.3f / %.3f",d2,t40))
        local old=player.get_camera(pid)
        local camera=cameras.get("peka:keyboard")
        player.set_camera(pid,camera.cid)
        local avatar=entities.get(player.get_entity(pid)).skeleton
        local visible=avatar:is_visible()
        avatar:set_visible(false)
        test.press("f1")
        local function station(name,eye,height,depth,at,fov)
            camera:set_zoom(1)
            camera:set_fov(fov)
            camera:set_pos({x+eye,y+height,z+depth})
            camera:look_at({x+at,y+.40,z+1})
            ticks(6)
            shoot(name)
        end
        station("net-line",2.5,2.28,7.98,2.5,36)
        station("station-d2",-1.13,1.61,3.96,-.12,31)
        station("station-t40",6.13,1.61,3.96,5.12,31)
        test.press("f1")
        avatar:set_visible(visible)
        player.set_camera(pid,old)
        ticks(3)
        assert(events.emit("peka:router.interact",x+2,y,z,pid))
        ticks(4)
        local router=gui.get_env("peka:router")
        router.document.ssid.text="Peka Lab"
        test.click(router.document.internet)
        test.click(router.document.save)
        ticks(4)
        assert(view().password=="","Сохранение открытой сети создало пароль")
        router.document.password.text="net123"
        test.click(router.document.save)
        ticks(3)
        test.click(router.document.save)
        ticks(3)
        shoot("net-router")
        assert(view().name=="Peka Lab" and view().internet and view().password=="net123",
            view().name.."  "..tostring(view().internet).."  "..#view().password.."  "..router.document.notice.text)
        hud.close_inventory()
        block.destruct(x+1,y,z,pid)
        untilReady("Переход на Wi-Fi",function() return not n.line end)
        assert(events.emit("peka:desktop.interact",x-1,y,z,pid))
        ticks(4)
        local panel=gui.get_env("peka:display").document
        local function click(u,t)
            local pos,size=panel.glass.wpos,panel.glass.size
            local before=n.pc.frames
            test.click({exists=true,wpos={pos[1]+(u+.5)*size[1]/640-1,pos[2]+(t+.5)*size[2]/400-1},size={2,2}})
            untilReady("Ответ рабочего стола",function() return n.pc.frames>before end,n.pc)
            ticks(3)
        end
        click(544,386)
        click(486,266)
        n.pc:input("net123")
        ticks(5)
        shoot("net-password")
        test.press("enter")
        untilReady("Подключение через PekOS",function() return n.wifi and n:find(m.name)==m end,n.pc)
        ticks(5)
        shoot("net-wifi")
        -- Подключённый провод оставляет те же флаги M1 и адрес при смене
        -- сохранённой сети другой программой. Проверяем обновление без F5.
        place(1,0,"net_cable")
        untilReady("Сеть поверх кабеля",function() return n.line and not n.wifi end)
        local scans=0
        local original=Net.command
        Net.command=function(adapter,id,op,...)
            if adapter==n and op==24 then scans=scans+1 end
            return original(adapter,id,op,...)
        end
        untilReady("Перечитать профиль Ethernet",function() return scans>0 end,n.pc)
        local flags,ip=n.flags,n.ip
        assert(n:join()==0 and n.flags==flags and n.ip==ip)
        scans=0
        untilReady("Смена Wi-Fi при неизменном IP",function() return scans>0 end,n.pc)
        Net.command=original
        assert(n:join("Peka Lab","net123")==0)
        block.destruct(x+1,y,z,pid)
        untilReady("Возврат к сети",function() return n.wifi end)
        test.press("escape")
        hud.close_inventory()
        player.set_pos(pid,x-.5,y+.48,z+2.6)
        player.set_rot(pid,0,-12)
        ticks(8)
        assert(events.emit("peka:keyboard.interact",x-1,y,z+1,pid))
        ticks(4)
        assert(require("peka:view").zoom()>1)
        test.press("enter")
        ticks(4)
        local controls=require("peka:controls")
        assert(controls.desktop())
        local http=tonumber(os.getenv("D2_NET_HTTP"))
        local fd=Net.command(n,77,20,0,5000,"GET\0http://127.0.0.1:"..http.."/\0\0",0)
        untilReady("Подтверждение на мониторе",function() return panel.consent.visible and panel.allow.enabled end)
        assert(not controls.desktop() and not panel.typing.focused)
        shoot("net-request")
        test.click(panel.allow)
        untilReady("Возврат захвата",function() return not panel.consent.visible and controls.desktop() end)
        untilReady("Ответ HTTP",function() return Net.command(n,77,21,fd,0,"",0)==200 end)
        assert(view().total==1)
        Net.command(n,77,13,fd,0,"",0)
        local incoming=Net.command(n,77,18,0,4173,"",0)
        untilReady("Предупреждение",function() return panel.consent.visible and view().request.incoming end)
        test.press("escape")
        untilReady("Отказ игрока",function() return not panel.consent.visible and controls.desktop() end)
        assert(Net.command(n,77,14,incoming,4,"",0)==-13)
        Net.command(n,77,13,incoming,0,"",0)
        hud.close_inventory()
        assert(events.emit("peka:router.interact",x+2,y,z,pid))
        ticks(4)
        test.click(router.document.access)
        test.click(router.document.revoke)
        assert(view().total==0)
        hud.close_inventory()
        print("D2_OK","Роутер, Wi-Fi в PekOS, пароль, HTTP, возврат ввода, отказ от входящего порта и отзыв")
        return
    end
    assert(ethernet.configure(k,"Lab","test",true))
    if mode=="update" then
        return assert(loadstring(file.read("script:updates.lua"),"@tests/updates.lua"))()(
            n,m,k,view,prompt,untilReady)
    end
    prompt(n.pc)
    prompt(m.pc)
    -- На macOS VoxelCore 0.33.1 иногда пишет EBADF из потока recv внутри close
    local bridge=n.world.bridge
    local drop=bridge.drop
    function bridge:drop(socket)
        if not socket.socket then return drop(self,socket) end
        print("D2_SOCKET_BEGIN")
        drop(self,socket)
        print("D2_SOCKET_END")
    end
    local function call(op,fd,arg,data,cap)
        return Net.command(n,77,op,fd or 0,arg or 0,data or "",cap or 0)
    end
    local function wait(fd,event)
        return untilReady("Сокет "..fd.."  "..event,function()
            local ready=call(14,fd,event)
            assert(ready>=0,"Ошибка сокета "..fd.."  "..ready)
            return ready>0
        end)
    end
    local function open(op,port,host,protocol)
        local fd=call(op,0,port,host)
        assert(fd>0,"Запрос "..op.."  "..fd)
        local q=view().request
        assert(q and q.protocol==protocol and q.ip==n.ip and call(14,fd,15)==8)
        assert(ethernet.decide(k,q.id,true) and not ethernet.decide(k,q.id,true))
        wait(fd,4)
        return fd
    end
    local host="127.0.0.1"
    local tcp,udp,http=tonumber(os.getenv("D2_NET_TCP")),tonumber(os.getenv("D2_NET_UDP")),tonumber(os.getenv("D2_NET_HTTP"))
    if mode=="clients" then
        block.destruct(x+1,y,z,pid)
        untilReady("Отключение Ethernet",function() return not n.line end)
        n.pc:input("lua ex/wifi.lua Lab test\r")
        prompt(n.pc,"Lab   Пароль   Подключено")
        assert(n.wifi and n:find(m.name)==m)
        local function client(protocol,port,example,result)
            n.pc:input("lua ex/"..example.."\r")
            local request=untilReady("Запрос для "..protocol,function() return view().request end,n.pc)
            assert(request.host==host and request.protocol==protocol and request.port==port)
            assert(ethernet.decide(k,request.id,true))
            prompt(n.pc,result)
            assert(n.count==0 and bridge.count==0)
        end
        client("TCP",tcp,"echo.lua tcp "..host.." "..tcp,"TCP   Ответ совпал")
        client("UDP",udp,"echo.lua udp "..host.." "..udp,"UDP   Ответ совпал")
        client("HTTP",http,"web.lua http://"..host..":"..http.."/","HTTP")
        assert(screen(n.pc):find("200",1,true) and screen(n.pc):match("Байт%s+"..#"Peka\n"))
        n.pc:input("lua ex/wifi.lua --leave\r")
        untilReady("Отключение Wi-Fi из Lua",function() return not n.line end,n.pc)
        prompt(n.pc,"Lab   Пароль   Сохранено")
        n.pc:input("lua ex/wifi.lua --saved\r")
        prompt(n.pc,"--saved\n Lab")
        n.pc:input("lua ex/wifi.lua --forget Lab\r")
        prompt(n.pc,"--forget Lab\n Lab   Пароль\n C:/>")
        terminal.remove(a.x,a.y,a.z)
        terminal.remove(b.x,b.y,b.z)
        print("D2_OK","Гостевая Lua через роутер VoxelCore. Двоичное эхо TCP и UDP, заголовки и тело HTTP")
        return
    end
    local denied=call(16,0,tcp,host)
    local q=assert(view().request)
    assert(q.port==tcp and call(8,denied,0,"x")==-11)
    assert(ethernet.decide(k,q.id,false))
    assert(call(14,denied,4)==-13 and view().total==0)
    call(13,denied)
    local binary="D\0\255\1agger"
    local function echo(fd)
        assert(call(8,fd,0,binary)==#binary)
        local buffer=""
        repeat
            wait(fd,1)
            local count,chunk=call(9,fd,0,nil,64)
            assert(count>0,tostring(count))
            buffer=buffer..chunk
        until #buffer>=#binary
        assert(buffer==binary)
    end
    local stream=open(16,tcp,host,"TCP")
    echo(stream)
    call(13,stream)
    stream=call(16,0,tcp,host)
    assert(not view().request and view().total==1)
    wait(stream,4)
    ethernet.revoke(k,view().grant.id)
    assert(call(8,stream,0,binary)==-13)
    call(13,stream)
    local dgram=open(17,udp,host,"UDP")
    echo(dgram)
    call(13,dgram)
    print("D2_OK","TCP и UDP VoxelCore, двоичные данные, отказ, повторное разрешение и отзыв")
    local url="http://"..host..":"..http
    n.pc:input("net get "..url.."/broken result.txt\r")
    local consent=untilReady("Разрешение для NET GET",function() return view().request end,n.pc)
    assert(consent.protocol=="HTTP" and consent.port==http and consent.ip==n.ip)
    untilReady("Подсказка в терминале",function()
        return screen(n.pc):find("Подтвердите адрес",1,true)
    end,n.pc)
    assert(ethernet.decide(k,consent.id,true))
    prompt(n.pc,"Неожиданный ответ")
    n.pc:input("net get "..url.."/ result.txt\r")
    prompt(n.pc,"Загружено")
    n.pc:input("type result.txt\r")
    prompt(n.pc,"Peka")
    n.pc:input("net get "..url.."/terminal\r")
    prompt(n.pc,"│風↖│")
    local cells=n.pc.card[0].text.cells
    -- Два столбца для иероглифа и один для стрелки
    local ink=string.char(185,84,13,0)
    local start=assert(cells:find(ink,1,true))
    for i=1,2 do assert(cells:sub(start+i*16,start+i*16+3)==ink) end
    assert(cells:sub(start+48,start+51)~=ink)
    assert(not view().request)
    print("D2_OK","net get из PekOS. Файл записан только при успехе, цветной текст с широким знаком выведен в консоль")
    local web=call(20,0,2500,"POST\0"..url.."/\0X-Test: M1\0"..binary)
    wait(web,4)
    assert(call(21,web)==201,"HTTP "..call(21,web))
    local _,headers=call(22,web,0,nil,1024)
    assert(headers:find("X-Reply: M1",1,true))
    local size,body=call(9,web,0,nil,128)
    assert(body==binary and size==#binary and call(9,web,0,nil,1)==0)
    call(13,web)
    web=call(20,0,2500,"GET\0"..url.."/redirect\0\0")
    wait(web,4)
    assert(call(21,web)==302)
    call(13,web)
    print("D2_OK","HTTP VoxelCore, заголовки, двоичный POST и запрет перехода на другой адрес")

    for _,op in ipairs({18,19}) do
        local port=network.find_free_port()
        assert(port and port>0)
        local tcpMode=op==18
        local server=open(op,port,"",tcpMode and "TCP" or "UDP")
        local client=open(op-2,port,host,tcpMode and "TCP" or "UDP")
        assert(call(8,client,0,binary)==#binary)
        wait(server,1)
        if tcpMode then
            local peer=call(7,server)
            wait(peer,1)
            assert(select(2,call(9,peer,0,nil,64))==binary)
            assert(call(8,peer,0,binary)==#binary)
            call(13,peer)
        else
            local size,packet=call(11,server,0,nil,128)
            assert(size==#binary and packet:sub(69)==binary)
            assert(call(10,server,0,packet)==#binary)
        end
        wait(client,1)
        assert(select(2,call(9,client,0,nil,64))==binary)
        call(13,client)
        call(13,server)
    end
    print("D2_OK","Входящие TCP и UDP по отдельному разрешению, ответ клиенту")
    local listener=Net.command(m,88,4,0,3412,"",0)
    local fd=call(5,0,3412,m.ip)
    assert(listener>0 and fd>0)
    block.destruct(x+1,y,z,pid)
    untilReady("Разрыв кабеля",function() return #view().peers==1 end)
    assert(call(8,fd,0,binary)==-104 and call(16,0,tcp,host)==-101)
    n.pc:input("net wifi\r")
    prompt(n.pc,"Lab")
    n.pc:input("net join Lab test\r")
    prompt(n.pc,"Сеть сохранена в PekOS")
    assert(n.wifi and n:find(m.ip)==m and not inventory.get_data(a.inv,0,"peka:wifi"))
    place(1,0,"net_cable")
    untilReady("Приоритет Ethernet",function() return n.line and not n.wifi end)
    block.destruct(x+1,y,z,pid)
    untilReady("Возврат к Wi-Fi",function() return n.wifi end)
    assert(n:find(m.ip)==m)
    local waiting=Net.command(m,88,16,0,tcp,host,0)
    local pending=assert(view().request)
    assert(waiting>0 and pending.pc==m.key)
    assert(ethernet.configure(k,"Lab","test",false))
    assert(not view().request and not ethernet.decide(k,pending.id,true))
    assert(Net.command(m,88,14,waiting,4,"",0)==-13)
    assert(not n.gateway and view().total==0 and n:find(m.ip)==m)
    assert(call(16,0,tcp,host)==-101)
    local function command(line,expected)
        local before=n.pc.frames
        n.pc:input(line.."\r")
        prompt(n.pc,expected,before)
    end
    command("net leave","Wi-Fi отключён")
    assert(not n.line)
    command("net join Lab","Сеть сохранена в PekOS")
    local saved=assert(n.wifi).id
    command("net forget Lab","Сеть удалена")
    assert(not n.line)
    command("net join Lab","Неверный пароль Wi-Fi")
    assert(not n.line)
    command("net join Lab test","Сеть сохранена в PekOS")
    assert(n.wifi)
    place(6,2,"router")
    ticks(3)
    local other=chassis.key(x+6,y,z+2)
    assert(ethernet.configure(other,"Studio","",false))
    command("net join Studio","Сеть сохранена в PekOS")
    assert(n.wifi and n.wifi.name=="Studio")
    command("net saved","net saved\n Studio\n Lab")
    block.destruct(x+6,y,z+2,pid)
    untilReady("Возврат к предыдущей сети",function() return n.wifi and n.wifi.id==saved end,n.pc)
    command("net forget Studio","Сеть удалена")
    assert(n.wifi and n.wifi.id==saved)
    command("type C:/sys/wifi.dat","Доступ запрещён")
    terminal.remove(a.x,a.y,a.z)
    terminal.remove(b.x,b.y,b.z)
    assert(n.count==0 and m.count==0)
    local function swapDisks()
        local data=inventory.get_all_data(a.inv,6)
        inventory.set(a.inv,6,inventory.get(b.inv,6),1,inventory.get_all_data(b.inv,6))
        inventory.set(b.inv,6,inventory.get(a.inv,6),1,data)
    end
    swapDisks()
    place(1,0,"net_cable")
    assert(terminal.start(a) and terminal.start(b))
    local peers=untilReady("Перестановка HDD",function()
        local v=view()
        if #v.peers==2 then return v.peers end
    end)
    for _,nic in ipairs(peers) do
        prompt(nic.pc)
        if nic.key==a.key then assert(not nic.selected) else assert(nic.selected==saved) end
    end
    terminal.remove(a.x,a.y,a.z)
    terminal.remove(b.x,b.y,b.z)
    block.destruct(x+1,y,z,pid)
    swapDisks()
    print("D2_OK","Профиль следует за HDD. Чужой диск без подключения, разрешение недоступно программам")
    app.close_world(true)
    app.open_world("PekaTest")
    app.sleep_until(function() return block.get(x+2,y,z)~=-1 and block.get(x,y,z)~=-1 end)
    ticks(8)
    ethernet=require("peka:ethernet")
    terminal=require("peka:terminal")
    chassis=require("peka:chassis")
    a=assert(chassis.get(x,y,z))
    -- Проверяем первый доступ к роутеру без предварительных событий о блоках
    ethernet.reset()
    ethernet.sync(x+2,y,z)
    assert(view().name=="Lab" and view().password=="test" and not view().internet and view().total==0)
    assert(terminal.start(a))
    local recovered=untilReady("Wi-Fi после загрузки мира",function() return view().peers[1] end,nil,20)
    assert(recovered.wifi and recovered.wifi.id==saved and not recovered.gateway)
    block.destruct(x+2,y,z,pid)
    untilReady("Снятие роутера",function() return not recovered.line end)
    place(2,0,"router")
    ticks(3)
    assert(ethernet.configure(k,"Lab","test",false))
    assert(not recovered.line,"Новый роутер унаследовал подключения старого")
    assert(recovered:join("Lab","test")==0 and recovered.wifi.id~=saved)
    local previous=recovered.wifi.id
    terminal.remove(a.x,a.y,a.z)
    print("D2_OK","Смена Ethernet и Wi-Fi, загрузка сети с HDD, замена роутера")
    local publication=require("peka:publication")
    local path=pack.data_file("peka","wifi.json")
    assert(ethernet.save())
    local current=publication.active(path)
    local bytes=file.read(current)
    local broken=json.parse(bytes)
    broken.routers[k].internet="false"
    for _,bad in ipairs({"{",json.tostring(broken)}) do
        file.write(current,bad)
        ethernet.reset()
        ethernet.sync(x+2,y,z)
        assert(view().error and not view().internet and not ethernet.configure(k,"Lab","test",true))
        assert(not ethernet.save() and file.read(current)==bad,"Перезаписан повреждённый каталог")
    end
    publication.remove(path)
    ethernet.reset()
    ethernet.sync(x+2,y,z)
    assert(ethernet.configure(k,"Lab","test",false))
    local nic=ethernet.attach({box=a})
    assert(not nic.wifi and nic:join("Lab","test")==0 and nic.wifi.id~=previous)
    nic:detach()
    print("D2_OK","Повреждение и утрата каталога не восстанавливают старое разрешение Wi-Fi")
end
