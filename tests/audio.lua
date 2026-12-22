-- Синтетический сигнал идёт через звуковую карту ПК и настоящий микшер VoxelCore
local function report(label,values)
    table.sort(values)
    local n=#values
    assert(n>0)
    print("D2_OK",label,n,("блоков, мкс p50/p95/макс. %.1f/%.1f/%.1f"):format(
        values[math.ceil(n/2)]*1e6,values[math.ceil(n*.95)]*1e6,values[n]*1e6))
end

local function profile(fixture)
    local fm=require("peka:machine/fm")
    for _,voices in ipairs({1,8,16}) do
        local data=fixture(false,true,voices)
        local cpu={size=#data,read=function(_,a,n) return data:sub(a+1,a+n) end}
        local synth=assert(fm.new(cpu,0))
        local samples={}
        for i=1,72 do
            local t=time.precise_time()
            local chunk=synth:render(fm.rate/25)
            if i>8 then samples[#samples+1]=time.precise_time()-t end
            assert(#chunk==4*fm.rate/25 and #synth.voices==voices)
        end
        report("Синтез 40 мс FM, голосов "..voices,samples)
    end
end

local function main()
    app.config_packs({"base","peka"})
    app.set_setting("chunks.load-distance",3)
    app.new_world("D2Audio","217","base:flat_grass")
    local fixture=assert(loadstring(file.read("script:fm.lua")))()
    local card=assert(require("peka:speaker")())
    local function step(seconds)
        local at=time.precise_time()+seconds
        repeat app.tick() card:update() until time.precise_time()>=at
    end
    local lab=require("peka:platform")
    local function word(x)
        return string.char(x%256,math.floor(x/256)%256,0,0)
    end
    local function request(port,arg,score)
        local program={{types="ii",params=0,result="i",code={{"iconst",1,arg},{"sys",2,port,1},{"ret",2}}}}
        local image=lab.vm.prepare(lab.vm.encode(program,{ram=22066}))
        local machine=lab.computer.new(image,{sound=card})
        if score then machine.cpu:write(0,score) end
        if port==11 then
            local data={}
            for i=1,22050 do
                data[i]=string.char(128+math.floor(60*math.sin(2*math.pi*i*660/11025)))
            end
            machine.cpu:write(0,word(1)..word(11025)..word(#data)..word(16)..table.concat(data))
        end
        assert(machine:run(32)=="halt")
        return machine.cpu.value
    end
    step(0.1)
    assert(request(20,0)==27 and request(11,0)==0)
    local raw={}
    for i=1,1102 do
        local v=math.floor(3500*math.sin(2*math.pi*i*330/11025))
        raw[i]=string.char(v%256,math.floor(v/256)%256,0,0)
    end
    local chunk=word(11025)..word(12)..word(1102)..table.concat(raw)
    assert(request(35,0,chunk)==1102)
    assert(request(35,0,chunk)==1102)
    assert(request(35,0,chunk)<1102)
    assert(request(35,0,word(1)..chunk)==-2 and request(35,22055)==-2)
    step(0.16)
    assert(card.pcm and audio.is_playing(card.pcm.id))
    assert(request(35,0,chunk)>0)
    card:suspend()
    assert(not card.pcm and request(35,0,chunk)==1102 and not card.pcm)
    card:resume()
    assert(request(35,0,chunk)==1102 and request(35,-1)==0 and not card.pcm)
    local handle=request(12,bit.tobit(0x80260001))
    assert(handle>0)
    local voice=card.voices[handle].id
    card:setGain(0)
    assert(audio.get_volume(voice)==0)
    card:setGain(1)
    assert(math.abs(audio.get_volume(voice)-38/255)<0.001)
    for _,pos in ipairs({0,128,255}) do
        assert(request(16,handle+pos*65536)==0 and request(13,handle)==1)
        local x,y,z=audio.get_position(card.voices[handle].id)
        assert(x==(pos==0 and -1 or pos==255 and 1 or 0) and y==0 and x*x+z*z==1)
        step(0.28)
    end
    assert(request(14,handle)==0 and request(13,handle)==0)
    step(0.15)
    card:suspend()
    assert(request(18,64)==0 and request(21,0,fixture(false))==0)
    card:update()
    assert(not card.song.id and card.song.fm.generated==0 and request(19,3)==1)
    card:resume()
    local id=assert(card.song.id)
    card:setGain(0.5)
    assert(math.abs(audio.get_volume(id)-32/255)<0.001)
    card:setGain(1)
    assert(math.abs(audio.get_volume(id)-64/255)<0.001)
    assert(request(17,9)==-1 and request(19,3)==1)
    assert(card.song.fm.length==card.song.fm.rate)
    step(0.55)
    request(19,1)
    local at=audio.get_time(id)
    assert(request(19,3)==2 and audio.is_paused(id))
    step(0.14)
    card:suspend()
    card:resume()
    assert(audio.is_paused(id),"Сброшена пауза гостя при повторном открытии")
    assert(math.abs(audio.get_time(id)-at)<0.002)
    local archive=require("peka:machine/archive")
    local output=archive.writer()
    card:save(output)
    card:close()
    card=assert(require("peka:speaker")())
    local saved=archive.reader(output:finish())
    card:restore(card:readState(saved))
    saved:finish()
    id=card.song.id
    assert(audio.is_paused(id) and math.abs(card.song.offset/card.song.fm.rate-at)<0.002)
    assert(card.samples[1] and request(19,3)==2)
    local feed,delivery=card.song.feed,{}
    card.song.feed=function(data)
        local t=time.precise_time()
        feed(data)
        delivery[#delivery+1]=time.precise_time()-t
    end
    request(19,2)
    assert(request(18,32)==0 and math.abs(audio.get_volume(id)-32/255)<0.001)
    local limit=time.precise_time()+1.6
    local function played() return audio.get_time(id)+card.song.offset/card.song.fm.rate end
    repeat app.tick() card:update() until played()>1.15 or time.precise_time()>limit
    assert(request(19,3)==1 and played()>1.15 and card.song.fm.generated>card.song.fm.rate,"Нет повторения дорожки")
    assert(request(19,0)==0 and not audio.is_playing(id))
    assert(request(21,0,fixture(true))==0)
    assert(math.abs(card.song.fm.length/card.song.fm.rate-1.1)<0.001)
    step(1.4)
    assert(request(19,3)==0,"Дорожка без повтора не остановилась")
    card:close()
    report("Отправка стерео PCM в VoxelCore",delivery)
    profile(fixture)
    app.close_world(false)
    print("D2_OK","Панорама, громкость PCM и FM, пауза, очередь после сна, повтор и завершение дорожки")
end

local ok,failure=xpcall(main,debug.traceback)
if ok then print("D2_DONE") else print("D2_FAIL",failure) end
