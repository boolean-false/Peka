local bounded=require("vm.verify").bounded
local M={}

-- Бит 0 отдаёт Esc программе. Бит 3 дополняет абсолютные координаты движением и отпусканием
function M.valid(flags)
    return bounded(flags,0,5) or flags==10 or flags==11
end
function M.mode(pc,flags)
    if not bounded(flags,0,65535) then return -2 end
    local speed=math.floor(flags/256)
    flags=flags%256
    if speed~=0 then
        if flags<8 or speed<25 or speed>200 then return -2 end
    end
    if not M.valid(flags) then return -2 end
    if bit.band(pc.inputMode,14)~=bit.band(flags,14) then pc.mouseQueue=nil end
    pc.inputMode=flags
    pc.pointerSpeed=speed>0 and speed or nil
    return 0
end

function M.settings(pc)
    return pc.inputMode+(pc.pointerSpeed or 0)*256
end

local function limit(n)
    return math.max(-32768,math.min(32767,n))
end

function M.push(pc,x,y,buttons,wheel)
    if pc.inputMode<2 then return end
    local q=pc.mouseQueue
    if not q then q={} pc.mouseQueue=q end
    local last=q[#q]
    if bit.band(pc.inputMode,4)~=0 and last and last.buttons==buttons then
        -- Между двумя тиками гостя суммируем движение, сохраняя границы нажатий
        last.x,last.y=limit(last.x+x),limit(last.y+y)
        last.wheel=limit(last.wheel+wheel)
        return
    end
    -- При перетаскивании оставляем точку нажатия и последнее положение
    if pc.inputMode>=8 and last and last.buttons==buttons and last.wheel==0 and wheel==0
        and (bit.band(buttons,65535)==0 or (#q>1 and q[#q-1].buttons==buttons)) then
        last.x,last.y=limit(x),limit(y)
        return
    end
    if #q==32 then table.remove(q,1) end
    q[#q+1]={x=limit(x),y=limit(y),buttons=buttons,wheel=limit(wheel)}
end

function M.release(pc,x,y)
    if not pc.mouseQueue and not x then return end
    pc.mouseQueue=nil
    if pc.inputMode>=4 then M.push(pc,x or 0,y or 0,0,0) end
end

local function word(n)
    return string.char(n%256,math.floor(n/256)%256,math.floor(n/65536)%256,math.floor(n/16777216)%256)
end

function M.read(pc,addr)
    if pc.inputMode<2 then return -1 end
    if not bounded(addr,0,pc.cpu.size-16) then return -2 end
    local e=pc.mouseQueue and table.remove(pc.mouseQueue,1)
    if not e then return 0 end
    pc.cpu:write(addr,word(e.x)..word(e.y)..word(e.buttons)..word(e.wheel))
    return 1
end

return M
