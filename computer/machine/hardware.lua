-- Имена моделей принадлежат профилю ПК. Числовые индексы предметов остаются в адаптере
-- Общий предел для всех фоновых ПК за один тик мира
local H={backgroundSeconds=0.001,backgroundLimit=262144,activeSeconds=0.009}
local MiB=1024*1024

H.slots={
    {"board","Плата"}, {"cpu","Процессор"}, {"ram","Память A"}, {"ram","Память B"},
    {"video","Видео"}, {"audio","Звук"}, {"hdd","Диск"}, {"fdd","Дисковод"}, {"disk","Носитель"}
}
H.parts={
    d2_m1={"board","M1"},
    d2_cpu50={"cpu","D2-50",50}, d2_cpu100={"cpu","D2-100",100}, d2_cpu200={"cpu","D2-200",200},
    d2_ram8={"ram","8 МиБ",8}, d2_ram16={"ram","16 МиБ",16}, d2_ram32={"ram","32 МиБ",32},
    d2_video={"video","D2 Graphics",2,true},
    d2_pcm={"audio","D2 PCM"}, d2_fm={"audio","D2 Sound FM"},
    d2_hd32={"hdd","HD 32 МиБ",65536}, d2_hdd={"hdd","HD 128 МиБ",262144},
    d2_fdd={"fdd","D2 FDD+"},
    d2_disk={"disk","1 440 КиБ",2880},
    d2_data={"disk","Диск 16 МиБ",32768},
    d2_data32={"disk","Диск 32 МиБ",65536}
}
H.factory={"d2_m1","d2_cpu100","d2_ram16",false,"d2_video","d2_fm","d2_hdd","d2_fdd",false}

function H.fits(index,part)
    return H.slots[index] and H.parts[part] and H.slots[index][1]==H.parts[part][1] or false
end

-- Дисковые отсеки крепятся к корпусу независимо от платы
function H.change(parts,index,part)
    if not H.slots[index] or (part and not H.fits(index,part)) then return nil,"Деталь не подходит" end
    if index==1 and not part then
        for i=2,6 do
            if parts[i] then return nil,"Сначала снимите детали с платы" end
        end
    end
    if part and index>=2 and index<=6 and not parts[1] then return nil,"Сначала установите плату M1" end
    if index==8 and parts[9] then return nil,"Сначала извлеките дискету" end
    if index==9 and part and not parts[8] then return nil,"Сначала установите дисковод" end
    return true
end

function H.memory(parts,banks)
    local total=0
    for i=3,4 do
        if H.fits(i,parts[i]) and (not banks or bit.band(banks,i-2)~=0) then
            total=total+H.parts[parts[i]][3]
        end
    end
    return total*MiB
end

-- После сна учитываем только банки и видеовыходы, включённые до сохранения
function H.configure(parts,required,banks,outputs)
    for i,slot in ipairs(H.slots) do
        if parts[i] and not H.fits(i,parts[i]) then return nil,"Проверьте слот "..slot[2] end
    end
    if not parts[1] then return nil,"Установите материнскую плату" end
    if not parts[2] then return nil,"Установите процессор" end
    local fitted=(parts[3] and 1 or 0)+(parts[4] and 2 or 0)
    if banks and bit.band(fitted,banks)~=banks then return nil,"Изменились банки ОЗУ" end
    local ram=H.memory(parts,banks)
    if ram==0 then return nil,"Установите ОЗУ" end
    local video=H.parts[parts[5]]
    if outputs==2 and not video then return nil,"Нет дискретной видеокарты" end
    if outputs and outputs<2 then video=nil end
    if parts[9] and not parts[8] then return nil,"Для дискеты нужен дисковод" end
    if ram<(required or 0) then return nil,"Для запуска нужно "..math.ceil(required/MiB).." МиБ ОЗУ" end
    local models={[0]=H.parts[parts[1]][2],H.parts[parts[2]][2],"RAM",video and video[2] or "M1 Video",
                  parts[6] and H.parts[parts[6]][2],parts[7] and "HD"..H.parts[parts[7]][3]/2048,
                  parts[8] and H.parts[parts[8]][2],"RTC","Keyboard","COM","ROM","Mouse","M1 LAN","Shared USB"}
    if outputs==0 then models[3]=nil end
    return {models=models,ram=ram,banks=banks or fitted,speed=H.parts[parts[2]][3],audio=parts[6] or false,
        outputs=outputs or (video and video[3] or 1),raster=video and video[4] or false,
        lan=true,hdd=parts[7] and H.parts[parts[7]][3],fdd=parts[8] and true or false,
        disk=parts[9] and H.parts[parts[9]][3]}
end

-- Событие приходит и при замене одной детали на другую той же модели
function H.replace(pc,index,part,device)
    local hw=pc.hardware
    if index==2 then
        pc:stall("cpu")
    elseif index==3 or index==4 then
        if bit.band(hw.banks,index-2)~=0 then pc:stall("ram") end
    elseif index==5 then
        if hw.outputs==2 then pc:disconnectVideo() end
    elseif pc.stalled then
        return
    elseif index==6 then
        if pc.sound then pc.sound:close() end
        pc.sound=device
        pc.bus:setSound(device,pc.cpu)
        hw.audio,hw.models[4]=part or false,part and H.parts[part][2]
    elseif index==7 then
        pc.bus:setHdd(device)
        hw.hdd=device and device.sectors
        hw.models[5]=hw.hdd and "HD"..hw.hdd/2048
    elseif index==8 then
        pc.bus:setDrive(part)
        hw.fdd,hw.disk=not not part,nil
        hw.models[6]=part and H.parts[part][2]
    elseif index==9 then
        pc.bus:replace(device)
        hw.disk=device and device.sectors
    end
end

-- Скорость D2-100 задаётся профилем при 60 обновлениях в секунду
-- После сна или задержки хоста не догоняем больше двух интервалов
function H.budget(speed,base)
    local perTick=base*speed/100
    local rate=perTick*60
    local last,credit
    return function(now,spent)
        if not last then last,credit=now,perTick end
        credit=math.min(perTick*2,credit-(spent or 0)+math.max(0,now-last)*rate)
        last=now
        return math.max(0,math.floor(credit+0.5))
    end
end

return H
