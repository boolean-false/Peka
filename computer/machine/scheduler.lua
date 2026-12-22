-- У каждой машины свой бюджет инструкций, у очереди общий лимит времени
local Scheduler = {}
Scheduler.__index = Scheduler
local bounded = require("vm.verify").bounded
local max_grant = require("vm.isa").limits.grant

function Scheduler.new(clock,quantum)
    assert(type(clock)=="function","Нужны монотонные часы в секундах")
    assert(bounded(quantum,1,65536),"Неверный квант")
    return setmetatable({clock=clock,quantum=quantum,pending={}},Scheduler)
end

local function push(self,job)
    if self.tail then self.tail.next=job else self.head=job end
    self.tail=job
    job.next=nil
end

function Scheduler:submit(cpu,credit)
    assert(bounded(credit,1,max_grant),"Неверный кредит")
    assert(not self.pending[cpu],"ПК уже стоит в очереди")
    assert(cpu.status~="halt" and cpu.status~="fault","Исполнение завершено")
    assert(cpu.status~="wait","Устройство ещё не ответило")
    local job={cpu=cpu,remaining=credit,ready=false}
    self.pending[cpu]=true
    push(self,job)
    return job
end

-- Время проверяется между квантами. После out задачу возвращает в очередь хост
function Scheduler:pump(deadline)
    local total,slices=0,0
    while self.head and self.clock()<deadline do
        local job=self.head
        self.head=job.next
        if not self.head then self.tail=nil end
        job.next=nil
        local status,used,value=job.cpu:slice(math.min(job.remaining,self.quantum))
        total,slices=total+used,slices+1
        job.remaining=job.remaining-used
        if status=="budget" and job.remaining>0 then
            assert(used>0,"Нет прогресса VM")
            push(self,job)
        else
            job.ready,job.status,job.value=true,status,value
            self.pending[job.cpu]=nil
        end
    end
    return total,slices
end

return Scheduler
