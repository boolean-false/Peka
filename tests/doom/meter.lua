-- Один и тот же интервал измерения у готового буфера ПК и у обновлённого Canvas
return function(now,write,begin)
    local warmup=tonumber(os.getenv("D2_WARMUP")) or 65
    local samples=tonumber(os.getenv("D2_SAMPLES")) or 350
    assert(warmup>=1 and samples>=1)
    local times={}
    local profile=os.getenv("D2_PROFILE_AUDIO")=="yes" and {}
    local mixUs,mixPeak,mixCalls=0,0,0
    local start,prev,first,pc,firstMs
    local meter={}
    function meter.frame(machine)
        if #times==samples then return end
        local t=now()
        if machine.frames==1 then firstMs=(t-begin)*1000 end
        if machine.frames==warmup then
            start,prev,first=t,t,machine.cpu.steps
            if profile then
                -- Отдельный прогон. Считаем только обработчики хоста внутри окна замера
                local card=assert(machine.sound)
                local update=card.update
                card.update=function(device)
                    local before=now()
                    update(device)
                    local elapsed=(now()-before)*1000000
                    mixUs,mixPeak,mixCalls=mixUs+elapsed,math.max(mixPeak,elapsed),mixCalls+1
                end
                local request=card.request
                card.request=function(device,cpu,port,arg)
                    local t0=now()
                    local result=request(device,cpu,port,arg)
                    local us=(now()-t0)*1000000
                    local stat=profile[port] or {calls=0,total=0,max=0}
                    stat.calls,stat.total,stat.max=stat.calls+1,stat.total+us,math.max(stat.max,us)
                    profile[port]=stat
                    return result
                end
            end
        elseif machine.frames>warmup then
            assert(machine.frames==warmup+#times+1,"Пропущен кадр")
            times[#times+1]=(t-prev)*1000
            prev=t
            pc=machine
        end
    end
    function meter.done()
        return #times==samples
    end
    function meter.report()
        assert(meter.done(),"Неполная серия")
        local elapsed=prev-start
        assert(elapsed>0 and firstMs>0 and pc.bytesRead>0 and #pc.frame==256000)
        for i=1,samples,50 do
            print("D2_TIMES",table.concat(times,"\t",i,math.min(i+49,samples)))
        end
        local s=pc.sound
        if profile then
            s.request,s.update=nil,nil
            print("D2_FM_TIME",mixCalls,mixUs,mixPeak)
            print("D2_OK","Обновление карты, мкс на кадр",mixUs/samples,"доля времени, %",mixUs/(elapsed*10000),"макс. мкс",mixPeak)
            local us,calls=0,0
            for port=11,21 do
                local stat=profile[port]
                if stat then
                    print("D2_PROFILE_AUDIO",port,stat.calls,stat.total,stat.max)
                    us,calls=us+stat.total,calls+stat.calls
                end
            end
            print("D2_OK","Вызовов карты",calls,"мкс на кадр",us/samples,"доля времени, %",us/(elapsed*10000))
        end
        local song=s and s.song
        local position=song and audio.get_time(song.id) or 0
        print("D2_AUDIO",s and s.played or 0,s and s.bytes or 0,s and s.panChanges or 0,
              song and song.slot or -1,position,song and audio.is_playing(song.id) and 1 or 0)
        if s then print("D2_OK","Звуковых эффектов",s.played,"байт PCM",s.bytes,"смен панорамы",s.panChanges) end
        if song then print("D2_OK","Дорожка",song.slot,"позиция",position) end
        print("D2_MEASURE",warmup,samples,elapsed,pc.cpu.steps-first,pc.bytesRead,pc.ioCost,firstMs)
        table.sort(times)
        local median=(times[math.floor((samples+1)/2)]+times[math.ceil((samples+1)/2)])/2
        print("D2_OK","Peka",samples,"кадров",samples/elapsed,"FPS","мс p50",
              median,"p95",times[math.ceil(samples*0.95)],"первый кадр, мс",firstMs,"прочитано",pc.bytesRead)
        write("doom-frame.bin",pc.frame)
    end
    function meter.verifyEnd(serial)
        local ticks,realtime=serial:match("D2_END (%d+) (%d+)")
        assert(tonumber(ticks)==warmup+samples and pc.frames==warmup+samples,
               "Количество тиков не совпало с числом кадров\n"..serial)
        print("D2_OK","Конец демо, тиков",ticks,"прошло тиков по часам ПК",realtime)
    end
    return meter
end
