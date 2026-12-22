-- ПК делят проверенный образ, но получают отдельные память, стек и устройства
local hardware=require("machine.hardware")
local Computer=require("machine.computer")
local Tasks=require("machine.tasks")
local limits=require("vm.isa").limits
local bounded=require("vm.verify").bounded
local Pool={}
Pool.__index=Pool

function Pool.new(image,ram_limit,count_limit,font,proof,version)
    ram_limit=ram_limit or limits.ram
    count_limit=count_limit or 64
    assert(bounded(ram_limit,1,2147483647) and bounded(count_limit,1,65536),"Неверные пределы парка ПК")
    return setmetatable({image=image,font=font,proof=proof,version=version,ram_limit=ram_limit,count_limit=count_limit,
        entries={},count=0,bytes=0,background={},cursor=1,priorityCount=0,priorityCursor=0,
        images=setmetatable({},{__mode="v"})},Pool)
end

-- Меняем контекст только после проверки образа и успешного выделения новой памяти
function Pool:boot(pc,image,device)
    local bytes=self.bytes-pc.cpu.size+image.ram
    if image.ram>pc.hardware.ram then return -10 end
    if bytes>self.ram_limit then return -14 end
    local cpu=image:spawn()
    if pc.nic then pc.nic:release() pc.nic:associate() end
    pc.bus:handoff(device)
    self.bytes=bytes
    pc.cpu,pc.indexed,pc.frame=cpu,nil,nil
    Tasks.init(pc,pc.bios)
    pc.bios=nil
    pc.width,pc.height,pc.video8,pc.card=nil,nil,nil,nil
    pc.textMode,pc.guestPaste=nil,nil
    pc.inputMode,pc.mouseQueue=nil,nil
    pc.pointerSpeed=nil
    pc.serial,pc.bytesRead,pc.ioCost="",0,0
    -- После BIOS не повторяем Enter и не передаём очередь текста.
    -- Физически зажатые Shift, Ctrl и Alt остаются в текущей маске
    local keys=pc.keyboardState
    local left,right=bit.band(keys[0].mask,256+64+16777216),bit.band(keys[1].mask,896)
    pc:releaseKeys()
    keys[0].mask,keys[1].mask=left,right
    pc.elapsed,pc.since=0,pc.clock and pc.clock()
    return 0
end

