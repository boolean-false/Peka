local blocks={}
local floor=math.floor

-- Блок в незагруженном чанке возвращает -1. Воздух имеет номер 0
local function get(x,y,z)
    local id=block.get(x,y,z)
    if id<0 then return nil,-19 end
    return id
end

local function editable(id)
    return block.name(id):sub(1,5)~="peka:" and not block.is_extended(id)
end

local rotations={pipe=6,pane=4,stairs=8}

function blocks.material(name,rotation)
    local id=block.index(name)
    if not id or id<0 or not editable(id) then return nil,-13 end
    if rotation and rotation>=(rotations[block.get_rotation_profile(id)] or 1) then return nil,-22 end
    return id
end

function blocks.write(x,y,z,id,filter,rotation)
    local old=get(x,y,z)
    if not old then return nil,-19 end
    if filter and old~=filter then return 0 end
    if old==id and (not rotation or block.get_rotation(x,y,z)==rotation) then return 0 end
    if not editable(old) or inventory.get_block(x,y,z)~=0 then return nil,-13 end
    if old==id then
        block.set_rotation(x,y,z,rotation)
    else
        block.set(x,y,z,id,rotation or 0)
    end
    if block.get(x,y,z)~=id or rotation and block.get_rotation(x,y,z)~=rotation then return nil,-5 end
    return 1
end

-- Прямоугольник хранится двумя углами и номером следующего блока
function blocks.plan(x,y,z,u,v,w,name,rotation,replace)
    local id,err=blocks.material(name,rotation)
    if not id then return nil,err end
    local nx,ny,nz=math.abs(u-x)+1,math.abs(v-y)+1,math.abs(w-z)+1
    local total=nx*ny*nz
    if total>32768 then return nil,-7 end
    local filter=replace and block.index(replace)
    if replace and (not filter or filter<0) then return nil,-22 end
    return {x=math.min(x,u),y=math.min(y,v),z=math.min(z,w),nx=nx,nz=nz,
        total=total,index=0,changed=0,id=id,filter=filter,rotation=rotation}
end

function blocks.step(job)
    local i=job.index
    local k=floor(i/job.nx)
    local x,y,z=job.x+i%job.nx,job.y+floor(k/job.nz),job.z+k%job.nz
    local count,err=blocks.write(x,y,z,job.id,job.filter,job.rotation)
    if not count then return err end
    job.changed=job.changed+count
    job.index=i+1
end

local function ray(x,y,z,a,b,c,dist,objects)
    local length=math.sqrt(a*a+b*b+c*c)
    if length<.000001 or dist<=0 or dist>128 then return nil,-22 end
    local start,dir={x,y,z},{a/length,b/length,c/length}
    local hit
    if objects then
        hit=world.raycast{start=start,dir=dir,distance=dist}
    else
        hit=block.raycast(start,dir,dist)
    end
    if not hit then return nil,-2 end
    local h=hit.normal
    if objects then
        local p=hit.endpoint
        return hit.entity and "entity" or "block",hit.entity or hit.block,p[1],p[2],p[3],h[1],h[2],h[3]
    end
    local p=hit.iendpoint
    return p[1],p[2],p[3],h[1],h[2],h[3],hit.length
end

function blocks.methods(add)
    add("block.get","iii",function(x,y,z)
        local id,err=get(x,y,z)
        if not id then return nil,err end
        return block.name(id),block.get_states(x,y,z)
    end)
    add("block.index","s",block.index)
    add("block.name","u",block.name)
    add("block.defs_count","",block.defs_count)
    for _,key in ipairs({"material","caption","model_name","get_size","get_picking_item","get_rotation_profile","is_extended","get_model"}) do
        local fn=block[key]
        if fn then add("block."..key,"s",function(name) return fn(block.index(name)) end) end
    end
    for _,key in ipairs({"get_states","get_rotation","get_variant","is_replaceable_at","is_solid_at",
                         "get_X","get_Y","get_Z","is_segment","seek_origin"}) do
        local fn=block[key]
        if fn then add("block."..key,"iii",function(x,y,z)
            if not get(x,y,z) then return nil,-19 end
            return fn(x,y,z)
        end) end
    end
    add("block.has_tag","ss",function(name,tag) return block.has_tag(block.index(name),tag) end)
    add("block.raycast","nnnnnnn",ray)
    if world.raycast then
        add("world.raycast","nnnnnnn",function(x,y,z,a,b,c,dist)
            return ray(x,y,z,a,b,c,dist,true)
        end)
    end
end

return blocks
