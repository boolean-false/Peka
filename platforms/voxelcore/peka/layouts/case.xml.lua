local chassis=require("peka:chassis")
local terminal=require("peka:terminal")
local hardware=chassis.hardware
local labels={"Плата","CPU","ОЗУ A","ОЗУ B","Видео","Звук","HDD","FDD","Диск"}
local box,pid,bag,built,notice
local checked,held,wasPowered,wasRunning,untilTime
local modes={[0]="Обычный","Быстро","Пауза"}
local hints={[0]="Общий лимит для фоновых ПК","Приоритет среди фоновых ПК","Остановить после закрытия монитора"}
local specs={
    d2_m1="Видео, D-Link",d2_video="3D, два выхода",d2_fm="Стерео, FM",d2_pcm="Стерео",
    d2_fdd="Дискеты и картриджи"
}

local function highlight()
    local hand=hud.get_exchange_inventory()
    held=inventory.get(hand,0)
    local choice=chassis.choice(hand,0)
    for i=1,#labels do
        local fits=choice and hardware.fits(i,choice.part) and hardware.change(box.parts,i,choice.part)
        document["part"..i].color=fits and {83,143,118,152} or {0,0,0,97}
    end
end

-- Нижняя сетка и предмет в руке принадлежат VoxelCore. В верхние ячейки
-- переносим только после проверки, включая Shift и обмен двух накопителей
local function build()
    if built then return end
    for i,name in ipairs(labels) do
        document.slots:add(string.format([[
            <container id="part%d" pos="%d,0" size="48,48" color="#00000061" hover-color="#ffffff30"
                pressed-color="#ffffff45" onclick="click_slot(%d)" onrightclick="take_out(%d)">
                <image id="icon%d" size="48,48" src="" interactive="false"/>
            </container>]],i,5+(i-1)*58,i,i,i))
        document.slots:add(string.format([[
            <label pos="%d,50" size="58,22" align="center" color="#cbcbbfff" interactive="false">%s</label>]],
            (i-1)*58,name))
    end
    built=true
end

local function valid()
    if box and chassis.valid(box) and hud.get_player()==pid and player.get_inventory(pid)==bag then return true end
    hud.close_inventory()
    return false
end

local function refresh(message)
    if not valid() then return end
    local asleep=terminal.asleep(box)
    local powered=asleep or terminal.powered(box)
    local ready=terminal.plan(box)
    local parts=box.parts
    local installed=hardware.parts[parts[2]]
    local cpu=installed and installed[2].."   " or ""
    local ram=hardware.memory(parts)/1048576
    local running=terminal.inBackground(box)
    wasPowered,wasRunning=terminal.powered(box),running
    untilTime=message and time.precise_time()+3 or nil
    local screen=wasPowered and terminal.screen(box)
    local stalled=terminal.stalled(box)
    local state=stalled and "Завис" or asleep and "Гибернация" or running and "Работает"
        or powered and "Пауза" or "Выключен"
    local status=cpu..(ram>0 and ram.." МиБ   " or "")..state
    document.state.text=message or terminal.fault(box) or status
    document.state.color=message and {255,211,149,255} or {192,193,182,255}
    document.cover.text=box.open and "Вернуть крышку" or "Снять крышку"
    document.start.text=asleep and "Продолжить" or not powered and "Включить"
        or screen and "К экрану" or running and "Пауза" or "Продолжить"
    document.start.visible=not stalled or not not screen
    document.start.enabled=powered or ready~=nil
    document.off.visible=powered and not asleep
    local mode=chassis.background(box)
    document.background.enabled=not not parts[1]
    document.background.text="Фон   "..(parts[1] and modes[mode] or "-")
    document.background.tooltip=parts[1] and hints[mode] or "Нужна плата"
    highlight()
    for i,slot in ipairs(hardware.slots) do
        local cell,icon=document["part"..i],document["icon"..i]
        local part=hardware.parts[parts[i]]
        local name=i==5 and parts[1] and "Встроенное видео M1" or "Свободно"
        cell.tooltip=slot[2].."   "..(part and part[2] or name)
        local spec=specs[parts[i]]
        if spec then cell.tooltip=cell.tooltip.."   "..spec end
        if asleep then cell.tooltip=cell.tooltip.."   Выключите или разбудите ПК" end
        icon.visible=part~=nil
        if part then icon.src=item.icon(inventory.get(box.inv,i-1)) end
    end
end

function show(target,message)
    notice=message
    box,pid=target,hud.get_player()
    bag=player.get_inventory(pid)
    hud.open("peka:case",true,bag)
end

local function update()
    local now=time.precise_time()
    if now<checked then return end
    checked=now+.08
    if not valid() then return end
    if terminal.powered(box)~=wasPowered or terminal.inBackground(box)~=wasRunning
        or (untilTime and now>=untilTime) then refresh()
    elseif inventory.get(hud.get_exchange_inventory(),0)~=held then highlight() end
end

function on_open()
    build()
    checked=0
    terminal.watchCase(update)
    refresh(notice)
    notice=nil
end

function on_close()
    terminal.watchCase(nil)
    box,pid,bag=nil,nil,nil
end

local function exchange(index,choice,hand)
    if not valid() then return end
    local _,reason=terminal.exchange(box,pid,index,choice,hand)
    refresh(reason)
end

function take_out(index)
    if not valid() or not box.parts[index] then return end
    if inventory.get(hud.get_exchange_inventory(),0)~=0 then return refresh("Освободите курсор") end
    exchange(index)
end

function click_slot(index)
    if input.is_pressed("key:left-shift") or input.is_pressed("key:right-shift") then return take_out(index) end
    local hand=hud.get_exchange_inventory()
    exchange(index,chassis.choice(hand,0),hand)
end

function quick_install(inv,slot)
    if inv~=bag or not valid() then return end
    if inventory.get(hud.get_exchange_inventory(),0)~=0 then return refresh("Освободите курсор") end
    local choice=chassis.choice(inv,slot)
    if not choice then return end
    local target
    for i=1,#hardware.slots do
        if hardware.fits(i,choice.part) then
            if not box.parts[i] then return exchange(i,choice) end
            target=target or i
        end
    end
    if target then return exchange(target,choice) end
    refresh("Эта вещь не подходит для ПК")
end

function toggle_cover()
    if not valid() then return end
    local _,message=chassis.cover(box,not box.open)
    refresh(message)
end

function power_off()
    if not valid() then return end
    local _,reason=terminal.shutdown(box)
    refresh(reason)
end

function change_background()
    if not valid() or not box.parts[1] then return end
    local _,reason=terminal.setBackground(box,(chassis.background(box)+1)%3)
    refresh(reason)
end

function power_on()
    if not valid() then return end
    local pos=terminal.powered(box) and terminal.screen(box)
    if pos then
        hud.close_inventory()
        hud.show_overlay("peka:display",false,pos)
        return
    end
    -- Клик по кнопке не должен попасть в блок под прицелом
    local _,message=terminal.start(box)
    refresh(message)
end
