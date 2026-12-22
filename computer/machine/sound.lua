-- Номера сэмплов и голосов локальны для ПК. Номер источника хоста гостю не выдаём
local Sound={}
Sound.__index=Sound
local MAX_VOICES=32
local bounded=require("vm.verify").bounded

function Sound.new(output)
    return setmetatable({
        output=output,samples={},bank={},voices={},last=0,bytes=0,played=0,panChanges=0,
        volume=1,gain=1,master=100,external=1,tracks=0,suspended=false
    },Sound)
end

local function stopVoices(self)
    for handle,v in pairs(self.voices) do
        self.output.stop(v.id)
        self.voices[handle]=nil
    end
end

local function closePCM(self)
    if self.pcm then
        self.output.stop(self.pcm.id)
        self.pcm=nil
    end
end

function Sound:stopAll()
    self.capture=nil
    stopVoices(self)
    closePCM(self)
    if self.song then
        if self.song.id then self.output.stop(self.song.id) end
        self.song=nil
    end
end

-- Пауза игрока и закрытие экрана независимы
function Sound:suspend()
    if self.suspended then return end
    self.suspended=true
    self.capture=nil
    stopVoices(self)
    closePCM(self)
    local song=self.song
    if song and not song.paused then
        if song.fm or self.output.active(song.id) then self.output.pause(song.id)
        else self.song=nil end
    end
end

function Sound:reset()
    self:stopAll()
    self.samples,self.bank,self.bytes,self.volume={},{},0,1
end

function Sound:close()
    if not self.output then return end
    self:stopAll()
    if self.output.release then self.output.release() end
    self.samples,self.bank={},{}
    self.output=nil
end

