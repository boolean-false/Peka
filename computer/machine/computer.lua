-- Экран получает копию кадра. Гость может сразу переиспользовать буфер
local verify=require("vm.verify")
local resources=require("machine.resources")
local indexed=require("machine.indexed")
local video=require("machine.video")
local graphics=require("machine.graphics")
local raster=require("machine.raster")
local pointer=require("machine.pointer")
local boot=require("machine.boot")
local tasks=require("machine.tasks")
local network=require("machine.network")
local crypto=require("machine.crypto")
local shared=require("machine.shared")
local usb=require("machine.usb")
local text=require("machine.text")
local keyboard=require("machine.keyboard")
local Computer={width=320,height=200,inputMode=0}
Computer.__index=Computer
local frame_size=Computer.width*Computer.height*4

function Computer.new(image,options,font,proof,version)
    options=options or {}
    return setmetatable({
        cpu=image:spawn(options.ram,options.args,options.depth),
        frames=0, keys=0, serial="", frame=nil,
        font=font, proof=proof, version=version, rtc=options.rtc or os.time,
        clock=options.clock, since=options.clock and options.clock(), elapsed=0,
        sound=options.sound, resources={}, keyboardState=keyboard.new(), ioCost=0, bytesRead=0
    },Computer)
end

function Computer:seconds()
    return self.elapsed+(self.clock and math.max(0,self.clock()-self.since) or 0)
end

function Computer:suspend()
    self.elapsed=self:seconds()
    self.clock=nil
    self:releaseKeys()
    if self.sound then self.sound:suspend() end
end

function Computer:startClock(clock)
    if self.stalled then return end
    self.elapsed=self:seconds()
    self.clock=clock
    self.since=clock()
    if self.sound then self.sound:resume() end
end

function Computer:disconnectVideo()
    if self.rasterJob then
        self.rasterJob.cpu:resume(-1)
        self.rasterJob=nil
    end
    self.hardware.outputs,self.hardware.raster,self.hardware.models[3]=0,false,nil
    self.frame,self.card,self.indexed,self.video8,self.rasterScratch=nil,nil,nil,nil,nil
    self.bus:remove(3)
end

function Computer:disconnect()
    self.shareJob=nil
    if self.nic then self.nic:detach() end
    if self.bus then self.bus:close() end
    if self.sound then self.sound:close() self.sound=nil end
end

-- Электроника корпуса остаётся под питанием. Вернуть исполнение может только сброс
function Computer:stall(reason)
    if not self.stalled then
        self:suspend()
        if self.pool then self.pool:release(self) end
        self:disconnect()
        self.stalled=reason
        self.cpu,self.system,self.current,self.bios=nil,nil,nil,nil
        self.pending,self.rasterJob,self.videoCost=nil,nil,nil
        self.softPower,self.powerButton,self.post=nil,nil,nil
        self.resources,self.indexed,self.video8,self.rasterScratch=nil,nil,nil,nil
        self.hardware.audio=false
        local other=self.card and self.card[1]
        self.card=other and other.frame and {[1]={frame=other.frame,frames=other.frames,
            width=other.width,height=other.height}} or nil
    end
    if reason=="cpu" then
        self.stalled=reason
        self:disconnectVideo()
    end
end

function Computer:buttons(mask)
    assert(verify.bounded(mask,0,7),"Неверное состояние кнопок")
    self.keys=mask
end

function Computer:attach(id,data)
    assert(verify.bounded(id,0,65535) and type(data)=="string" and #data<=67108864,
           "Неверный номер или размер ресурса")
    assert(not self.resources[id],"Ресурс уже подключён")
    self.resources[id]=data
end

function Computer:keyboard(mask,bank)
    keyboard.update(self.keyboardState,bank or 0,mask)
end

Computer.input=text.input
Computer.output=graphics.output

-- На плате одно непрочитанное нажатие. Ядро может опросить его без клавиатуры
function Computer:pressPower()
    if not self.softPower then return false end
    self.powerButton=true
    self.wakeAt=nil
    return true
end

function Computer:releaseKeys()
    keyboard.clear(self.keyboardState)
    self.keys=0
    pointer.release(self)
    text.release(self)
end

