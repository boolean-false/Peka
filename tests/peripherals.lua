return function(lab)
    local function pcFor(code,ram,clock,mode)
        local program={{types="iii",params=0,result="i",code=code}}
        local image=lab.vm.prepare(lab.vm.encode(program,{ram=ram or 16}),mode)
        return lab.computer.new(image,{clock=clock})
    end
    local function request(port,arg,ram,clock)
        return pcFor({{"iconst",1,arg},{"sys",2,port,1},{"ret",2}},ram,clock)
    end
    local function value(pc)
        assert(pc:run(4000)=="halt")
        return pc.cpu.value
    end
    local function word(n)
        return string.char(n%256,math.floor(n/256)%256,math.floor(n/65536)%256,math.floor(n/16777216)%256)
    end
    local function reads(id,pos,dst,n)
        return word(id)..word(pos)..word(dst)..word(n)
    end

    local version=value(request(43,-1))
    assert(version>0 and value(request(43,-2))>=2)
    local function minimal(port,arg)
        local pc=request(port,arg,36)
        pc.proof=nil
        pc.font=require(lab.game and "peka:machine/font" or "machine.font").new()
        return value(pc)
    end
    assert(minimal(43,-1)==version and minimal(43,-2)==0)
    assert(minimal(38,0)==-1 and minimal(41,0)==-38)
    local info=request(43,0,64)
    info.hardware=lab.hardware.configure(lab.hardware.factory)
    info.bus=lab.bus.new(info,info.hardware)
    info.cpu:write(0,word(64)..word(1)..word(info.bus.devices[3].handle))
    assert(value(info)==0 and info.cpu:read(12,12)==word(version)..word(4)..word(3))
    assert(info.cpu:read(32,12)=="D2 Graphics\0")
    do
        local events,closed={},0
        local function device(name)
            return {protocol=name,version=1,open=function(emit)
                events[name]=emit
                return {
                    request=function(_,op,bytes)
                        if op==3 then error("Отказ устройства") end
                        return name..bytes
                    end,
                    close=function() closed=closed+1 end
                }
            end}
        end
        local bus=lab.bus.new(info,info.hardware,nil,nil,{device("pad"),device("led")})
        local function call(id,gen,op,data,cap)
            local pc=request(44,0,96)
            pc.bus=bus
            pc.cpu:write(0,reads(32,1,id,gen)..reads(op,32,#data,cap or 64)..data)
            local rc=value(pc)
            return rc<0 and rc or pc.cpu:read(32,rc)
        end
        local a,b=bus.usb[1],bus.usb[2]
        local id,gen,send=a.handle,a.generation,events.pad
        assert(call(id,gen,1,"\0k")=="pad\0k" and call(b.handle,b.generation,2,"1")=="led1")
        assert(call(id,gen,3,"")==-5 and call(id,gen,1,"",65)==-22)
        assert(send("key") and call(id,gen,0,"",2)==-90 and call(id,gen,0,"")=="key")
        assert(call(id,gen,0,"")==-11)
        for i=1,16 do assert(send("x")) end
        assert(not send("x") and not events.led(string.rep("x",4097)))
        bus:plug(1,nil)
        assert(not send("key") and call(id,gen,1,"")==-4 and closed==1)
        local disconnected=call(0,0,0,"")
        assert(disconnected:sub(1,8)==word(1)..word(0))
        bus:plug(1,device("pad"))
        assert(call(0,0,0,"")==reads(1,14,a.handle,a.generation))
        assert(call(a.handle,gen,1,"")==-4 and call(id,a.generation,1,"")==-4)
        assert(call(a.handle,a.generation,0,"")==-11 and call(b.handle,b.generation,1,"2")=="led2")
        bus:close()
        assert(closed==3 and not events.pad("x") and not events.led("x"))
        lab.record("USB","Два протокола, события, отказ устройства, снятие и повторное подключение")
    end
    local function glyph(code,width)
        local pc=request(38,0,36)
        pc.cpu:write(0,word(code))
        assert(value(pc)==width,"Ширина знака "..code)
        return pc.cpu:read(4,32)
    end
    local blank=("\0"):rep(32)
    assert(value(request(38,1,36))==-2 and value(request(38,-1,36))==-2)
    assert(glyph(0xd800,-2)==blank and glyph(0x110000,-2)==blank)
    assert(glyph(0x2800,1)==blank and glyph(0x28ff,1)~=blank)
    assert(glyph(0x301,0)~=blank and glyph(0xfe0f,0)==blank)
    assert(glyph(0x4e2d,2)~=glyph(0x1f642,2) and glyph(0x2198,1)~=blank)
    assert(glyph(0x10ffff,1)==glyph(0xfffd,1))
    lab.record("ПЗУ M1","Ударение, селектор, Брайль, стрелка, иероглиф, эмодзи, замена и границы ОЗУ")

    local now=10
    local function clock() return now end
    local timed=pcFor({{"sys",1,4,1},{"iconst",2,250},{"sys",2,10,2},{"sys",3,4,1},
                       {"sub",3,3,1},{"ret",3}},16,clock)
    now=10.125
    local state,used,delay=timed:run(10)
    assert(state=="sleep" and used==3 and delay==0.25)
    now=10.25
    timed:keyboard(9)
    timed:buttons(3)
    timed:suspend()
    now=1000
    assert(timed:seconds()==0.25 and timed.keyboardState[0].mask==0 and #timed.keyboardState[0]==0 and timed.keys==0)
    timed:startClock(clock)
    state,used,delay=timed:run(10)
    assert(state=="sleep" and used==0 and delay==0.125 and timed.cpu.steps==3)
    now=1000.125
    assert(value(timed)==250 and timed.cpu.steps==6)
    assert(value(request(4,0))==-1 and value(request(10,1))==-1)
    assert(value(request(10,-1,16,clock))==-2 and value(request(10,60001,16,clock))==-2)
    assert(value(request(10,0,16,clock))==0)
    local wrap=request(4,0,16,clock)
    now=now+2147483.648+0.125
    assert(value(wrap)==125)

    local keys=pcFor({{"sys",1,5,1},{"jmp",1}})
    local function readKey(arg)
        keys.cpu.stack[1].r[1]=arg or 0
        assert(keys:run(2)=="budget")
        return keys.cpu.stack[1].r[1]
    end
    assert(not pcall(keys.keyboard,keys,-1) and not pcall(keys.keyboard,keys,2^31))
    keys:keyboard(65)
    keys:keyboard(65)
    keys:keyboard(0)
    assert(readKey()==65 and readKey()==0 and readKey()==0)
    for i=1,40 do keys:keyboard(i) end
    for i=9,40 do assert(readKey()==i) end
    assert(readKey()==40)
    local chars=pcFor({{"sys",2,30,1},{"jmp",1}})
    local function readText(mode)
        chars.cpu.stack[1].r[1]=mode or 0
        chars:run(2)
        return chars.cpu.stack[1].r[2]
    end
    assert(readText()==-1 and readText(-2)==0)
    chars:input("ЯЁA😀\r\n")
    chars:input(0x110001)
    assert(readText(-3)==6 and readText()==1071 and readText()==1025 and readText()==65)
    assert(readText()==128512 and readText()==13 and readText()==0x110001 and readText()==0)
    chars:input("a\3b")
    assert(readText(3)==1 and readText(3)==0 and readText()==97 and readText()==98)
    assert(readText(-5)==0 and chars.guestPaste and readText(-2)==0 and not chars.guestPaste)
    chars:input(("x"):rep(1100))
    assert(readText(-3)==1024)
    chars:releaseKeys()
    assert(readText()==0 and readText(-1)==0 and readText()==-1)
    local rtc=request(31,0)
    rtc.rtc=function() return 0xfedcba98 end
    assert(value(rtc)==bit.tobit(0xfedcba98))
    local held={["key:w"]=true,["key:up"]=true,["key:right-ctrl"]=true,["key:left-shift"]=true,["key:f2"]=true}
    keys:releaseKeys()
    lab.readKeys(function(name) return held[name] end,nil,keys)
    local first,second=readKey(4),readKey(5)
    assert(first==1+256+2^26 and second==1+128,("Физические клавиши   %08x %08x"):format(first,second))
    assert(readKey(-1)==1 and readKey(-1)==9 and readKey(-1)==27)
    assert(readKey(-1)==32 and readKey(-1)==39 and readKey(-1)==0)
    held["key:w"]=false
    lab.readKeys(function(name) return held[name] end,"key:right-ctrl",keys)
    assert(readKey(-1)==288 and readKey(-1)==295 and readKey(5)==0 and readKey(4)==1+256+2^26)
    assert(readKey(1)==129 and readKey(1)==0 and readKey(8)==-2)
    assert(lab.readKeys(function(name) return name=="key:escape" end)==1024)

    local pointer=lab.pointer
    assert(value(request(28,-1))==0 and value(request(28,6))==-2 and value(request(29,0))==-1)
    local mouse=pcFor({{"iconst",1,5},{"sys",2,28,1},{"iconst",1,1},{"sys",2,29,1},{"jmp",4}},17)
    assert(mouse:run(3)=="budget" and mouse.inputMode==5)
    pointer.push(mouse,-20,7,1,1)
    pointer.push(mouse,3,1,1,-2)
    pointer.push(mouse,1,0,0,0)
    assert(pointer.read(mouse,2)==-2 and #mouse.mouseQueue==2)
    local function readMouse()
        assert(mouse:run(2)=="budget")
        return mouse.cpu.stack[1].r[2]
    end
    assert(readMouse()==1 and mouse.cpu:read(1,16)==reads(-17,8,1,-1))
    assert(readMouse()==1 and mouse.cpu:read(1,16)==reads(1,0,0,0))
    assert(readMouse()==0)
    pointer.push(mouse,12,35,3,0)
    mouse:releaseKeys()
    assert(readMouse()==1 and mouse.cpu:read(1,16)==reads(0,0,0,0))
    assert(pointer.mode(mouse,2)==0)
    for i=1,40 do pointer.push(mouse,i,i,1,0) end
    assert(#mouse.mouseQueue==32 and readMouse()==1 and mouse.cpu:read(1,16)==reads(9,9,1,0))
    assert(pointer.mode(mouse,8)==-2 and pointer.mode(mouse,12)==-2)
    assert(pointer.mode(mouse,11)==0 and not mouse.mouseQueue)
    assert(pointer.mode(mouse,5+16+25600)==-2 and pointer.mode(mouse,27)==-2)
    assert(pointer.mode(mouse,11+25600)==0 and mouse.pointerSpeed==100)
    assert(pointer.settings(mouse)==11+25600 and mouse.inputMode==11)
    pointer.push(mouse,20,7,0,0)
    pointer.push(mouse,21,6,0,0)
    for i=1,40 do pointer.push(mouse,i,i,1,0) end
    pointer.push(mouse,40,40,0,1)
    assert(#mouse.mouseQueue==4)
    for _,event in ipairs({{21,6,0,0},{1,1,1,0},{40,40,1,0},{40,40,0,1}}) do
        assert(readMouse()==1 and mouse.cpu:read(1,16)==reads(unpack(event)))
    end
    mouse:releaseKeys()
    assert(readMouse()==1 and mouse.cpu:read(1,16)==reads(0,0,0,0))
    assert(pointer.mode(mouse,0)==0 and not mouse.mouseQueue and not mouse.pointerSpeed)

    local active={}
    local serial,updates,positions=0,0,{}
    local output={
        load=function(slot,rate,data)
            assert(slot==1 and rate==11025 and data=="abc")
            return data
        end,
        play=function(sample,volume,pitch)
            assert(sample=="abc" and volume==1 and pitch==1)
            serial=serial+1
            active[serial]=true
            return serial
        end,
        update=function(id,volume,pitch)
            assert(active[id] and volume==0 and pitch==2)
            updates=updates+1
        end,
        pan=function(id,pan)
            assert(active[id])
            positions[#positions+1]=pan
        end,
        active=function(id) return active[id] end,
        stop=function(id) active[id]=nil end
    }
    local audio=lab.sound.new(output)
    local function sound(port,arg,desc)
        local m=request(port,arg,19)
        m.sound=audio
        if desc then m.cpu:write(0,desc.."abc") end
        return value(m)
    end
    for port=11,20 do assert(value(request(port,-1))==-1) end
    assert(sound(11,-1)==0 and sound(20,0)==3 and sound(17,0)==-1)
    assert(sound(11,4)==-2 and sound(11,0,reads(1,11025,4,16))==-2)
    assert(sound(11,0,reads(1,0,3,16))==-2 and sound(12,1)==-2)
    assert(sound(11,0,reads(1,11025,3,16))==0)
    assert(sound(11,0,reads(1,11025,3,16))==-2)
    local play=bit.tobit(0x80ff0001)
    local h=sound(12,play)
    assert(h==1 and sound(13,h)==1 and sound(15,bit.tobit(0xc0000001))==0)
    assert(sound(15,bit.tobit(0xc0000001))==0 and updates==1)
    for _,pos in ipairs({128,0,0,255,255,128}) do
        assert(sound(16,h+pos*65536)==0)
    end
    assert(table.concat(positions,",")=="0,255,128" and audio.panChanges==3)
    assert(sound(16,0x1000000)==-2 and sound(16,-1)==-2)
    assert(sound(14,h)==0 and sound(13,h)==0 and not next(active))
    for i=1,32 do assert(sound(12,play)>0) end
    assert(sound(12,play)==-1)
    active[3]=nil
    assert(sound(12,play)>0)
    audio:stopAll()
    assert(not next(active) and audio.bytes==3 and audio.played==34)

    -- Тот же порт, что на реальном ПК. Диалог разрешения и микрофон заменяет источник PCM
    do
        local grant,now,block=nil,0,"до доступа"
        local card=lab.sound.new({input={
            clock=function() return now end,request=function(f) grant=f end,
            info=function() return {channels=2,sample_rate=48000,bits_per_sample=16} end,
            fetch=function(token) assert(token=="access"); return block end
        }})
        local pc=request(40,-1,32)
        pc.sound=card
        local function capture(arg) return card:request(pc.cpu,40,arg) end
        assert(card:request(pc.cpu,20,0)==32 and capture(-1)==-13)
        card:inputFrame(true)
        assert(value(pc)==0 and capture(-2)==0)
        card:inputFrame(false)
        grant("access")
        card:inputFrame(true)
        assert(capture(-2)==-13)
        assert(capture(-1)==0)
        now=31
        card:inputFrame(true)
        grant("access")
        assert(capture(-2)==-13 and capture(-3)==0 and capture(-1)==0)
        grant("access")
        assert(capture(-2)==48000 and capture(-4)==2 and card:request({},40,-2)==-16)
        card:inputFrame(true)
        block="\1\2\3\4\5\6\7\8"
        card:inputFrame(true)
        pc.cpu:write(0,word(30)..word(1))
        assert(capture(0)==-2 and capture(25)==-2)
        pc.cpu:write(0,word(8)..word(1))
        assert(capture(0)==1 and pc.cpu:read(8,4)==block:sub(1,4))
        assert(capture(0)==1 and pc.cpu:read(8,4)==block:sub(5) and capture(0)==0)
        card:inputFrame(true)
        block=("a"):rep(32768)
        card:inputFrame(true)
        assert(capture(-5)==2)
        card:suspend()
        assert(not card.capture and capture(-2)==-13)
        card:resume()
        card:inputFrame(true)
        assert(capture(-1)==0)
        pc.hardware=lab.hardware.configure(lab.hardware.factory)
        pc.bus=lab.bus.new(pc,pc.hardware)
        local handle=pc.bus.devices[4].handle
        lab.hardware.replace(pc,6)
        grant("access")
        assert(not pc.bus.handles[handle] and not pc.sound and not card.capture and not card.output)
        assert(capture(-2)==-1 and not pc.stalled)
    end

    -- Дорожка имеет свой регулятор, не занимает голос и не зависит от чужого ПК
    local level,playing,closed
    output.track=function(slot,volume,loop)
        if slot~=17 then return nil end
        assert(loop)
        level,playing=volume,true
        return 800
    end
    output.volume=function(id,value) assert(id==800) level=value end
    output.active=function(id) return id==800 and playing or active[id] end
    output.pause=function(id) assert(id==800 and playing) playing=false end
    output.resume=function(id) assert(id==800 and not playing) playing=true end
    output.stop=function(id)
        if id==800 then playing=false else active[id]=nil end
    end
    output.release=function() closed=true end
    assert(sound(20,0)==7 and sound(19,3)==0 and sound(19,4)==-2)
    assert(sound(17,131072)==-2 and sound(18,256)==-2)
    assert(sound(17,-1)==-2 and sound(18,-1)==-2 and sound(19,-1)==-2)
    assert(sound(18,51)==0 and sound(17,65536+17)==0 and level==0.2)
    assert(sound(17,99)==-1 and sound(19,3)==1)
    assert(sound(18,255)==0 and level==1)
    assert(sound(20,-1)==100 and sound(20,306)==0 and level==.5)
    audio:setGain(.5)
    assert(level==.25 and sound(20,357)==-2 and sound(20,-1)==50)
    audio:setGain(1)
    assert(sound(20,356)==0 and level==1)
    local pool=lab.pool.new(request(1,1).cpu.image)
    local one,two=pool:acquire("one"),pool:acquire("two")
    one.sound=audio
    two.sound=lab.sound.new(output)
    assert(not two.sound.song and not next(two.sound.samples))
    local voice=sound(12,play)
    assert(voice>0 and two.sound:request(two.cpu,13,voice)==0)
    assert(two.sound:request(two.cpu,14,voice)==0 and sound(13,voice)==1)
    one:suspend()
    assert(not playing and not next(active))
    one:startClock(clock)
    assert(playing and sound(19,3)==1)
    assert(sound(19,1)==0 and sound(19,3)==2)
    one:suspend()
    one:startClock(clock)
    assert(not playing and sound(19,3)==2)
    assert(sound(19,2)==0 and playing)
    assert(sound(19,0)==0 and not playing and sound(19,3)==0)
    assert(sound(17,65536+17)==0)
    playing=false
    assert(sound(19,3)==0 and not audio.song)
    assert(sound(17,65536+17)==0)
    pool:remove("one")
    assert(closed and not playing and not one.sound)
    audio:close()
    assert(sound(20,0)==-1)
    pool:clear()
    assert(pool.count==0 and pool.bytes==0 and not two.sound)
    -- Музыкальный выход может существовать отдельно от PCM
    local live={}
    local music=lab.sound.new({
        track=function(slot,volume,loop)
            assert(volume==1 and not loop)
            local id=slot+100
            live[id]=true
            return id
        end,
        stop=function(id) live[id]=nil end,
        active=function(id) return live[id] end
    })
    assert(music:request(nil,20,0)==4 and music:request(nil,11,-1)==-1)
    assert(music:request(nil,17,0)==0 and live[100])
    assert(music:request(nil,17,65535)==0 and not live[100] and live[65635])
    music:close()
    assert(not next(live))
    lab.record("Звуковая карта","32 голоса, панорама, пауза, смена дорожки и изоляция ПК")

    local source=("abcdefghijklmnopqrstuvwxyz"):rep(3000)
    local resources=request(6,0)
    resources:attach(0,source)
    assert(value(resources)==#source and value(request(6,0))==-1)
    assert(not pcall(resources.attach,resources,0,""))
    assert(not pcall(resources.attach,resources,65536,""))
    local function read(id,pos,dst,n)
        local pc=request(7,0,65552)
        pc:attach(0,source)
        pc.cpu:write(0,reads(id,pos,dst,n))
        return pc
    end
    assert(value(request(7,-1))==-2 and value(request(7,1))==-2)
    assert(value(read(9,0,16,1))==-2)
    assert(value(read(0,#source,65552,0))==0)
    for _,args in ipairs({{#source,16,1},{0,17,65536},{0,16,65537},{4294967295,0,1},{1,4294967295,4}}) do
        local pc=read(0,unpack(args))
        assert(value(pc)==-2 and pc.bytesRead==0 and pc.cpu:read(16,3)=="\0\0\0")
    end
    local large=read(0,10,16,65536)
    assert(large:run(2)=="budget" and large.bytesRead==64 and large.cpu.status=="wait")
    assert(large.cpu:read(16,65)==source:sub(11,74).."\0")
    assert(not pcall(large.service,large),"Повторная обработка запроса внутри чтения")
    -- Дескриптор уже прочитан, его нельзя подменить между квантами
    large.cpu:write(0,reads(0,2048,0,1))
    state,used=large:run(1000)
    assert(state=="budget" and used==1000 and large.bytesRead==1001*64)
    state,used=large:run(23)
    assert(state=="budget" and used==23 and not large.pending and large.cpu.steps==2)
    assert(value(large)==65536 and large.ioCost==1023 and large.bytesRead==65536)
    assert(large.cpu:read(16,65536)==source:sub(11,65546))
    local overlap=read(0,0,0,65)
    assert(value(overlap)==65 and overlap.ioCost==1 and overlap.cpu:read(0,65)==source:sub(1,65))

    -- Доходим до конца ресурса за пределами максимального размера образа D2IR
    local blob=("0123456789abcdef"):rep(262144).."!"
    for _,mode in ipairs({"ref","auto"}) do
        local pc=pcFor({{"sys",2,7,1},{"ret",2}},65552,nil,mode)
        pc:attach(12,blob)
        pc.cpu:write(0,reads(12,#blob-65536,16,65536))
        local total=0
        repeat
            state,used=pc:run(3)
            assert((state=="budget" or state=="halt") and used>=1 and used<=3)
            total=total+used
        until state=="halt"
        assert(total==1025 and pc.cpu.value==65536 and pc.cpu.steps==2)
        assert(pc.cpu:read(16,65536)==blob:sub(-65536))
    end

    local display=pcFor({{"iconst",1,0},{"sys",2,8,1},{"iconst",1,768},{"sys",3,9,1},{"ret",3}},64768)
    assert(value(request(8,1,768))==-2 and value(request(9,0,64000))==-2)
    display.cpu:write(0,"\1\2\3"..("\0"):rep(254*3).."\254\253\252")
    display.cpu:write(768,("\255\0"):rep(32000))
    assert(display:run(2)=="budget")
    display.cpu:write(0,("\0"):rep(768))
    local pixels
    state,used,pixels=display:run(10,true)
    assert(state=="frame" and used==2 and display.frames==1)
    assert(pixels==("\254\253\252\255\1\2\3\255"):rep(32000) and value(display)==1)
    -- Проверяем каждый индекс, невыравненный буфер до конца ОЗУ и повторное использование карты
    local frames=pcFor({{"iconst",1,1},{"sys",2,8,1},{"iconst",1,769},{"sys",3,9,1},{"jmp",1}},64769)
    local indices={}
    for i=0,255 do indices[i+1]=string.char(i) end
    frames.cpu:write(769,table.concat(indices):rep(250))
    local first,expected,buffer
    for offset=0,7 do
        local rgb,rgba={},{}
        for i=0,255 do
            rgb[i+1]=string.char((i+offset)%256,(255-i+offset)%256,(i*17+offset)%256)
            rgba[i+1]=rgb[i+1].."\255"
        end
        frames.cpu:write(1,table.concat(rgb))
        assert(frames:run(8)=="frame" and frames.frame==table.concat(rgba):rep(250))
        if not first then
            first,expected,buffer=frames.frame,table.concat(rgba):rep(250),frames.indexed.pixels
        end
        assert(first==expected and frames.indexed.pixels==buffer)
    end
    for _,addr in ipairs({-1,770}) do
        local outside=pcFor({{"iconst",1,1},{"sys",2,8,1},{"iconst",1,addr},{"sys",3,9,1},{"ret",3}},64769)
        assert(value(outside)==-2 and outside.indexed and outside.frames==0)
    end
    -- Проверка кадра до публикации и возврат к прежней палитре без переустановки
    local video=pcFor({{"iconst",1,32},{"sys",2,8,1},{"iconst",1,0},{"sys",2,26,1},
        {"sys",2,26,1},{"sys",2,26,1},{"iconst",1,800},{"sys",2,9,1},{"ret",2}},256800)
    video.cpu:write(0,reads(32,1,640,400)..reads(2,800,32,0).."\4\5\6")
    assert(video:run(2)=="budget")
    video.cpu:write(32,"\7\8\9")
    assert(video:run(2)=="frame" and video.width==640 and video.height==400)
    local snapshot=video.frame
    assert(snapshot==("\7\8\9\255"):rep(256000))
    video.cpu:write(0,reads(32,1,320,200)..reads(1,801,0,0))
    assert(video:run(1)=="budget" and video.cpu.stack[1].r[2]==-2)
    assert(video.frames==1 and video.frame==snapshot and video.width==640)
    video.cpu:write(20,word(800))
    assert(video:run(1)=="frame" and video.width==320 and video.height==200)
    assert(video.frame==("\0"):rep(256000))
    assert(video:run(2,true)=="frame" and video.frame==("\4\5\6\255"):rep(64000) and value(video)==1)
    assert(value(request(26,-1))==-2 and value(request(26,1,32))==-2)
    for _,bad in ipairs({{0,31},{4,2},{8,320},{12,200},{16,3},{20,801},{24,256033},{28,1}}) do
        local invalid=request(26,0,256800)
        invalid.cpu:write(0,reads(32,1,640,400)..reads(2,800,32,0))
        invalid.cpu:write(bad[1],word(bad[2]))
        assert(value(invalid)==-2 and not invalid.frame and not invalid.video8)
    end
    assert(value(request(27,-1))==-1 and value(request(27,0))==-1)
    lab.record("Периферия","часы, UTC, ожидание, текст UTF-8, клавиатура, мышь, чтение по частям, смена видеорежима, палитра, PCM, панорама и музыка")
end
