local bounded=require("vm.verify").bounded
local Indexed=require("machine.indexed")
local Video={modes={{320,200},{320,240},{400,300},{512,384},{640,400},{640,480},
                    {800,500},{960,600},{1024,640}}}

function Video.valid(w,h)
    for i=1,#Video.modes do
        local m=Video.modes[i]
        if w==m[1] and h==m[2] then return true end
    end
    return false
end

local function word(s,i)
    local a,b,c,d=s:byte(i,i+3)
    return a+256*b+65536*c+16777216*d
end

-- Один запрос даёт полный снимок. Постоянная палитра порта 8 не меняется
function Video.snapshot(pc,addr)
    local cpu=pc.cpu
    if not bounded(addr,0,cpu.size-32) then return end
    local s=cpu:read(addr,32)
    if word(s,1)~=32 or word(s,5)~=1 or word(s,29)~=0 then return end
    local w,h=word(s,9),word(s,13)
    if not Video.valid(w,h) then return end
    local format,pixels,palette=word(s,17),word(s,21),word(s,25)
    local n=w*h
    if format==1 then
        if palette~=0 or pixels>cpu.size-n*4 then return end
        return cpu:read(pixels,n*4),w,h
    end
    if format~=2 or pixels>cpu.size-n or palette>cpu.size-768 then return end
    if not pc.video8 or pc.video8.count~=n then
        pc.video8=Indexed.new(cpu.image.memory,n)
    end
    pc.video8:palette(cpu:read(palette,768))
    return pc.video8:convert(cpu,pixels),w,h
end

return Video
