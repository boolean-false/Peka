-- Две независимые программы на необработанном диске, без PekOS
return function(lab)
    local disk
    if lab.game and os.getenv("D2_OS")=="yes" then
        local media=require("peka:media_api")
        local path=assert(media.image("peka:"..media.boot))
        disk=Bytearray_as_string(file.read_bytes(path))
    else
        disk=lab.read("kernel.img")
    end
    local pool=lab.pool.new(lab.vm.prepare(lab.program("bios.d2")))
    local screen=lab.screen
    local now=0
    local function frame(pc)
        for i=1,600 do
            local state,used,delay=pc:run(32768)
            assert(used<=32768)
            if state=="frame" and not pc.bios then return pc end
            if state=="sleep" then now=now+delay+0.001
            else assert(state=="frame" or state=="budget",state) end
        end
        error("Нет ответа второго ядра")
    end
    local function boot(data)
        local pc=pool:acquire("sdk")
        pc.font=require(lab.game and "peka:machine/font" or "machine.font").new()
        pc.proof=nil
        now=0
        pc.hardware=assert(lab.hardware.configure(lab.hardware.factory))
        pc:startClock(function() return now end)
        pc.bus=lab.bus.new(pc,pc.hardware,nil,lab.sectors.open({fresh=true,readonly=true,base=data},32768),{})
        pc.bios={pool=pool,loader=lab.vm.loader,settings=2}
        return frame(pc)
    end
    local pc=boot(disk)
    assert(screen(pc):find("SERIAL     OK",1,true),screen(pc))
    assert(pc.width==320 and pc.height==240 and screen(pc):find("W  →  DRAW",1,true))
    local pointer=assert(pc.card.pointer)
    assert(pointer.id==3 and pointer.x==4 and pointer.y==4 and pc.inputMode==11)
    pc.bus:plug(2,{protocol="lab:pad",version=1,open=function()
        return {request=function() return "" end}
    end})
    frame(pc)
    assert(screen(pc):find("USB 2   LAB/PAD",1,true),screen(pc))
    pc.bus:plug(2,nil)
    frame(pc)
    assert(not screen(pc):find("LAB/PAD",1,true))
    pc:keyboard(1,1)
    frame(pc)
    assert(pc.card[0].active=="vram")
    pc:keyboard(0,1)
    lab.pointer.push(pc,100,51,1,0)
    frame(pc)
    local pixel=(51*320+100)*4+1
    assert(pc.frame:sub(pixel,pixel+3)==string.rep(string.char(255),4))
    pc:keyboard(1024)
    frame(pc)
    assert(pc.card[0].active=="text" and screen(pc):find("SERIAL     OK",1,true))
    assert(pc.serial=="K" and not next(pc.system.slots) and pool.bytes==262144)
    pool:clear()
    local i=#disk-511
    pc=boot(disk:sub(1,i-1)..string.char((disk:byte(i)+1)%256)..disk:sub(i+1))
    assert(screen(pc):find("BOOT ERROR",1,true) and pc.serial=="")
    pool:clear()
    lab.record("SDK ядра","BIOS, D2B1, изоляция, системный вызов 42, выдача порта, свой шрифт, клавиша W, спрайт, рисование и повреждённый образ")
end
