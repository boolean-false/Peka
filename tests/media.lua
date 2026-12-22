-- Два небольших образа из tools/media.py. Игровые ресурсы для этой проверки не нужны
return function(box,pid,case,choose)
    local api=require("peka:media_api")
    local storage=require("peka:storage")
    local archive=require("peka:machine/archive")
    local bus=require("peka:machine/bus")
    local hardware=case.hardware
    local doom,quake="peka_media:disk_doom","peka_media:disk_quake"
    assert(api.VERSION==1 and api.image(doom)=="peka_media:disks/doom.img")
    assert(hardware.fits(9,doom) and hardware.fits(9,quake) and not hardware.fits(7,quake))
    assert(item.icon(item.index(doom))=="items:d2m_doom" and item.icon(item.index(quake))=="items:d2m_quake")
    local spec={item=doom,image="doom.img",sectors=32768,label="Doom"}
    assert(api.register(spec))
    spec.image="other.img"
    assert(not api.register(spec))
    assert(api.image(doom)=="peka_media:disks/doom.img")
    choose(box,9,doom)
    local config=assert(hardware.configure(box.parts))
    assert(config.disk==32768)
    local disk=assert(storage.mount(box,9,config.disk))
    assert(not disk.data and not disk.store.base)
    local a,b,zero=string.rep("A",512),string.rep("B",512),string.rep("\0",512)
    assert(disk:transfer(31,2)==a..b and #disk.data==16384)
    assert(disk:transfer(32,2)==b..zero and disk:transfer(0,1)==a)
    assert(disk:transfer(32767,1)==zero and select(2,disk:transfer(0,1,a))==-5)
    local size,sum=disk.store.fingerprint()
    assert(size==16896 and sum==archive.sum(a:rep(32)..b))
    local second=assert(storage.mount(box,9,config.disk))
    assert(second:transfer(32,1)==b)
    second:close()
    assert(disk:transfer(0,1)==a)
    local pc={resources={},hardware=config}
    pc.bus=bus.new(pc,config,nil,disk)
    local bag=player.get_inventory(pid)
    local choice=assert(case.choice(bag,8))
    assert(case.exchange(box,pid,9,choice,pc))
    assert(not disk.store and not disk.data and select(2,disk:transfer(0,1))==-4)
    local drive=pc.bus.drive
    assert(drive.caps==5 and drive.value==65536 and box.parts[9]==quake)
    local active=drive.disk
    assert(active:transfer(0,1)==string.rep("Q",512))
    -- Если в паке пропал файл, обмен возвращает обе вещи на прежние места
    api.clear()
    assert(not api.image(doom) and not hardware.fits(9,quake))
    for _,bad in ipairs({"../doom.img","other:doom.img","a/b.img",""}) do
        spec.image=bad
        assert(not api.register(spec))
    end
    spec.image="missing.img"
    assert(api.register(spec))
    assert(api.register{item=quake,label="Quake",image="quake.img",sectors=65536})
    assert(not case.exchange(box,pid,9,case.choice(bag,8),pc))
    assert(item.name(inventory.get(bag,8))==doom and item.name(inventory.get(box.inv,8))==quake)
    assert(drive.disk==active and active:transfer(0,1)==string.rep("Q",512))
    assert(case.exchange(box,pid,9,nil,pc) and not active.store and not drive.disk)
    -- С тем же паком оба обычных носителя должны остаться чистыми и доступными для записи
    for _,name in ipairs({"d2_data","d2_data32"}) do
        local id=item.index("peka:"..name)
        inventory.set(bag,7,id,1)
        assert(case.exchange(box,pid,9,case.choice(bag,7),pc))
        local blank=drive.disk
        assert(drive.caps==7 and blank:transfer(0,1)==zero and blank:transfer(0,1,b))
        assert(case.exchange(box,pid,9,nil,pc) and not blank.store)
        local slot=inventory.find_by_item(bag,id)
        assert(case.exchange(box,pid,9,case.choice(bag,slot),pc))
        assert(drive.disk:transfer(0,1)==b and case.exchange(box,pid,9,nil,pc))
    end
    print("D2_OK","Диски отдельного пака, границы страниц, защита от записи, замена и извлечение")
    print("D2_OK","Чистые диски 16 и 32 МиБ сохраняют данные при подключённом паке")
end
