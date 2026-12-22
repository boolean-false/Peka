-- Считаем только вызовы очереди с настоящей заставкой. Отрисовки Canvas в фоне нет
return function(lab)
    local image=lab.vm.prepare(lab.game and lab.firmware() or lab.read("boot.d2"),"auto")
    local h,clock,samples=lab.hardware,lab.time,600
    local function bench(n,kind)
        local pool=lab.pool.new(image)
        local pcs,steps,times={},{},{}
        for i=1,16 do
            local id=tostring(i)
            pcs[i]=assert(pool:acquire(id))
            pcs[i].hardware=assert(h.configure(h.factory))
            if i<=n then
                pool:setBackground(id,true)
                if kind=="Ожидание" then
                    pcs[i]:startClock(clock)
                    pcs[i].wakeAt=60
                elseif kind=="Ближний экран" then pcs[i].nearScreen=true end
            end
        end
        local function tick()
            return pool:tick(clock,h.backgroundSeconds,h.backgroundLimit)
        end
        collectgarbage("collect")
        for i=1,120 do tick() end
        for i,pc in ipairs(pcs) do steps[i]=pc.cpu.steps end
        local first=pcs[1].frames
        local total,late,highest=0,0,0
        for i=1,samples do
            local start=clock()
            local work=tick()
            local elapsed=clock()-start
            assert(work<=h.backgroundLimit)
            if elapsed>h.backgroundSeconds then late=late+1 end
            total,highest=total+work,math.max(highest,work)
            times[i]=elapsed*1e6
        end
        assert(pool.count==16 and #pool.background==n)
        for i,pc in ipairs(pcs) do
            if i<=n and kind~="Ожидание" then assert(pc.cpu.steps>steps[i],"ПК не получил ни одного кванта")
            else assert(pc.cpu.steps==0,"Спящий ПК выполнял код") end
        end
        pool:clear()
        table.sort(times)
        local median=(times[samples/2]+times[samples/2+1])/2
        lab.record(kind or "Активных ПК",n,string.format("мкс p50 %.2f   p95 %.2f   выше 1 мс %d/%d   работа за тик %.0f   макс. %d   кадров первого %d",
            median,times[math.ceil(samples*0.95)],late,samples,total/samples,highest,pcs[1].frames-first))
    end
    local order=lab.round%2==1 and {0,1,4,8,16} or {16,8,4,1,0}
    for _,n in ipairs(order) do bench(n) end
    bench(16,"Ожидание")
    bench(1,"Ближний экран")
end
