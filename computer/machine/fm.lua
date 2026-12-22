-- Двухоператорный FM. Время определяется числом стереопар на выходе
local FM={rate=22400}
FM.__index=FM
local rate=FM.rate
local floor,sqrt,band=math.floor,math.sqrt,bit.band
local waves={{},{},{},{}}
for i=0,4095 do
    local x=math.sin(i*math.pi/2048)
    waves[1][i]=x
    waves[2][i]=math.max(x,0)
    waves[3][i]=math.abs(x)
    waves[4][i]=band(i,1024)==0 and math.abs(x) or 0
end

local function u16(s,i)
    local a,b=s:byte(i,i+1)
    return a+b*256
end

local function word(s,i)
    return u16(s,i)+65536*u16(s,i+2)
end

local function channel()
    return {gain=100/127,expression=1,pan=64,bend=0,mod=0}
end

local function reset(self)
    self.pos,self.index=0,1
    self.dcL,self.dcR=0,0
    self.voices={}
    for i=0,15 do self.channels[i]=channel() end
end

local function score(flags,hz,ticks,bank,data)
    if flags>=131072 or hz<1 or hz>1000 or ticks<1 or ticks>hz*3600 or
        #bank==0 or #data==0 or #bank%36~=0 or #data%8~=0 then return end
    local n=#bank/36
    local last,burst=-1,0
    for i=1,#data,8 do
        local t=word(data,i)
        local op,a,b,p=data:byte(i+4,i+7)
        op=band(op,240)
        burst=t==last and burst+1 or 1
        if t<last or t>ticks or burst>128 or a>127 or b>127 or
            (op~=128 and op~=144 and op~=176 and op~=224) or (op==144 and p>=n) then return end
        last=t
    end
    local self=setmetatable({bank=bank,data=data,hz=hz,ticks=ticks,
        slot=flags%65536,loop=flags>=65536,length=floor(ticks*rate/hz),
        channels={},left={},right={},pcm={},dcL=0,dcR=0,generated=0},FM)
    if self.loop and self.length<rate/20 then return end
    reset(self)
    return self
end

function FM.new(cpu,addr)
    if addr<0 or addr>cpu.size-28 then return end
    local d=cpu:read(addr,28)
    local flags,hz,ticks=word(d,1),word(d,5),word(d,9)
    local bank,n,events,count=word(d,13),word(d,17),word(d,21),word(d,25)
    if n<1 or n>256 or bank>cpu.size-n*36
        or count<1 or count>32768 or events>cpu.size-count*8 then return end
    return score(flags,hz,ticks,cpu:read(bank,n*36),cpu:read(events,count*8))
end

local multiple={[0]=0.5,1,2,3,4,5,6,7,8,9,10,10,12,12,15,15}
local scale={[0]=0,3,1.5,6}
local function operator(bank,i,note,step)
    local f,ad,sr,w,k,l=bank:byte(i,i+5)
    local oct=math.max(0,note/12-2)
    local key=oct*(band(f,16)>0 and 0.5 or 0.125)
    local db=band(l,63)*0.75+scale[floor(k/64)]*math.max(0,oct-1)
    local function fall(speed)
        return speed==0 and 1 or 2^(-16*2^(speed-1+key)/(39*rate))
    end
    local a,s=floor(ad/16),floor(sr/16)
    return {step=step*multiple[band(f,15)],wave=waves[band(w,3)+1],
        phase=0,level=2^(-db/6),env=0,rising=true,hold=band(f,32)>0,
        vibrato=band(f,64)>0,tremolo=band(f,128)>0,
        attack=a==15 and 0 or a==0 and 1 or math.exp(-6*2^(a-1+key)/(2.83*rate)),
        decay=fall(ad%16),sustain=2^(-0.5*(s==15 and 31 or s)),
        release=math.min(0.99984,fall(sr%16))}
end