function Computer:service(stop,remaining)
    local cpu=self.cpu
    assert(cpu.status=="wait" and not self.pending and not self.rasterJob,"Нет нового запроса")
    local port,arg=cpu.value,cpu.argument
    if self.current and not tasks.allowed(self,port) then
        cpu:resume(-1)
    elseif self.hardware and self.hardware.outputs==0 and (port==2 or port==8 or port==9 or port==26) then
        cpu:resume(-1)
    elseif port==32 or port==33 then
        local result
        if port==32 then result=tasks.control(self,arg) else result=tasks.call(self,arg) end
        if not result then return port==33 and "call" or "switch" end
        cpu:resume(result)
    elseif port==1 then
        self.serial=self.serial:sub(-1023)..string.char(bit.band(arg,255))
        cpu:resume(0)
    elseif port==2 or port==9 then
        local size=port==2 and frame_size or frame_size/4
        if not verify.bounded(arg,0,cpu.size-size) or (port==9 and not self.indexed) then
            cpu:resume(-2)
            return "invalid"
        end
        self.frame=port==2 and cpu:read(arg,size) or self.indexed:convert(cpu,arg)
        self.width,self.height=Computer.width,Computer.height
        self.frames=self.frames+1
        if self.card and self.card[0] then self.card[0].active=nil end
        cpu:resume(stop and 1 or 0)
        return "frame"
    elseif port==3 then
        cpu:resume(self.keys)
    elseif port==4 and self.since then
        cpu:resume(math.floor(self:seconds()*1000)%2147483648)
    elseif port==5 then
        cpu:resume(keyboard.read(self.keyboardState,arg))
    elseif port==6 then
        local file=self.resources[arg]
        cpu:resume(file and #file or -1)
    elseif port==7 then
        local r=resources.request(cpu,self.resources,arg)
        if not r then cpu:resume(-2) return "invalid" end
        local cost,done=resources.transfer(cpu,r,(remaining or 1024)+1)
        if not done then self.pending=r end
        self.bytesRead=self.bytesRead+r.done
        return "device",math.max(0,cost-1)
    elseif port==8 then
        if not verify.bounded(arg,0,cpu.size-768) then cpu:resume(-2) return "invalid" end
        self.indexed=self.indexed or indexed.new(cpu.image.memory,frame_size/4)
        self.indexed:palette(cpu:read(arg,768))
        cpu:resume(0)
    elseif (port>=11 and port<=21 or port==35 or port==40) and self.sound then
        cpu:resume(self.sound:request(cpu,port,arg))
    elseif port==10 and self.since then
        if not verify.bounded(arg,0,60000) then cpu:resume(-2) return "invalid" end
        cpu:resume(0)
        -- Между проверкой очередей ядром и засыпанием мог завершиться квант
        if not self.current and self.nic and self.nic.interrupt then
            self.nic.interrupt=nil
            return "switch"
        end
        if arg>0 then
            self.wakeAt=self:seconds()+arg/1000
            return "sleep",nil,arg/1000
        end
    elseif port==34 or port==36 or port==37 or port==41 or port==42 or port==44 then
        local code,index,cost
        if port==34 then code,index,cost=graphics.request(self,arg)
        elseif port==37 then code,cost=network.request(self,arg)
        elseif port==41 then code,cost=crypto.request(self,arg)
        elseif port==42 then code,cost=shared.request(self,arg)
        elseif port==44 then code,cost=usb.request(self,arg)
        else code,cost=raster.request(self,arg) end
        if code~=nil then cpu:resume(code) end
        if cost and cost>(remaining or 0) then
            self.videoCost=cost-(remaining or 0)
            cost=remaining
        end
        if port~=34 then return (self.rasterJob or self.shareJob) and "switch" or "device",cost end
        if index==0 then return "frame",cost end
        return "switch",cost
    elseif port==43 then
        if arg==-1 then cpu:resume(self.version)
        elseif arg==-2 then cpu:resume((self.proof and 1 or 0)+(self.font.source and 2 or 0))
        elseif self.bus then cpu:resume(self.bus:describe(cpu,arg,self.version))
        else cpu:resume(-1) end
    elseif port==38 then
        cpu:resume(self.font:request(cpu,arg))
    elseif port==39 and not self.current then
        if arg==0 then
            cpu:resume(self.powerButton and 1 or 0)
            self.softPower,self.powerButton=true,nil
        elseif arg==1 or arg==2 then
            self.powerRequest=arg==2 and "restart" or "off"
            return "power"
        else cpu:resume(-2) return "invalid" end
    elseif port==30 then
        cpu:resume(text.request(self,arg))
    elseif port==31 and self.rtc then
        local seconds=self.rtc()
        if arg==0 or arg==1 then
            cpu:resume(bit.tobit(arg==0 and seconds or math.floor(seconds/4294967296)))
        else cpu:resume(-2) end
    elseif port==28 then
        cpu:resume(arg==-1 and self.inputMode or pointer.mode(self,arg))
    elseif port==29 then
        cpu:resume(pointer.read(self,arg))
    elseif port==26 then
        local frame,w,h=video.snapshot(self,arg)
        if not frame then cpu:resume(-2) return "invalid" end
        self.frame,self.width,self.height=frame,w,h
        self.frames=self.frames+1
        if self.card and self.card[0] then self.card[0].active=nil end
        cpu:resume(stop and 1 or 0)
        return "frame"
    elseif port==27 and self.bios then
        local bios=self.bios
        if arg==-1 then
            cpu:resume(bios.settings or 0)
        elseif not verify.bounded(arg,0,3) then
            cpu:resume(-2)
        elseif bios.save and not bios.save(self.box,arg) then
            cpu:resume(-6)
        else
            bios.settings=arg
            cpu:resume(0)
        end
    elseif port==25 and self.bus then
        cpu:resume(arg==0 and self.bus:bootDevice() or -2)
    elseif (port==22 or port==23 or (port==24 and self.bios)) and self.bus then
        local r=self.bus:request(cpu,port,arg)
        if type(r)=="number" then cpu:resume(r) return "device" end
        if r.boot then
            self.pending=r
            return "disk",0
        end
        local cost,done=self.bus:step(cpu,r,(remaining or 256)+1)
        if not done then self.pending=r end
        return "disk",cost-1
    else
        cpu:resume(-1)
    end
    return "device"
end

-- Ограничиваем число переходов гость-хост в пределах одного запуска
local function run(self,budget,stop)
    if self.wakeAt then
        local left=self.wakeAt-self:seconds()
        if left>0 then return "sleep",0,left end
        self.wakeAt=nil
    end
    local spent,events=0,0
    if self.pending then
        local r=self.pending
        if r.task then return "budget",tasks.step(self,r,budget) end
        if r.boot then
            local cost,done=boot.step(self,r,budget)
            if done then self.pending=nil end
            return "budget",cost
        end
        if r.handle then
            local cost,done=self.bus:step(self.cpu,r,budget)
            self.ioCost=self.ioCost+cost
            if done then self.pending=nil end
            return "budget",cost
        end
        local before=r.done
        local cost,done=resources.transfer(self.cpu,r,budget)
        self.bytesRead=self.bytesRead+r.done-before
        self.ioCost=self.ioCost+cost
        spent=cost
        if done then self.pending=nil end
        if spent==budget then return "budget",spent end
    end
    repeat
        -- Не дробим обычный базовый блок большой программы на границе кванта
        local cpu=self.cpu
        local step=cpu.image.info.compact and cpu.slice or cpu.run
        local state,used,result=step(cpu,budget-spent)
        spent=spent+used
        if state~="wait" then return state,spent,result end
        local event,extra,delay=self:service(stop,budget-spent)
        if extra then
            self.ioCost=self.ioCost+extra
            spent=spent+extra
        end
        events=events+1
        if event=="frame" then return event,spent,self.frame end
        if event=="power" then return "halt",spent,0 end
        if event=="sleep" then return event,spent,delay end
        if event=="disk" or event=="switch" then return "budget",spent end
        if event=="call" then return "call",spent end
    until spent>=budget or events==64
    return "budget",spent
end

function Computer:stepRaster()
    self.videoCost=(self.videoCost or 0)+raster.step(self)
end

function Computer:stepShared()
    local result,cost=shared.step(self)
    if result then self.cpu:resume(result) end
    self.videoCost=(self.videoCost or 0)+cost
end

function Computer:run(budget,stop)
    assert(verify.bounded(budget,1,67108864),"Неверный бюджет ПК")
    if self.stalled then return "sleep",0,math.huge end
    if self.rasterJob and not self.videoCost then self:stepRaster() end
    if self.shareJob and not self.videoCost then self:stepShared() end
    if self.videoCost then
        local used=math.min(self.videoCost,budget)
        self.videoCost=used<self.videoCost and self.videoCost-used or nil
        self.ioCost=self.ioCost+used
        return "budget",used
    end
    if self.current then return tasks.slice(self,budget,stop,run) end
    return run(self,budget,stop)
end

return Computer
