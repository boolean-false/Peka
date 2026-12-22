-- Одна модель всех деталей нужна только под снятой боковой крышкой
local M={}
local usb=require("peka:usb")
local models,switches={},{}
local names={"board","cpu","memory1","memory2","video","audio","hdd","fdd","disk"}
local parts=require("machine.hardware").parts

local function remove(list,key)
    local entity=list[key]
    if entity then
        list[key]=nil
        if entities.exists(entity:get_uid()) then entity:despawn() end
    end
end

function M.remove(key)
    remove(models,key)
    usb.cancel(key)
    remove(switches,key)
end

function M.clear()
    for key in pairs(models) do remove(models,key) end
    for key in pairs(switches) do M.remove(key) end
end

local function rotor(rig,name,x,y,z,size,angle)
    local scale=size/64
    local c,s=math.cos(angle)*scale,math.sin(angle)*scale
    rig:set_matrix(rig:index(name),{scale,0,0,0, 0,c,s,0, 0,-s,c,0,
        (x-32)/64,(y-32)/64,(z-32)/64,1})
end

function M.spin(key,time)
    local e=models[key]
    if not e or not entities.exists(e:get_uid()) then return end
    rotor(e.skeleton,"cooler",18.54,42.5,18,16,time*5.2)
    rotor(e.skeleton,"intake",13.6,14,49,14,time*3.6)
end

-- Три светодиода на одной сущности. Пустая рамка и таймеры дальним ПК не нужны
function M.dark(pc)
    local e=pc.lamps
    if e and entities.exists(e:get_uid()) then e:despawn() end
    pc.lamps,pc.indication,pc.lastLight=nil,nil,nil
end

local function orient(rig,x,y,z)
    local a,b,c=block.get_X(x,y,z)
    local d,f,g=block.get_Y(x,y,z)
    local h,i,j=block.get_Z(x,y,z)
    rig:set_matrix(0,{a,b,c,0,d,f,g,0,h,i,j,0,0,0,0,1})
end

local function buttons(box)
    local e=switches[box.key]
    if not e or not entities.exists(e:get_uid()) then
        e=entities.spawn("peka:switches",{box.x+.5,box.y+.5,box.z+.5})
        switches[box.key]=e
        e.rigidbody:set_selectable(false)
        e.skeleton:set_interpolated(false)
    end
    local rig=e.skeleton
    orient(rig,box.x,box.y,box.z)
    local prefix=box.t40 and "peka_t_" or "peka_"
    rig:set_model(rig:index("power"),prefix.."power_key")
    rig:set_model(rig:index("reset"),prefix.."reset_key")
    return rig
end

function M.flash(box,port,insert,on,id)
    if vc.is_client() then usb.slide(box,buttons(box),port,insert,on,id) end
end

function M.press(box,action)
    local rig=buttons(box)
    return function(depth)
        if not rig then return end
        local e=switches[box.key]
        if not e or e.skeleton~=rig or not entities.exists(e:get_uid()) then
            rig=nil
            return
        end
        local dz=depth*(action=="power" and .82 or .57)/64
        rig:set_matrix(rig:index(action),mat4.translate(mat4.idt(),{0,0,-dz}))
    end
end

local lamps={"hdd","fdd","net"}
function M.activity(pc,mask,now)
    local e=pc.lamps
    if mask==0 then
        if not e then return end
        if now-pc.lastLight>1.5 then return M.dark(pc) end
    else pc.lastLight=now end
    if e and not entities.exists(e:get_uid()) then
        pc.lamps,pc.indication,e=nil,nil,nil
        if mask==0 then return end
    end
    if mask==pc.indication then return end
    if not e then
        local box=pc.box
        e=entities.spawn("peka:activity",{box.x+.5,box.y+.5,box.z+.5})
        e.rigidbody:set_selectable(false)
        e.skeleton:set_interpolated(false)
        local prefix=box.t40 and "peka_t_lamp_" or "peka_lamp_"
        for _,name in ipairs(lamps) do
            e.skeleton:set_model(e.skeleton:index(name),prefix..name)
        end
        pc.lamps=e
    end
    orient(e.skeleton,pc.box.x,pc.box.y,pc.box.z)
    for i,name in ipairs(lamps) do
        e.skeleton:set_visible(e.skeleton:index(name),bit.band(mask,2^(i-1))~=0)
    end
    pc.indication=mask
end

function M.update(box,on)
    local x,y,z=box.x,box.y,box.z
    if not vc.is_client() then return end
    usb.show(box,buttons(box),on)
    local filled=false
    if box.open then
        for _,id in ipairs(box.parts) do
            if parts[id] then filled=true break end
        end
    end
    if not filled then return remove(models,box.key) end
    local e=models[box.key]
    if not e or not entities.exists(e:get_uid()) then
        e=entities.spawn("peka:interior",{x+0.5,y+0.5,z+0.5})
        models[box.key]=e
        e.rigidbody:set_selectable(false)
        e.skeleton:set_interpolated(false)
    end
    local rig=e.skeleton
    orient(rig,x,y,z)
    rig:set_visible(rig:index("cooler"),not not box.parts[2])
    rig:set_visible(rig:index("intake"),on)
    M.spin(box.key,0)
    for n,name in ipairs(names) do
        local k=rig:index(name)
        local part=parts[box.parts[n]] and box.parts[n]
        rig:set_visible(k,not not part)
        if part then
            local model=part=="d2_m1" and "board" or part:sub(4)
            if n==9 then model="disk" end
            rig:set_model(k,"peka_"..model)
            if n==4 then rig:set_matrix(k,mat4.translate(mat4.idt(),{0,0,6/64})) end
        end
    end
    return e
end

return M
