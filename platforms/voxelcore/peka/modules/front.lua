-- Координаты органов управления в той же сетке 64x64, что и у модели корпуса
local chassis=require("peka:chassis")
local terminal=require("peka:terminal")
local controls=require("peka:controls")
local mechanics=require("peka:mechanics")
local front={}
local interior=require("peka:interior")
local usb=require("peka:usb")
local held,motion

local function target(box,pid,insert)
    local camera=cameras.get(player.get_camera(pid))
    if not camera or not camera:is_perspective() then return end
    local hit=block.raycast(camera:get_pos(),camera:get_front(),12)
    if not hit then return end
    local p=hit.iendpoint
    if p[1]~=box.x or p[2]~=box.y or p[3]~=box.z then return end
    local n,u={block.get_Z(box.x,box.y,box.z)},{block.get_X(box.x,box.y,box.z)}
    local face,side,a,b=0,0,32,(hit.endpoint[2]-box.y)*64
    for i=1,3 do
        face=face+n[i]*hit.normal[i]
        side=side+u[i]*hit.normal[i]
        a=a+(hit.endpoint[i]-p[i]-.5)*64*u[i]
    end
    if side==-1 then return "cover" end
    if face~=1 then return end
    local port=usb.target(box,a,b,camera:get_front(),u,n,insert)
    if port or insert then return "usb",port end
    local edge=box.t40 and 16 or 14
    if box.parts[8] and a>=edge and a<=64-edge and b>=34 and b<=43 then return "drive" end
    if box.t40 then
        if a>=40 and a<=47.5 and b>=45.75 and b<=53.25 then return "power" end
        if a>=35 and a<40 and b>=47 and b<=52 then return "reset" end
    else
        if a>=43 and a<=50 and b>=22.5 and b<=29.5 then return "power" end
        if a>=37.5 and a<=42.5 and b>=23.5 and b<=28.5 then return "reset" end
    end
end

function front.clear()
    if motion then motion.move(0) end
    held,motion=nil,nil
end

-- Повтор события от зажатой ПКМ не должен выключить только что запущенный ПК
function front.latch()
    if input.is_pressed("mouse:right") then held=true end
end

function front.busy()
    return held~=nil
end

function front.press(box,pid,insert)
    local action,port=target(box,pid,insert)
    if action=="usb" then
        front.latch()
        terminal.flash(box,pid,port,insert)
        return true
    end
    if insert then return end
    if not action then return end
    front.latch()
    if action=="cover" then return chassis.cover(box,not box.open) end
    if action=="drive" then
        if box.parts[9] then return terminal.exchange(box,pid,9) end
        return
    end
    if motion then motion.move(0) end
    motion={move=interior.press(box,action),start=time.precise_time()}
    local powered=terminal.powered(box)
    -- При холодном запуске щелчок уже есть в записи включения
    if action=="reset" then
        mechanics.play(box,"socket",1.24,.92)
    elseif powered or terminal.asleep(box) or not terminal.plan(box) then
        mechanics.play(box,"monitor",.88,1.1)
    end
    if held and powered then
        held={box=box,pid=pid,action=action,start=time.precise_time()}
        return true
    end
    return terminal.button(box,action,false)
end

function front.tick()
    usb.tick()
    local h=held
    if not h and not motion then return end
    local down=input.is_pressed("mouse:right")
    if motion then
        local now=time.precise_time()
        if not down then motion.release=motion.release or math.max(now,motion.start+.09) end
        local depth=math.min(1,(now-motion.start)/.04)
        if motion.release then depth=math.min(depth,1-(now-motion.release)/.075) end
        if depth~=motion.depth then
            motion.move(math.max(0,depth))
            motion.depth=depth
        end
        if depth<=0 and motion.release and now>=motion.release then motion=nil end
    end
    if not h then return end
    if not down then held=nil end
    if h==true then return end
    local box,pid=h.box,h.pid
    if hud.get_player()~=pid or controls.interrupted() or hud.is_inventory_open()
        or not chassis.valid(box)
        or not terminal.powered(box) or target(box,pid)~=h.action then
        held=down or nil
        return
    end
    local long=time.precise_time()-h.start>=(h.action=="power" and 1 or .65)
    if long or not down then
        held=down or nil
        terminal.button(box,h.action,long)
    end
end

return front
