-- Один экземпляр на хост. ПК делят кэш шрифта, но устройства и память у каждого свои
local Runtime=require("vm.runtime")
local Computer=require("machine.computer")
local Pool=require("machine.pool")
local Hardware=require("machine.hardware")
local Bus=require("machine.bus")
local Font=require("machine.font")
local Crypto=require("machine.crypto")
local Scheduler=require("machine.scheduler")
local Disk=require("machine.sectors")

local function new(host)
    local vm=Runtime.new(host.memory)
    local font=Font.new(host.font)
    local proof=Crypto.new(host.crypto)
    local a,b,c=host.version:match("^(%d+)%.(%d+)%.(%d+)%s*$")
    assert(a and tonumber(a)<1000 and tonumber(b)<1000 and tonumber(c)<1000,"Версия Peka Computer")
    local version=a*1000000+b*1000+tonumber(c)
    local api={vm=vm,firmware=host.firmware,scheduler=Scheduler,sectors=Disk,
               hardware=Hardware,pool={},computer={}}

    function api.computer.new(image,options)
        return Computer.new(image,options,font,proof,version)
    end

    function api.pool.new(image,ram_limit,count_limit)
        return Pool.new(image,ram_limit,count_limit,font,proof,version)
    end

    -- Хост решает, когда включить ПК и где хранить страницы диска
    function api.connect(pc,pool,config,devices)
        pc.hardware=config
        if devices.rtc then pc.rtc=devices.rtc end
        if devices.sound then pc.sound=devices.sound end
        if devices.clock then pc:startClock(devices.clock) end
        pc.bus=Bus.new(pc,config,devices.hdd,devices.floppy,devices.usb)
        if not devices.direct then
            pc.bios={pool=pool,loader=vm.loader,settings=devices.settings or 0,save=devices.save}
        end
        return pc
    end

    -- Для отдельной машины достаточно конфигурации и набора устройств
    function api.boot(parts,devices)
        local image=vm.prepare(host.firmware(true))
        local config=assert(Hardware.configure(parts,image.ram))
        local pool=api.pool.new(image,config.ram,1)
        local pc=assert(pool:acquire("main"))
        return api.connect(pc,pool,config,devices),pool
    end

    return api
end

return {new=new}
