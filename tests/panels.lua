return function(lab)
    local panels=lab.game and require("peka:panels") or require("voxelcore.peka.modules.panels")
    local nodes={}
    local function add(kind,x,y,z,rot)
        local id=panels.key(x,y,z)
        nodes[id]={x=x,y=y,z=z,kind=kind,key=id,u={1,0,0},v={0,1,0},normal={0,0,1},orientation=rot or 0}
        return nodes[id]
    end
    local pc=add("computer",-3,0,0)
    add("cable",-2,0,0)
    add("cable",-1,0,0)
    add("cable",-2,1,0)
    add("cable",-1,1,0)
    local master=add("monitor",0,0,0)
    local function check(count)
        local groups,map=panels.layout(nodes)
        assert(#groups==count)
        return map[master.key]
    end
    assert(check(1).source==pc)
    for x=0,15 do
        for y=0,9 do
            if x+y>0 then add("monitor",x,y,0) end
        end
    end
    master.output=1
    local g=check(1)
    assert(g.w==16 and g.h==10 and g.output==1 and g.source==pc)
    assert(g.center[1]==8 and g.center[2]==5 and g.center[3]==0.5)
    nodes[panels.key(2,2,0)]=nil
    check(0)
    for y=0,9 do nodes[panels.key(2,y,0)]=nil end
    assert(check(2).w==2)
    add("monitor",2,2,0,1)
    add("monitor",2,2,1,1)
    assert(check(4).source==pc)
    local other=add("computer",-2,0,-1)
    assert(check(4).source==false)
    nodes[other.key]=nil
    nodes[panels.key(-1,0,0)]=nil
    assert(check(4).source==pc)
    nodes[panels.key(-1,1,0)]=nil
    assert(check(4).source==nil)
    local sides={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}
    local shapes={}
    for mask=0,63 do
        nodes={}
        local wire=add("cable",0,0,0)
        for i,side in ipairs(sides) do
            if bit.band(mask,2^(i-1))~=0 then add("cable",unpack(side)) end
        end
        local variant,rotation=panels.cable(nodes,wire)
        if mask==8 then assert(variant==12,"Верхний конец вертикального провода") end
        local key=variant*4+rotation
        local visible=bit.band(mask,55)
        assert(not shapes[key] or shapes[key]==visible)
        shapes[key]=visible
    end
    nodes={}
    pc=add("computer",0,0,0)
    local link=add("cable",0,0,1)
    local keys=add("keyboard",0,0,2)
    local sound=add("speakers",1,0,1)
    add("cable",-1,0,1)
    local screen=add("monitor",-1,0,2)
    local _,map,speakers=panels.layout(nodes)
    assert(map[keys.key].source==pc and speakers[pc.key][1]==sound and map[screen.key].source==pc)
    add("cable",-1,0,0)
    other=add("computer",0,1,1)
    _,map,speakers=panels.layout(nodes)
    assert(map[keys.key].source==false and not next(speakers) and map[screen.key].source==false)
    nodes[link.key]=nil
    add("keyboard",0,0,1)
    nodes[other.key]=nil
    _,map=panels.layout(nodes)
    assert(map[link.key].source==pc and not map[keys.key].source)
    nodes={}
    pc=add("computer",-1,0,0)
    master=add("desktop",0,0,0)
    keys=add("keyboard",0,0,1)
    add("desktop",1,0,0)
    add("monitor",0,1,0)
    local groups
    groups,map=panels.layout(nodes)
    assert(#groups==3 and map[master.key].desktop and map[keys.key].source==pc)
    assert(panels.facing(map,0,0,1)==map[master.key])
    for _,n in ipairs({{1,0,0},{-1,0,0},{0,0,-1}}) do
        master.normal=n
        groups,map=panels.layout(nodes)
        assert(not panels.facing(map,0,0,1),"Развёрнутый монитор перехватил камеру")
    end
    master.normal={0,0,1}
    assert(not map["1/0/0"].source and not map["0/1/0"].source)
    add("cable",0,0,-1)
    sound=add("speakers",0,0,-2)
    _,map,speakers=panels.layout(nodes)
    assert(speakers[pc.key][1]==sound and map[keys.key].source==pc)
    other=add("computer",0,-1,0)
    _,map,speakers=panels.layout(nodes)
    assert(map[keys.key].source==false and not next(speakers))
    assert(not panels.facing(map,0,0,1))
    nodes[master.key]=nil
    _,map=panels.layout(nodes)
    assert(not map[keys.key].source)
    add("monitor",0,0,0)
    _,map=panels.layout(nodes)
    assert(not map[keys.key].source)
    lab.record("DM 140","клавиатура спереди, колонки по кабелю, отдельный экран, конфликт и снятие")
    lab.record("Периферия","D-Link, 64 комбинации направлений, соседство, развилка и конфликт")
    lab.record("Мониторы","стена 16×10, отверстие, разделение, поворот, два пути, конфликт ПК и разрыв кабеля")
end
