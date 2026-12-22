-- Гость сам сообщает о движении, боезапасе, карте, меню и паузе
return function(lab)
    local t=0
    local bytes=lab.game and lab.firmware() or lab.read("boot.d2")
    local pc=lab.computer.new(lab.vm.prepare(bytes,"auto"),{clock=function() return t end})
    pc:attach(0,lab.read("resource0.bin"))

    local function step()
        local before=pc.cpu.steps
        repeat
            local state,used,delay=pc:run(32768)
            if state=="frame" then break end
            if state=="sleep" then
                -- Переходим к сроку пробуждения. Часы меняются только при ожидании гостя
                assert(delay>0 and delay<=0.0291)
                t=t+delay+1e-7
            else
                assert(state=="budget",state.." "..tostring(delay).."\n"..pc.serial)
            end
            assert(pc.cpu.steps-before<300000000,"Нет следующего кадра\n"..pc.serial)
        until false
    end

    local readState=lab.load("doom/trace")
    local function hold(key,n)
        lab.readKeys(function(name) return name=="key:"..key end,nil,pc)
        for i=1,n do step() end
        return readState(pc.serial)
    end
    local function tap(key)
        hold(key,1)
        return hold("",2)
    end

    local start=hold("",65)
    assert(start.tic>0 and start.ammo==50 and start.map+start.menu+start.pause==0)
    local first=t
    local move=hold("w",11)
    assert(move.y~=start.y and move.forward>0,"Нет движения вперёд")
    assert(hold("",2).forward==0,"Залипла клавиша движения")
    local turn=hold("right",12)
    assert(turn.angle~=move.angle and hold("",3).angle==turn.angle,"Ошибка поворота")
    local shot=hold("f",11)
    assert(shot.ammo==start.ammo-1 and bit.band(shot.buttons,1)==1,"Нет выстрела")
    assert(hold("",5).buttons==0,"Стрельба не закончилась")
    assert(tap("tab").map==1 and tap("tab").map==0,"Ошибка карты")
    local paused=tap("p")
    local frozen=hold("",3)
    assert(paused.pause==1 and paused.x==frozen.x and paused.y==frozen.y and tap("p").pause==0,
           "Пауза не сработала")
    assert(tap("m").menu==1 and tap("m").menu==0,"Ошибка меню")
    local side=hold("d",5)
    assert(side.side>0 and side.x~=turn.x and hold("",2).side==0,"Ошибка шага в сторону")
    assert(bit.band(hold("space",2).buttons,2)==2,"Нет команды действия")
    local final=hold("",4)
    assert(final.buttons==0 and final.ammo==shot.ammo)
    assert(math.abs((t-first)-(final.tic-start.tic)/35)<0.0011,"Нарушена частота 35 Гц")
    lab.write("doom-input.bin",pc.frame)
    lab.record("E1M1, ввод и таймер",final.tic-start.tic,"тиков за",t-first,"с",
               "патронов",final.ammo,"карта, меню и пауза проверены")
end