function Pool:acquire(id)
    assert(type(id)=="string" and #id>0,"Нужен идентификатор ПК")
    if self.entries[id] then return self.entries[id] end
    if self.count>=self.count_limit then return nil,"Лимит ПК" end
    if self.bytes+self.image.ram>self.ram_limit then return nil,"Лимит ОЗУ мира" end
    local pc=Computer.new(self.image,nil,self.font,self.proof,self.version)
    pc.pool=self
    self.entries[id]=pc
    self.count=self.count+1
    self.bytes=self.bytes+pc.cpu.size
    return pc
end

-- В очереди только машины, которым разрешена работа при закрытом экране
function Pool:setBackground(id,enabled)
    local pc=assert(self.entries[id],"Неизвестный ПК")
    if enabled and not pc.stalled then
        if not pc.queued then
            pc.queued=true
            pc.queueId=id
            if pc.priority then self.priorityCount=self.priorityCount+1 end
            self.background[#self.background+1]=id
        end
    elseif pc.queued then
        pc.queued,pc.fastUntil,pc.queueId=nil,nil,nil
        pc.fastGrant,pc.fastUsed=nil,nil
        if pc.priority then self.priorityCount=self.priorityCount-1 end
        for i,key in ipairs(self.background) do
            if key==id then
                table.remove(self.background,i)
                if self.cursor>i then self.cursor=self.cursor-1 end
                break
            end
        end
    end
end

-- Экран и приоритетный фон пользуются одинаковым квантом, скоростью CPU и пределом кадра
function Pool.runFrame(pc,credit,deadline,clock)
    local used=0
    while used<credit do
        local state,cost,value=pc:run(math.min(32768,credit-used))
        used=used+cost
        if state~="budget" then return used,state,value end
        if clock()>=deadline then break end
    end
    return used,"budget"
end

function Pool:backgroundFrame(pc,clock,deadline,stopped,present,serving)
    local now=clock()
    if now>=deadline or (pc.wakeAt and pc:seconds()<pc.wakeAt) then return end
    if not pc.fastGrant then pc.fastGrant=hardware.budget(pc.hardware.speed,2000000) end
    local credit=pc.fastGrant(now,pc.fastUsed)
    pc.fastUntil,pc.fastUsed=now+.1,0
    if credit<=0 then return end
    if pc.sound and not pc.sound.suspended then pc.sound:update() end
    pc.serving=serving
    local ok,cost,state,reason=pcall(Pool.runFrame,pc,credit,deadline,clock)
    pc.serving=nil
    if not ok or (state~="budget" and state~="sleep" and state~="frame") then
        local id=pc.queueId
        self:remove(id)
        if stopped then stopped(id,pc,ok and state or "host",ok and reason or cost) end
        return
    end
    pc.fastUsed=cost
    if pc.nearScreen and present then present(pc) pc.refreshScreen=nil end
end

-- До трети одного кадра на двух адресатов, включая клиента общего сервера.
-- Обход не продолжается дальше и не зависит от числа ПК в мире.
function Pool:networkFrame(pc,clock,deadline,stopped,present)
    local first=pc.nic:partner()
    if not first then return end
    local second=first.nic:partner() or pc.nic:partner(first)
    local now=clock()
    local finish=now+(deadline-now)/3
    self:backgroundFrame(first,clock,second and (now+finish)/2 or finish,stopped,present,true)
    if second then self:backgroundFrame(second,clock,finish,stopped,present,true) end
    return first,second
end

-- В кадре клиента свободный бюджет получает один готовый ПК по кругу
function Pool:nextPriority(first,second)
    if self.priorityCount==0 then return end
    local q=self.background
    for _=1,#q do
        self.priorityCursor=self.priorityCursor%#q+1
        local id=q[self.priorityCursor]
        local pc=self.entries[id]
        if pc~=first and pc~=second and pc.priority and (not pc.wakeAt or pc:seconds()>=pc.wakeAt) then return pc,id end
    end
end

-- Первый круг получает каждый готовый ПК. Остаток общего бюджета разрешаем
-- потратить у видимых экранов до следующего кадра, максимум восемь кругов
function Pool:tick(clock,seconds,limit,stopped,present)
    local queue=self.background
    if #queue==0 then return 0 end
    local start=clock()
    local deadline=start+seconds
    local total=0
    for round=1,8 do
        local more=false
        for i=1,#queue do
            if total>=limit or #queue==0 then return total end
            if self.cursor>#queue then self.cursor=1 end
            local id=queue[self.cursor]
            local pc=self.entries[id]
            -- Если отрисовка остановилась, через 100 мс снова работают обычные тики
            local ready=(round==1 or pc.extra) and (not pc.fastUntil or start>=pc.fastUntil)
            if ready and pc.wakeAt then
                local elapsed=pc.clock==clock and pc.elapsed+start-pc.since or pc:seconds()
                ready=elapsed>=pc.wakeAt
            end
            local refresh=present and pc.refreshScreen
            if (ready or refresh) and clock()>=deadline then return total end
            self.cursor=self.cursor+1
            if ready then
                local speed=pc.hardware and pc.hardware.speed or 100
                local quota=math.min(limit-total,32768*speed/100)
                local ok,state,cost,reason=pcall(pc.run,pc,quota)
                total=total+(ok and cost or 0)
                if not ok or (state~="budget" and state~="sleep" and state~="frame") then
                    self:remove(id)
                    if stopped then stopped(id,pc,ok and state or "host",ok and reason or state) end
                else
                    pc.extra=pc.nearScreen and state=="budget"
                    more=more or pc.extra
                    if present and pc.nearScreen then
                        present(pc)
                        pc.refreshScreen=nil
                    end
                end
            else
                pc.extra=nil
                if refresh then
                    present(pc)
                    pc.refreshScreen=nil
                end
            end
        end
        if not more then break end
    end
    return total
end

-- Остановившийся ПК может остаться в корпусе. Возвращаем его квоту сразу
function Pool:release(pc)
    if pc.queued then self:setBackground(pc.queueId,false) end
    self.bytes=self.bytes-(pc.system and pc.system.bytes or pc.cpu.size)
    pc.pool=nil
end

function Pool:remove(id)
    local pc=self.entries[id]
    if not pc then return end
    if pc.pool then self:release(pc) end
    pc:disconnect()
    pc.bus=nil
    self.entries[id]=nil
    self.count=self.count-1
end

function Pool:clear()
    for id in pairs(self.entries) do self:remove(id) end
end

return Pool
