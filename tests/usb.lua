-- Два пака используют одну шину. Выполнение команд проверяем по состоянию мира
return function(box,pid,case,ticks)
    local api=require("peka:usb_api")
    local inv,hand=player.get_inventory(pid)
    local pc,pool=require("peka:platform").boot(box.parts,{usb={}})
    local function insert(port,name)
        inventory.set(inv,hand,item.index(name),1)
        assert(case.flash(box,pid,port,true,pc))
        return assert(pc.bus.usb[port].device)
    end
    local clock=insert(2,"usb_clock:clock")
    assert(pc.bus.usb[2].model=="usb_clock:time" and tonumber(clock:request(1,"")))
    local user=insert(1,"peka:d2_creative")
    assert(pc.bus.usb[1].model=="peka:creative" and not api.register(require("peka:creative").device))
    local function ask(...)
        local data=table.concat({...},"\t")
        local reply,err=user:request(1,data,4096)
        assert(reply,data.."   "..tostring(err))
        return reply
    end
    local function rejected(code,...)
        local data=table.concat({...},"\t")
        local ret,err=user:request(1,data,4096)
        assert(not ret and err==code,data.."   "..tostring(err))
    end
    local x,y,z=box.x,box.y,box.z
    assert(ask("origin")==table.concat({x,y,z},"\t"))
    local methods={}
    for i=1,tonumber(ask("api.count")) do
        local name,lo,hi=ask("api.method",i):match("^([%w_.]+)\t(%d+)\t(%d+)$")
        assert(name and not methods[name] and tonumber(lo)<=tonumber(hi))
        methods[name]=true
    end
    assert(methods["block.get"] and methods["job.status"] and methods["entities.spawn"])
    rejected(-13,"block.set",x,y,z,"base:brick")
    rejected(-22,"block.set","nan",y,z,"base:brick")
    rejected(-38,"file.read","world:test")
    rejected(-7,"block.fill",0,0,0,100,100,100,"base:brick")
    rejected(-22,"block.replace",x,y,z,x,y,z,"absent:unknown","base:brick")
    assert(ask("item.name",ask("item.index","base:stone.item"))=="base:stone.item")
    local daytime=world.is_day()
    ask("world.set_day_time",daytime and .1 or .6)
    ticks(4)
    assert(pc.bus.usb[2].events[1]==(daytime and "night" or "day"))
    local bx,by,bz=x+3,y+1,z
    rejected(-22,"block.set",bx,by,bz,"base:wood",6)
    assert(ask("block.set",bx,by,bz,"base:wood",4)=="1")
    assert(ask("block.get_rotation",bx,by,bz)=="4")
    assert(ask("block.raycast",bx+.5,by+2,bz+.5,0,-1,0,4):find(table.concat({bx,by,bz},"\t"),1,true)==1)
    assert(ask("world.raycast",bx+.5,by+2,bz+.5,0,-1,0,4):match("^block\t"))
    ask("block.set",bx,by,bz,ask("block.name",0))
    local uid=tonumber(ask("entities.spawn","base:drop",bx,by,bz,"base:stone.item"))
    assert(uid and entities.exists(uid))
    assert(ask("entities.get_all_in_box",bx-1,by-1,bz-1,2,2,2):find("\t"..uid,1,true))
    assert(ask("entities.def_hitbox",ask("entities.get_def",uid)):match("^[%d.]+\t"))
    ask("entities.set_pos",uid,bx+1,by,bz)
    assert(tonumber(ask("entities.get_pos",uid):match("^[^\t]+"))==bx+1)
    ask("entities.despawn",uid)
    rejected(-13,"entities.spawn","base:player",bx,by,bz)
    local job=ask("block.fill",bx,by,bz,bx+7,by+3,bz+7,"base:brick")
    local brick=block.index("base:brick")
    local function built()
        local count=0
        for i=0,7 do for j=0,3 do for k=0,7 do
            if block.get(bx+i,by+j,bz+k)==brick then count=count+1 end
        end end end
        return count
    end
    assert(built()==0)
    ticks(1)
    local count=built()
    assert(count>0 and count<=64,"За тик поставлено "..count)
    assert(ask("job.status",job):match("^pending"))
    assert(case.flash(box,pid,1,false,pc))
    ticks(6)
    assert(built()==count and not pc.bus.usb[1].device and pc.bus.usb[2].device==clock)
    rejected(-13,"block.set",bx,by,bz,"base:stone")
    assert(case.flash(box,pid,1,true,pc))
    rejected(-13,"origin")
    user=pc.bus.usb[1].device
    rejected(-2,"job.status",job)
    local id=ask("block.replace",bx,by,bz,bx+7,by+3,bz+7,"base:brick","base:glass")
    ticks(10)
    assert(built()==0 and ask("job.status",id)=="0\t256\t256\t"..count)
    assert(pc.bus.usb[1].events[1]=="job\t"..id.."\t0\t256\t"..count)
    local cancel=ask("block.fill",bx,by,bz,bx+7,by+3,bz+7,"base:brick")
    ask("job.cancel",cancel)
    assert(ask("job.status",cancel):match("^%-125"))
    local cfg=require("peka:config")
    local denied=ask("block.fill",bx,by,bz,bx+7,by+3,bz+7,"base:brick")
    cfg.creative=false
    rejected(-13,"origin")
    ticks(1)
    cfg.creative=true
    rejected(-2,"job.status",denied)
    assert(built()==0)
    assert(case.flash(box,pid,2,false,pc))
    inventory.set(inv,hand,0,0)

    -- Два разъёма делят бюджет мира, но не права на объекты
    local other=insert(2,"peka:d2_creative")
    local object=ask("entities.spawn","base:drop",bx,by+5,bz)
    local ret,err=other:request(1,"entities.despawn\t"..object,64)
    assert(not ret and err==-13)
    ask("entities.despawn",object)
    local a=ask("block.fill",bx,by,bz,bx+7,by+3,bz+7,"base:glass")
    local b=assert(other:request(1,table.concat({"block.fill",bx,by,bz,bx+7,by+3,bz+7,"base:glass"},"\t"),64))
    ticks(2)
    local n=tonumber(ask("job.status",a):match("^pending\t(%d+)"))
    local m=tonumber(other:request(1,"job.status\t"..b,64):match("^pending\t(%d+)"))
    assert(n>0 and m>0 and n+m<=128)
    for port=1,2 do
        assert(case.flash(box,pid,port,false,pc))
        inventory.set(inv,hand,0,0)
    end
    pool:clear()
    print("D2_OK","USB Clock и Creative. Смена дня, сущность, очередь, отключение после "..count.." блоков")
end