local function start(self,ch,key,velocity,patch,only)
    local bank,base=self.bank,patch*36+1
    local flags,_,fine,fixed=bank:byte(base,base+3)
    local layers=band(flags,4)>0 and 2 or 1
    if only then assert(only>=1 and only<=layers,"Нет слоя инструмента") end
    for layer=only or 1,only or layers do
        local i=base+4+(layer-1)*16
        local offset=u16(bank,i+14)
        if offset>=32768 then offset=offset-65536 end
        local note=band(flags,1)>0 and fixed or key+offset
        if layer==2 then note=note+(fine-128)/64 end
        note=math.max(0,math.min(note,127))
        local step=4096*880*2^((note-69)/12)/rate
        local fb=bank:byte(i+6)
        local depth=band(floor(fb/2),7)
        local voices=self.voices
        if #voices==32 then
            local old=1
            for j=1,32 do if voices[j].released then old=j break end end
            table.remove(voices,old)
        end
        voices[#voices+1]={m=operator(bank,i,note,step),c=operator(bank,i+7,note,step),
            ch=ch,key=key,patch=patch,layer=layer,add=fb%2==1,feedback=depth==0 and 0 or 16*2^depth,
            velocity=velocity/127/sqrt(layers),prev=0,older=0,l=0,r=0}
    end
end

local function event(self,status,a,b,p)
    local ch,op=status%16,band(status,240)
    local c=self.channels[ch]
    if op==224 then c.bend=(a+128*b-8192)/49152 return end
    if op==176 then
        if a==1 then c.mod=b return
        elseif a==7 then c.gain=b/127 return
        elseif a==10 then c.pan=b return
        elseif a==11 then c.expression=b/127 return
        elseif a==64 then c.pedal=b>=64
        elseif a==121 then c=channel() self.channels[ch]=c
        elseif a==126 or a==127 then c.mono=a==126 end
    end
    for i=#self.voices,1,-1 do
        local v=self.voices[i]
        if v.ch==ch then
            if op==176 and a==120 then table.remove(self.voices,i)
            elseif op==144 and b>0 and (v.key==a or c.mono) then v.released=true
            elseif (op~=176 and v.key==a) or (op==176 and a==123) then
                if c.pedal then v.held=true else v.released=true end
            elseif v.held and not c.pedal then v.released=true end
        end
    end
    if op==144 and b>0 then start(self,ch,a,b,p) end
end

-- Огибающие интерполируются на коротких интервалах, фазы сохраняются между блоками
local function envelope(o,release,n)
    local e=o.env
    if release then e=e*o.release^n
    elseif o.rising then
        e=1-(1-e)*o.attack^n
        if e>=0.998 then o.rising=false end
    elseif e>o.sustain then e=math.max(o.sustain,e*o.decay^n)
    elseif not o.hold then e=e*o.release^n end
    o.env=e
    return e
end

local function mix(self,v,c,first,n,slow,trem)
    local m,k=v.m,v.c
    local speed=2^(c.bend+c.mod*slow/3072)
    local dm=m.step*speed*(m.vibrato and 1+slow*0.004 or 1)
    local dk=k.step*speed*(k.vibrato and 1+slow*0.004 or 1)
    local gm=m.level*(m.tremolo and trem or 1)
    local gk=k.level*(k.tremolo and trem or 1)
    local gain=v.velocity*c.gain*c.expression
    local left,right=gain*sqrt(1-c.pan/127),gain*sqrt(c.pan/127)
    local l,r=v.l,v.r
    local mp,kp,prev,older=m.phase,k.phase,v.prev,v.older
    local wm,wk,L,R=m.wave,k.wave,self.left,self.right
    local feedback,depth,add=v.feedback,v.add and 0 or 16384,v.add and 1 or 0
    local stop=first+n
    while first<stop do
        local size=math.min(48,stop-first)
        local a,b=m.env*gm,k.env*gk
        local da=(envelope(m,v.released,size)*gm-a)/size
        local db=(envelope(k,v.released,size)*gk-b)/size
        for i=first,first+size-1 do
            a,b=a+da,b+db
            mp,kp=mp+dm,kp+dk
            local x=wm[band(floor(mp+(prev+older)*feedback),4095)]*a
            older,prev=prev,x
            local y=wk[band(floor(kp+x*depth),4095)]*b+x*add
            l,r=l+(left-l)*0.06,r+(right-r)*0.06
            L[i],R[i]=L[i]+y*l,R[i]+y*r
        end
        first=first+size
    end
    m.phase,k.phase=mp%4096,kp%4096
    v.prev,v.older,v.l,v.r=prev,older,l,r
end

local function limit(x)
    x=x*0.38
    return floor(x*30720/sqrt(1+x*x))
end

