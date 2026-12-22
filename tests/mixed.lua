return function(lab)
    local VM=lab.vm
    local Scheduler=lab.scheduler
    local scene=lab.load("scene")
    local binary=VM.encode(lab.load("rays")(lab.load("asm")))
    local frame=VM.prepare(binary):spawn(scene.size,{0})
    local memory=scene.memory(lab.memory.allocate)
    frame:write(0,lab.memory.read(memory,0,scene.size))
    local loop=VM.prepare({{types="i",params=0,result="i",code={
        {"addi",1,1,1},{"jmp",1}
    }}}):spawn(1)
    local bad=VM.prepare({{types="ii",params=0,result="i",code={
        {"iconst",1,78},{"store8",1,2,0},{"store32",1,2,2},{"ret",1}
    }}}):spawn(4)
    local scheduler=Scheduler.new(lab.time,8192)
    local busy=scheduler:submit(loop,1200000)
    local broken=scheduler:submit(bad,350000)
    local step=scheduler:submit(frame,1500000)
    assert(not pcall(scheduler.submit,scheduler,frame,10))
    assert(scheduler:pump(lab.time()-1)==0)
    assert(frame.steps==0 and bad.steps==0 and loop.steps==0)
    local total,ticks,longest=0,0,0
    repeat
        local t=lab.time()
        local count=scheduler:pump(t+0.001)
        longest=math.max(longest,(lab.time()-t)*1e3)
        total,ticks=total+count,ticks+1
        assert(ticks<1000)
    until busy.ready and broken.ready and step.ready
    assert(total==loop.steps+bad.steps+frame.steps and scheduler:pump(lab.time()+1)==0)
    assert(loop.steps==1200000 and busy.status=="budget" and loop.stack[1].r[1]==600000)
    assert(broken.status=="fault" and broken.value=="memory" and broken.remaining==349997)
    assert(bad:read(0,4)=="N\0\0\0" and not pcall(scheduler.submit,scheduler,bad,1))
    assert(step.status=="out" and step.value==0 and step.remaining==1500000-frame.steps)
    scene.direct(memory.bytes,0)
    assert(frame:read(0,scene.size)==lab.memory.read(memory,0,scene.size))
    local nextFrame=scheduler:submit(frame,1500000)
    scheduler:pump(lab.time()+1)
    assert(nextFrame.ready and nextFrame.value==1)
    scene.direct(memory.bytes,1)
    assert(frame:read(0,scene.size)==lab.memory.read(memory,0,scene.size))
    lab.record("Смешанная нагрузка",total,"команд, интервалов",ticks,"максимум мс",longest)

    -- За один вызов часов разрешаем ровно один квант и проверяем порядок очереди.
    local clock=0
    local rr=Scheduler.new(function() clock=clock+1 return clock end,64)
    local list={}
    for i=1,16 do
        list[i]=loop.image:spawn(16)
        list[i]:write(0,string.char(i))
        rr:submit(list[i],6400)
    end
    for i=1,1600 do
        local amount,num=rr:pump(clock+2)
        assert(amount==64 and num==1)
        local id=(i-1)%16+1
        assert(list[id].steps==64*math.ceil(i/16) and list[id]:read(0,1)==string.char(id))
    end
    assert(not rr.head and not rr.tail)
    lab.record("Очередь","16 ПК","1600 проверок порядка и изоляции")
end