local function music(fm,out,volume,pending)
    if not out.stream then return end
    local offset=fm.generated-#pending/4
    local extra=fm.rate/5-#pending/4
    local data=extra>0 and pending..fm:render(extra) or pending
    if #data==0 then return end
    local id,feed=out.stream(fm.rate,data,volume)
    if not id or id<=0 then return end
    return {id=id,slot=fm.slot,loop=fm.loop,paused=false,fm=fm,feed=feed,offset=offset,
            queue={data},bytes=#data}
end

-- Пока ПК не слышен, достаточно принять партитуру. Даже первый блок
-- синтезируем только после подключения выхода
local function startMusic(self,fm,volume,pending)
    if self.suspended then
        return {fm=fm,slot=fm.slot,loop=fm.loop,paused=false,pending=pending}
    end
    return music(fm,self.output,volume*self.gain,pending)
end

function Sound:resume()
    if not self.suspended then return end
    self.suspended=false
    local song=self.song
    if not song then return end
    if not song.id then
        self.song=music(song.fm,self.output,self.volume*self.gain,song.pending)
        if self.song and song.paused then
            self.song.paused=true
            self.output.pause(self.song.id)
        end
    elseif not song.paused then self.output.resume(song.id) end
end

local function position(song,out)
    return song.offset+math.floor(out.time(song.id)*song.fm.rate+0.5)
end

local function track(self,port,arg,cpu)
    local out=self.output
    if not out.track and not out.stream then return -1 end
    local song=self.song
    if port==21 then
        if not out.stream then return -1 end
        local fm=require("machine.fm").new(cpu,arg)
        if not fm then return -2 end
        local started=startMusic(self,fm,self.volume,"")
        if not started then return -1 end
        if song and song.id then out.stop(song.id) end
        self.song=started
        self.tracks=self.tracks+1
        return 0
    elseif port==17 then
        if not out.track then return -1 end
        if arg<0 or arg>131071 then return -2 end
        local slot,loop=arg%65536,arg>=65536
        -- При отсутствии ресурса прежняя дорожка продолжает играть
        local id=out.track(slot,self.volume*self.gain,loop)
        if not id or id<=0 then return -1 end
        if song and song.id then out.stop(song.id) end
        if self.suspended then out.pause(id) end
        self.song={id=id,slot=slot,loop=loop,paused=false}
        self.tracks=self.tracks+1
        return 0
    elseif port==18 then
        if arg<0 or arg>255 then return -2 end
        self.volume=arg/255
        if song and song.id then out.volume(song.id,self.volume*self.gain) end
        return 0
    end
    if arg<0 or arg>3 then return -2 end
    if not song then return 0 end
    if arg==0 then
        if song.id then out.stop(song.id) end
        self.song=nil
    elseif not self.suspended and not song.fm and not song.paused and not out.active(song.id) then
        self.song=nil
    elseif arg==1 and not song.paused then
        if not self.suspended then out.pause(song.id) end
        song.paused=true
    elseif arg==2 and song.paused then
        if not self.suspended then out.resume(song.id) end
        song.paused=false
    elseif arg==3 then
        return song.paused and 2 or 1
    end
    return 0
end

-- Глубина очереди задаётся в стереопарах. При задержке кадра догоняем только один блок
function Sound:update()
    local song=self.song
    if not song or not song.fm or song.paused or self.suspended then return end
    local fm=song.fm
    local played=position(song,self.output)
    if not fm.loop and fm.generated==fm.length then
        if played>=fm.length or not self.output.active(song.id) then
            self.output.stop(song.id)
            self.song=nil
        end
        return
    end
    local need=played+fm.rate/5-fm.generated
    if need>=fm.rate/25 then
        local data=fm:render(math.min(need,fm.rate/5))
        song.feed(data)
        -- Держим ссылки на ещё не прозвучавшие блоки. Склейка нужна только при сохранении
        local q=song.queue
        q[#q+1]=data
        song.bytes=song.bytes+#data
        while #q>1 and song.bytes-#q[1]>=(fm.generated-played)*4 do
            song.bytes=song.bytes-#table.remove(q,1)
        end
    end
end

local function word(s,i)
    local a,b,c,d=s:byte(i,i+3)
    return a+256*b+65536*c+16777216*d
end

-- Один поток стереопар на плату. Очередь принадлежит звуковому выходу
local function pcm(self,cpu,arg)
    local out=self.output
    if not (out.pcm and out.time) then return -1 end
    if arg==-1 then closePCM(self) return 0 end
    if arg==-2 then
        local p=self.pcm
        if not p or not out.active(p.id) then return 0 end
        return math.max(0,p.sent-math.floor(out.time(p.id)*p.rate))
    end
    if arg<0 or arg>cpu.size-12 then return -2 end
    local d=cpu:read(arg,12)
    local rate,src,n=word(d,1),word(d,5),word(d,9)
    if rate<4000 or rate>48000 or n<1 or n>4096 or n>rate/4 or src>cpu.size-4*n then return -2 end
    if self.suspended then return n end
    local p=self.pcm
    if p and (p.rate~=rate or not out.active(p.id)) then
        closePCM(self)
        p=nil
    end
    if p then
        local queued=math.max(0,p.sent-math.floor(out.time(p.id)*rate))
        n=math.min(n,math.floor(rate/4)-queued)
        if n<=0 then return 0 end
        p.feed(cpu:read(src,n*4))
        p.sent=p.sent+n
    else
        local id,feed=out.pcm(rate,cpu:read(src,n*4),self.gain,true)
        if not id or id<=0 then return -1 end
        self.pcm={id=id,rate=rate,feed=feed,sent=n}
    end
    return n
end

local function loadSample(self,cpu,arg)
    if arg==-1 then return 0 end
    if arg<0 or arg>cpu.size-16 then return -2 end
    local d=cpu:read(arg,16)
    local slot,rate,n,addr=word(d,1),word(d,5),word(d,9),word(d,13)
    if slot>255 or self.samples[slot] or rate<4000 or rate>48000 or n<1 or n>65536
        or addr>cpu.size-n or self.bytes+n>2097152 then return -2 end
    local data=cpu:read(addr,n)
    local sample=self.output.load(slot,rate,data)
    if not sample then return -1 end
    self.bank[slot]={rate=rate,data=data}
    self.samples[slot]=sample
    self.bytes=self.bytes+n
    return 0
end

-- Общая ручка колонок не меняет ни панораму, ни уровни, выставленные гостем
function Sound:setGain(gain)
    self.external=gain
    gain=gain*self.master/100
    if gain==self.gain then return end
    self.gain=gain
    local out=self.output
    if self.pcm then out.volume(self.pcm.id,gain) end
    if self.song and self.song.id then out.volume(self.song.id,self.volume*gain) end
    for key,v in pairs(self.voices) do
        if out.active(v.id) then out.volume(v.id,v.params%256/255*gain)
        else self.voices[key]=nil end
    end
end

local function params(arg,gain)
    return math.floor(arg/65536)%256/255*gain,2^((math.floor(arg/16777216)%256-128)/64)
end

-- Только активный ПК читает один блок за кадр. VoxelCore повторно отдаёт
-- начало того же блока, если вызвать fetch дважды за кадр
local function fail(c,code)
    c.error,c.token,c.buffer=code,nil,""
    return code
end

function Sound:inputFrame(active)
    self.listening=active
    local c=self.capture
    if not active then self.capture=nil; return end
    if not c or c.error then return end
    local input=self.output.input
    if not c.token then
        if input.clock()>=c.deadline then fail(c,-13) end
        return
    end
    local ok,s=pcall(input.fetch,c.token)
    if not ok or not s then fail(c,-5); return end
    -- Содержимое буфера до подтверждения не передаём программе
    if c.flush then c.flush=nil; return end
    local bytes=#s-#s%c.stride
    if bytes==0 then return end
    local data=c.buffer..s:sub(1,bytes)
    local extra=#data-32768
    if extra>0 then
        c.lost=math.min(2147483647,c.lost+extra/c.stride)
        data=data:sub(extra+1)
    end
    c.buffer=data
end

local function capture(self,cpu,arg)
    local input=self.output.input
    if not input then return -1 end
    local c=self.capture
    if c and c.owner~=cpu then return -16 end
    if arg==-3 then self.capture=nil; return 0 end
    if not self.listening or self.suspended then return -13 end
    if arg==-1 and not c then
        c={owner=cpu,deadline=input.clock()+30,rate=0,channels=0,buffer="",lost=0,flush=true}
        self.capture=c
        local ok=pcall(input.request,function(token)
            if self.capture~=c or c.error then return end
            if not token or input.clock()>=c.deadline then fail(c,-13); return end
            local ready,info=pcall(input.info)
            if not ready or not info or info.bits_per_sample~=16 or
                (info.channels~=1 and info.channels~=2) or not bounded(info.sample_rate,1,192000) then
                fail(c,-5); return
            end
            c.token,c.rate,c.channels,c.stride=token,info.sample_rate,info.channels,2*info.channels
        end)
        if not ok then return fail(c,-5) end
    end
    if not c then return -13 end
    if c.error then return c.error end
    if arg==-1 or arg==-2 then return c.rate end
    if arg==-4 then return c.channels end
    if arg==-5 then return c.lost end
    if not bounded(arg,0,cpu.size-8) then return -2 end
    if not c.token then return 0 end
    local desc=cpu:read(arg,8)
    local p,n=word(desc,1),word(desc,5)
    if n<1 or n*c.stride>32768 or p>cpu.size-n*c.stride then return -2 end
    local bytes=math.min(n*c.stride,#c.buffer)
    if bytes==0 then return 0 end
    cpu:write(p,c.buffer:sub(1,bytes))
    c.buffer=c.buffer:sub(bytes+1)
    return bytes/c.stride
end

function Sound:request(cpu,port,arg)
    local out=self.output
    if not out then return -1 end
    if port==40 then return capture(self,cpu,arg) end
    if port==35 then return pcm(self,cpu,arg) end
    if port==20 then
        if arg==-1 then return self.master end
        if arg>=256 and arg<=356 then
            self.master=arg-256
            self:setGain(self.external)
            return 0
        end
        if arg~=0 then return -2 end
        return (out.load and 1 or 0)+(out.pan and 2 or 0)+(out.track and 4 or 0)+(out.stream and 8 or 0)
            +(out.pcm and out.time and 16 or 0)+(out.input and 32 or 0)
    end
    if port==21 or port>=17 and port<=19 then return track(self,port,arg,cpu) end
    if not out.load then return -1 end
    if port==11 then return loadSample(self,cpu,arg) end
    local key=arg%65536
    if port==12 then
        if not self.samples[key] then return -2 end
        if self.suspended then return -1 end
        local count=0
        for handle,v in pairs(self.voices) do
            if out.active(v.id) then count=count+1 else self.voices[handle]=nil end
        end
        if count>=MAX_VOICES then return -1 end
        local id=out.play(self.samples[key],params(arg,self.gain))
        if not id or id<=0 then return -1 end
        repeat self.last=self.last%65535+1 until not self.voices[self.last]
        self.voices[self.last]={id=id,pan=128,params=math.floor(arg/65536)}
        self.played=self.played+1
        self.lastSlot=key
        return self.last
    end
    if port==16 then
        if not out.pan then return -1 end
        if arg<0 or arg>16777215 then return -2 end
    end
    local voice=self.voices[key]
    if not voice then return 0 end
    local id=voice.id
    if port==14 then
        out.stop(id)
        self.voices[key]=nil
    elseif not out.active(id) then
        self.voices[key]=nil
    elseif port==13 then return 1
    elseif port==16 then
        local pan=math.floor(arg/65536)
        if voice.pan~=pan then
            out.pan(id,pan)
            voice.pan=pan
            self.panChanges=self.panChanges+1
        end
    elseif port==15 and voice.params~=math.floor(arg/65536) then
        out.update(id,params(arg,self.gain))
        voice.params=math.floor(arg/65536)
    end
    return 0
end

function Sound:save(w)
    w:d(self.volume)
    -- В старшем слове хранится ослабление в процентах. Ноль даёт полную громкость
    w:u(self.last+(100-self.master)*65536)
    for slot=0,255 do
        local sample=self.bank[slot]
        if sample then
            w:u(slot)
            w:u(sample.rate)
            w:str(sample.data)
        end
    end
    w:u(256)
    local song=self.song
    w:bool(song)
    if song then
        w:bool(song.paused)
        w:bool(song.fm)
        if song.fm then
            song.fm:save(w)
            if not song.id then w:str(song.pending) return end
            local left=math.max(0,(song.fm.generated-position(song,self.output))*4)
            local n=math.min(left,song.bytes,4*song.fm.rate/5)
            w:str(n>0 and table.concat(song.queue):sub(-n) or "")
        else w:u(song.slot) w:bool(song.loop) end
    end
end

function Sound:readState(r)
    local state={volume=r:number(0,1),last=r:u(101*65536-1),bank={},bytes=0}
    state.master=100-math.floor(state.last/65536)
    state.last=state.last%65536
    for i=0,256 do
        local slot=r:u(256)
        if slot==256 then break end
        local rate,data=r:u(48000),r:str(65536)
        state.bytes=state.bytes+#data
        assert(not state.bank[slot] and rate>=4000 and #data>0 and state.bytes<=2097152,"Неверный банк PCM")
        state.bank[slot]={rate=rate,data=data}
    end
    if r:bool() then
        state.paused=r:bool()
        if r:bool() then
            state.fm=require("machine.fm").restore(r)
            state.pending=r:str(4*state.fm.rate/5)
            assert(#state.pending%4==0 and (state.fm.loop or #state.pending<=state.fm.pos*4),"Неверная очередь FM")
        else state.slot,state.loop=r:u(65535),r:bool() end
    end
    return state
end

-- Короткие эффекты прекращаются, как при обычной паузе. Источники хоста создаются заново
function Sound:restore(state)
    self.master=state.master
    self:setGain(self.external)
    local out=self.output
    local samples={}
    for slot,sample in pairs(state.bank) do
        samples[slot]=assert(out.load(slot,sample.rate,sample.data),"Не удалось загрузить PCM")
    end
    local fm=state.fm
    local song
    if fm then
        song=startMusic(self,fm,state.volume,state.pending)
    elseif state.slot and out.track then
        local id=out.track(state.slot,state.volume*self.gain,state.loop)
        if id and id>0 then song={id=id,slot=state.slot,loop=state.loop} end
    end
    if song then
        song.paused=state.paused
        if song.id and (song.paused or self.suspended) then out.pause(song.id) end
    end
    self.samples,self.bank,self.bytes=samples,state.bank,state.bytes
    self.last,self.volume,self.song=state.last,state.volume,song
end

return Sound
