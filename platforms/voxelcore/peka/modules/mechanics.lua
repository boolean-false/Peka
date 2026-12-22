-- Источники звука корпуса принадлежат миру. Звуковая карта гостя от них не зависит
local M={}
local interior=require("peka:interior")
local settings=require("peka:preferences")
local running={}
local nearest={}
local nextTick=0
local volume=math.min(100,math.max(0,require("peka:config").mechanicsVolume))/100
local level=.46*volume
local function play(p,name,pitch,gain)
    if not audio or not vc.is_client() or volume==0 then return end
    return audio.play_sound("peka/"..name,p.x+.5,p.y+.5,p.z+.5,
        level*(gain or 1),pitch or 1,"regular",name=="fan")
end
M.play=play

local function silence(pc)
    if pc.fan then
        audio.stop(pc.fan)
        pc.fan,pc.fanLevel=nil,nil
    end
    if pc.lamps then interior.dark(pc) end
end

function M.start(pc)
    if not hud or not vc.is_client() then return end
    running[pc]=true
    pc.mechanicalStart=time.precise_time()
    pc.noise=pc.box.inv%65536
    pc.traffic=0
    if not pc.waking then
        pc.startSound=play(pc.box,pc.box.t40 and "switch" or "power_on")
        pc.post=pc.bios and pc.frames
    end
    nextTick=0
end

function M.stop(pc,quiet)
    if not running[pc] then return end
    silence(pc)
    if pc.startSound and audio.is_playing(pc.startSound) then audio.stop(pc.startSound) end
    if not quiet and pc.audible then play(pc.box,pc.box.t40 and "shutdown" or "power_off") end
    running[pc]=nil
    for i,other in ipairs(nearest) do
        if pc==other then table.remove(nearest,i) break end
    end
end

function M.reset()
    for pc in pairs(running) do M.stop(pc,true) end
    running,nearest={},{}
    nextTick=0
end

-- Открытый монитор сохраняет стереопанораму. В фоне играет одна пара ближайших
-- включённых колонок, даже когда к одному ПК подключено несколько пар
function M.route(pc,x,y,z)
    if not pc.sound then return end
    local speakers=pc.speakers
    if pc.queued and speakers and not x and hud then x,y,z=player.get_pos(hud.get_player()) end
    local gain=0
    if speakers then
        for _,p in ipairs(speakers) do
            if not p.muted then
                if not pc.queued then gain=1 break end
                if x then
                    local d=math.sqrt((p.x+.5-x)^2+(p.y+.5-y)^2+(p.z+.5-z)^2)
                    gain=math.max(gain,math.min(1,(12-d)/10))
                end
            end
        end
    elseif not pc.queued then gain=1 end
    gain=gain*settings.volume/100
    pc.sound:setGain(gain)
    if pc.queued then
        if gain>0 then pc.sound:resume() else pc.sound:suspend() end
    end
end

function M.volume()
    for pc in pairs(running) do M.route(pc) end
end

-- Короткую серию секторов слышно как одно перемещение головки.
-- У каждого ПК своя последовательность, без обращения к ГСЧ игры
local function variation(pc)
    pc.noise=(pc.noise*25173+13849)%65536
    return pc.noise/65536
end

local function motor(pc,d,now,gain)
    if not d or not d.travel then return end
    local travel=d.travel
    d.travel=nil
    if not pc.audible or now<(d.quietUntil or 0) then return end
    if d.kind==6 then
        local full=not d.quietUntil or now>d.quietUntil+1 or travel>=36
        play(pc.box,full and "floppy" or "step",.96+variation(pc)*.075,gain)
        d.quietUntil=now+.65+variation(pc)*.13
    elseif travel>0 or not d.quietUntil or now>d.quietUntil+.75 then
        local sound
        if travel>=128 then
            pc.returning=not pc.returning
            sound=pc.returning and "seek_long" or "seek_back"
        else
            pc.shortSeek=not pc.shortSeek
            sound=pc.shortSeek and "seek_short" or "seek"
        end
        play(pc.box,sound,.93+variation(pc)*.13,gain)
        d.quietUntil=now+.115+variation(pc)*.13
    end
end

local function update(pc,now,gain)
    local fdd,hdd=pc.bus.drive,pc.bus.hdd
    local bytes=pc.nic and pc.nic.tx+pc.nic.rx or 0
    if pc.audible then
        local mask=(hdd and hdd.travel and 1 or 0)+(fdd and fdd.travel and 2 or 0)
                   +(bytes~=pc.traffic and 4 or 0)
        if mask~=0 or pc.lamps then interior.activity(pc,mask,now) end
        if volume>0 and audio then
            local t=math.max(0,now-pc.mechanicalStart)
            local target=gain*(pc.box.t40 and .107 or .154)*math.min(1,.08+t/.8)
            if not pc.fan or not audio.is_playing(pc.fan) then
                local pitch=(pc.box.t40 and .86 or .95)+variation(pc)*.055
                pc.fan=play(pc.box,"fan",pitch,target)
                pc.fanLevel=target
            elseif pc.fanLevel~=target then
                audio.set_volume(pc.fan,level*target)
                pc.fanLevel=target
            end
        end
    else silence(pc) end
    pc.traffic=bytes
    -- Сигнал только после первого кадра прошивки. При выходе из сна POST отсутствует
    if pc.post and pc.frames>pc.post then
        if pc.audible then play(pc.box,"post",1,gain) end
        pc.post=nil
    end
    motor(pc,fdd,now,gain)
    motor(pc,hdd,now,gain)
end

-- До четырёх слышимых корпусов. Под крышкой вращаются только установленные детали
function M.tick()
    if not next(running) or not hud then return end
    local now=time.precise_time()
    for _,pc in ipairs(nearest) do
        local t=now-pc.mechanicalStart
        interior.spin(pc.box.key,t-.33*(1-math.exp(-t/.33)))
    end
    if now<nextTick then return end
    nextTick=now+.15
    local x,y,z=player.get_pos(hud.get_player())
    if not x then return end
    for i=#nearest,1,-1 do nearest[i]=nil end
    for pc in pairs(running) do
        local p=pc.box
        if pc.queued and pc.speakers then M.route(pc,x,y,z) end
        pc.audible=false
        local d=(p.x+.5-x)^2+(p.y+.5-y)^2+(p.z+.5-z)^2
        if d<12^2 then
            pc.distance=d
            local i=1
            while nearest[i] and nearest[i].distance<=d do i=i+1 end
            if i<=4 then
                table.insert(nearest,i,pc)
                nearest[5]=nil
            end
        end
    end
    for _,pc in ipairs(nearest) do pc.audible=true end
    local gain=1/math.sqrt(math.max(1,#nearest))
    for pc in pairs(running) do update(pc,now,gain) end
end

return M
