-- До карты кадры загрузки не входят в замер. Время физики одинаково на обоих хостах
return function(lab)
    local sound=os.getenv("D2_SOUND")=="yes"
    local check=os.getenv("D2_QUAKE")=="check"
    local count=tonumber(os.getenv("D2_FRAMES")) or 3
    local now,pcm,active,since=0,0,false,0
    local step=tonumber(os.getenv("D2_STEP_MS")) or 0
    local stereo=false
    local function feed(s)
        pcm=pcm+#s/4
        if s:find("[^%z]") then active=true end
        if check and not stereo then
            for i=1,#s,4 do
                local a,b,c,d=s:byte(i,i+3)
                if a~=c or b~=d then stereo=true break end
            end
        end
    end
    local card=sound and lab.sound.new({
        pcm=function(rate,s,volume,raw)
            assert(rate==11025 and raw)
            since=now
            feed(s)
            return 1,feed
        end,
        time=function() return now-since end,
        active=function() return true end,
        stop=function() end
    }) or nil
    local before=lab.time()
    local image=lab.vm.prepare(lab.game and lab.firmware() or lab.read("boot.d2"))
    local pc=lab.computer.new(image,{clock=function() return now end,sound=card})
    pc:attach(0,lab.read("resource0.bin"))
    local soft=os.getenv("D2_SOFT")=="yes"
    local compare=os.getenv("D2_COMPARE_RASTER")=="yes"
    pc.hardware={outputs=soft and 1 or 2,raster=not soft}
    local mask=tonumber(os.getenv("D2_RASTER_MASK"))
    if mask and not soft then
        local service=pc.service
        function pc:service(...)
            if self.cpu.value==36 and self.cpu.argument==-1 then
                self.cpu:resume(mask)
                return "device"
            end
            return service(self,...)
        end
    end
    local play=os.getenv("D2_PLAYTEST")=="yes"
    local menu=os.getenv("D2_MENU")=="yes"
    pc:attach(1,(menu and "-d2status" or "-d2status +map e1m1")..(step>0 and " -d2clock" or "")..(sound and "" or " -nosound"))
    local cpu=pc.cpu
    local function failure(reason)
        local stack={}
        for i=1,cpu.depth do
            local f=cpu.stack[i]
            stack[i]=f.fid.."/"..f.pc
        end
        local f=cpu.stack[cpu.depth]
        local values={}
        for i,v in ipairs(f.r) do values[i]=tostring(v) end
        error(reason.." кадр "..pc.frames.."  "..cpu.steps.."  "..table.concat(stack," ").."\n"..table.concat(values," ").."\n"..pc.serial)
    end
    local flushes,traces=0,0
    local profile=os.getenv("D2_PROFILE")=="yes" and {}
    local times={}
    local rasterTime,rasterCalls=0,0
    local ops,sources={},{}
    local generated,owners={},{}
    local jitinfo=profile and not lab.game and require("jit.util").funcinfo
    local function trace(event,id,fn)
        if event=="flush" then flushes=flushes+1 end
        if event=="stop" then
            traces=traces+1
            if type(fn)=="function" then
                local id=owners[fn]
                if id then generated[id]=(generated[id] or 0)+1 end
                local info=jitinfo(fn)
                local name=info.source or "C"
                if name:find("machine/",1,true) then name=name..":"..tostring(info.linedefined) end
                sources[name]=(sources[name] or 0)+1
            end
        end
    end
    local function frame()
        local limit=cpu.steps+500000000
        repeat
            local t,previous=profile and lab.time(),cpu.steps
            local state,_,result=pc:run(profile and 4093 or 32768)
            if profile then
                -- Приписываем квант функции в точке остановки, это выборка, а не точная трасса
                local fid=cpu.stack[cpu.depth].fid
                profile[fid]=(profile[fid] or 0)+(cpu.steps-previous)
                times[fid]=(times[fid] or 0)+(lab.time()-t)
            end
            if state=="frame" then
                now=now+(step>0 and step/1000 or (play and check or menu) and .10 or .04)
                return
            elseif state=="sleep" then now=now+math.max(.020,result)
            elseif state~="budget" then failure(state.." "..tostring(result)) end
        until cpu.steps>limit
        failure("Превышен бюджет кадра")
    end
    if menu then
        repeat frame() until pc.serial:find("[D2 map ",1,true) or pc.frames>90
        if play then for _=1,36 do frame() end end
        for _,k in ipairs({1024,512,512}) do
            pc:keyboard(k)
            frame()
            pc:keyboard(0)
            frame()
        end
    end
    local level=menu and "start" or "e1m1"
    local warmup=step>0 and 3 or check and 1 or 5
    repeat
        frame()
        if pc.frames>160 or cpu.steps>900000000 then failure("Не загружена "..level) end
    until pc.serial:find("[D2 map maps/"..level..".bsp]",1,true)
    local screen,depth=pc.serial:match("%[D2 buffers (%d+) (%d+)%]")
    assert(screen and depth,"Нет адресов видеопамяти "..pc.serial)
    for i=1,warmup do frame() end
    local accelerated=pc.rasterScratch and pc.rasterScratch.project~=nil or false
    assert(accelerated==(not soft and (not mask or bit.band(mask,16)~=0)),"Неверный выбор видеокарты "..pc.serial)
    lab.record("Видео",soft and "Peka M1" or "D2 Graphics",mask and not soft and ("маска "..mask) or "")
    local first=pc.frames
    if profile then
        profile,times={},{}
        if not lab.game and jit.attach then
            for fid,f in ipairs(cpu.image.funcs) do
                if f.parts then
                    for _,fn in pairs(f.parts) do owners[fn]=fid end
                elseif f.fast then owners[f.fast]=fid end
            end
            jit.attach(trace,"trace")
        end
        local service,advance=pc.service,pc.stepRaster
        local function measure(op,t)
            local elapsed=lab.time()-t
            local item=ops[op] or {calls=0,time=0,peak=0}
            item.calls,item.time,item.peak=item.calls+1,item.time+elapsed,math.max(item.peak,elapsed)
            ops[op]=item
            rasterTime=rasterTime+elapsed
        end
        function pc:stepRaster()
            local cpu=self.rasterJob.cpu
            local op=cpu.owner.bytes[cpu.argument+8]
            local t=lab.time()
            advance(self)
            measure(op,t)
        end
        function pc:service(...)
            if self.cpu.value~=36 then return service(self,...) end
            local address=self.cpu.argument
            local op=address>=0 and address<=self.cpu.size-96 and self.cpu.owner.bytes[address+8] or 0
            local t=lab.time()
            local state,used=service(self,...)
            measure(op,t)
            rasterCalls=rasterCalls+1
            return state,used
        end
    end
    local start,base=lab.time(),cpu.steps
    local durations={}
    for i=1,count do
        local t=lab.time()
        if play then
            -- Повторяем один маршрут с поворотами, на котором переполнялся шаг ребра
            local phase=(i-1)%80
            pc:keyboard(phase<23 and 1 or phase<40 and 32 or phase<60 and 2 or 16)
            lab.pointer.push(pc,phase<40 and 16 or -12,i%16<8 and 5 or -5,i%6<3 and 1 or 0,0)
        end
        frame()
        durations[i]=(lab.time()-t)*1000
        if step>0 then
            local ticks,elapsed=pc.serial:match(".*%[D2 tick (%d+) (%d+)%]")
            assert(tonumber(ticks)==math.ceil(math.min(step,250)/100)
                and tonumber(elapsed)==math.min(step,250),"Неверное время симуляции "..pc.serial)
        end
        if compare then
            local sum=lab.sectors.adler
            print("D2_BUFFER",i,sum(cpu:read(tonumber(screen),64000)),sum(cpu:read(tonumber(depth),128000)),sum(pc.frame))
        end
    end
    if play then pc:keyboard(0) end
    local elapsed=0
    for _,ms in ipairs(durations) do elapsed=elapsed+ms/1000 end
    local steps=cpu.steps-base
    assert(pc.frames==first+count and #pc.frame==256000 and pc.inputMode==5)
    lab.write("quake-frame.bin",pc.frame)
    if compare then
        lab.write(soft and "quake-soft.bin" or "quake-raster.bin",
            cpu:read(tonumber(screen),64000)..cpu:read(tonumber(depth),128000))
    end
    if profile then
        if not lab.game and jit.attach then
            jit.attach(trace)
            lab.record("LuaJIT","новых трасс",traces,"сбросов",flushes)
            for id,n in pairs(generated) do if n>traces*.015 then print("D2_TRACE",id,n) end end
            for name,n in pairs(sources) do if n>traces*.03 then lab.record("Трассы",name,n) end end
        end
        lab.record("Растеризатор",string.format("%.1f запросов, %.2f мс/кадр",rasterCalls/count,rasterTime*1000/count))
        for op,item in pairs(ops) do
            lab.record("Операция "..op,string.format("%.2f мс/кадр, макс. часть %.2f мс",item.time*1000/count,item.peak*1000))
        end
        local funcs={}
        for id in pairs(profile) do funcs[#funcs+1]=id end
        table.sort(funcs,function(a,b) return times[a]>times[b] end)
        for i=1,math.min(14,#funcs) do
            local id=funcs[i]
            print("D2_HOT",id,profile[id]/steps*100,times[id]*1000/count)
        end
    end
    if check then
        local view=pc.frame
        lab.pointer.push(pc,80,-15,1,0)
        lab.pointer.push(pc,0,0,0,0)
        frame()
        assert(#pc.mouseQueue==0,"Задержка отпускания кнопки мыши")
        frame()
        assert(view~=pc.frame and pc.serial:find("[D2 turn ",1,true),"Не изменился угол обзора")
        local key=play and "key:m" or "key:escape"
        lab.readKeys(function(name) return name==key end,nil,pc)
        lab.readKeys(function() return false end,nil,pc)
        frame()
        assert(#pc.keyboardState[0]==0 and #pc.keyboardState[1]==0,"Задержка отпускания клавиши")
        frame()
        if not pc.serial:find("[D2 menu 1]",1,true) then failure("Не открылось меню по "..key) end
        if sound and not active then failure("В стереопотоке не было звука") end
        if sound and play and not menu and count>=16 and (step==0 or step==140) then
            assert(stereo,"Оба канала всё время совпадали на маршруте E1M1")
        end
        if stereo then lab.record("Стерео","различаются левый и правый каналы") end
        if step>0 then lab.record("Физика","за кадр "..step.." мс прошло "..math.min(250,step).." мс игры") end
    end
    table.sort(durations)
    lab.record("Кадр, мс",string.format("p50 %.2f   p95 %.2f   макс %.2f",
        durations[math.ceil(count*.5)],durations[math.ceil(count*.95)],durations[count]))
    lab.record("Quake "..level,"кадров",count,"средний FPS",string.format("%.2f",count/elapsed),
        "млн команд/кадр",string.format("%.2f",steps/count/1e6),"стереопар",pcm,
        "до замера, с",string.format("%.2f",start-before))
end