function FM:render(count)
    assert(count>=1 and count<=rate/4 and count%1==0)
    local L,R=self.left,self.right
    for i=1,count do L[i],R[i]=0,0 end
    local done=0
    while done<count do
        if self.pos==self.length then
            if not self.loop then break end
            reset(self)
        end
        local nextAt=self.length
        while self.index<=#self.data do
            local at=floor(word(self.data,self.index)*rate/self.hz)
            if at>self.pos then nextAt=at break end
            event(self,self.data:byte(self.index+4,self.index+7))
            self.index=self.index+8
        end
        local n=math.min(count-done,nextAt-self.pos,160)
        local slow=math.sin(self.pos*38.33/rate)
        local trem=0.94+0.06*math.sin(self.pos*23.25/rate)
        for i=#self.voices,1,-1 do
            local v=self.voices[i]
            mix(self,v,self.channels[v.ch],done+1,n,slow,trem)
            if v.released and v.c.env<0.00005 and (not v.add or v.m.env<0.00005) then
                table.remove(self.voices,i)
            end
        end
        local remaining=self.length-self.pos
        for i=math.max(1,remaining-63),n do
            local fade=(remaining-i)/64
            L[done+i],R[done+i]=L[done+i]*fade,R[done+i]*fade
        end
        done,self.pos=done+n,self.pos+n
    end
    local dl,dr=self.dcL,self.dcR
    for i=1,done do
        dl,dr=dl+(L[i]-dl)*0.004,dr+(R[i]-dr)*0.004
        local a,b=limit(L[i]-dl),limit(R[i]-dr)
        self.pcm[i]=string.char(a%256,floor(a/256)%256,b%256,floor(b/256)%256)
    end
    self.dcL,self.dcR=dl,dr
    self.generated=self.generated+done
    return table.concat(self.pcm,"",1,done)
end

-- Для продолжения достаточно партитуры, положения и состояния работающих операторов
function FM:save(w)
    w:u(self.slot+(self.loop and 65536 or 0))
    w:u(self.hz)
    w:u(self.ticks)
    w:str(self.bank)
    w:str(self.data)
    w:u(self.pos)
    w:u(self.index)
    w:d(self.dcL)
    w:d(self.dcR)
    for i=0,15 do
        local c=self.channels[i]
        w:d(c.gain)
        w:d(c.expression)
        w:u(c.pan)
        w:d(c.bend)
        w:u(c.mod)
        w:bool(c.pedal)
        w:bool(c.mono)
    end
    w:u(#self.voices)
    for _,v in ipairs(self.voices) do
        w:u(v.ch)
        w:u(v.key)
        w:u(v.patch)
        w:u(v.layer)
        w:d(v.velocity)
        w:bool(v.released)
        w:bool(v.held)
        w:d(v.prev)
        w:d(v.older)
        w:d(v.l)
        w:d(v.r)
        for _,o in ipairs({v.m,v.c}) do
            w:d(o.phase)
            w:d(o.env)
            w:bool(o.rising)
        end
    end
end

function FM.restore(r)
    local self=assert(score(r:u(),r:u(),r:u(),r:str(256*36),r:str(32768*8)),"Неверная партитура")
    self.pos,self.index=r:u(self.length),r:u(#self.data+1)
    assert(self.index%8==1,"Неверная позиция FM")
    self.generated=self.pos
    self.dcL,self.dcR=r:number(-64,64),r:number(-64,64)
    for i=0,15 do
        local c=self.channels[i]
        c.gain,c.expression=r:number(0,1),r:number(0,1)
        c.pan,c.bend,c.mod=r:u(127),r:number(-1,1),r:u(127)
        c.pedal,c.mono=r:bool(),r:bool()
    end
    for i=1,r:u(32) do
        start(self,r:u(15),r:u(127),1,r:u(#self.bank/36-1),r:u(2))
        local v=self.voices[i]
        v.velocity=r:number(0,1)
        v.released,v.held=r:bool(),r:bool()
        v.prev,v.older=r:number(-2,2),r:number(-2,2)
        v.l,v.r=r:number(0,1),r:number(0,1)
        for _,o in ipairs({v.m,v.c}) do
            o.phase,o.env,o.rising=r:number(0,4096),r:number(0,1),r:bool()
        end
    end
    return self
end

return FM
