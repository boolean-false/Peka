local terminal=require("peka:terminal")
local controls=require("peka:controls")
local bezel=require("peka:bezel")
local ethernet=require("peka:ethernet")
local position,powered,meter,keyboard,model,lastClick
local surface,width,height,source,since,first,hint

local function indicators()
    document.lamp.visible=powered
    document.power.tooltip=powered and "Выключить компьютер" or "Включить компьютер"
    document.meter.visible=powered and meter
end

function toggle_fps()
    meter=not meter
    since=nil
    document.rate.text="--- FPS"
    indicators()
end

function open_case()
    hud.close_inventory()
    terminal.openCase(position[1],position[2],position[3])
end

function input_changed(text)
    if text and text~="" then
        controls.text(text)
        document.typing.text=""
    end
end

function control_key(code)
    return controls.control(code)
end

function screen_click(button)
    -- Клики мыши, запрошенные программой, всегда принадлежат ей
    if button==1 and not keyboard and controls.freePointer() then
        local now=time.precise_time()
        if lastClick and now-lastClick<.32 then
            lastClick=nil
            bezel.fullscreen()
        else lastClick=now end
        return
    end
    lastClick=nil
    controls.click(not keyboard and document.glass,button)
end

function turn(i,delta)
    bezel.turn(i,delta)
end

function fullscreen()
    bezel.fullscreen()
end

function change_fit()
    bezel.fit()
end

function leave()
    controls.leave()
end

local function consent(q,ready)
    if q and not ready then ethernet.describe(document,q) end
    document.allow.enabled=ready==true
    document.consent.visible=q~=nil
end

function decide(allow)
    controls.decide(allow)
end

local function clear()
    if surface then surface:unbind_texture() end
    surface,width,height,source,since,hint=nil,nil,nil,nil,nil,nil
    document.screen.visible=false
    document.output.visible=false
    document.rate.text="--- FPS"
    document.info.tooltip=model
end

local function display(pixels,index,info,message,h,shared)
    if keyboard and pixels then return end
    if not pixels then
        if index=="restart" then return clear() end
        if keyboard and index=="signal" then return end
        if keyboard then return hud.close_inventory() end
        if index=="signal" then
            clear()
            document.output.text="Нет сигнала    Выход "..info
            document.output.visible=true
            return
        end
        powered=false
        indicators()
        if index=="off" then return clear() end
        if index=="halt" and not message and surface then
            document.info.tooltip="Код завершения   "..tostring(info)
            return
        end
        clear()
        if index=="halt" then
            local result=(message or ""):gsub("[^ -~]"," "):match("^%s*(.-)%s*$")
            document.output.text=(result=="" and "Программа завершена" or result:sub(1,46))
                .."    Код выхода   "..tostring(info)
        else
            document.output.text=tostring(index).." "..tostring(info)
        end
        document.output.visible=true
        return
    end
    if not width then indicators() end
    if width~=info or height~=h or source~=shared then
        if surface then surface:unbind_texture() end
        width,height,source,surface=info,h,shared,nil
        local texture=shared
        if not texture then
            texture="peka_display_"..width
            if width==640 and h==400 then surface=document.large.data
            elseif width==320 and h==200 then surface=document.surface.data
            else surface=Canvas({width,h}) end
            surface:create_texture(texture)
        end
        bezel.dimensions(width,h)
        document.screen.src=texture
        document.screen.visible=true
        document.output.visible=false
        since=nil
        indicators()
    end
    if surface then
        surface:set_data(Bytearray(pixels))
        surface:update()
    end
    local tip=terminal.tip()
    if hint~=tip then
        hint=tip
        document.info.tooltip=tip or model
    end
    if meter then
        local now=time.precise_time()
        if not since then
            since,first=now,index
        elseif now-since>=1 then
            document.rate.text=string.format("%.1f FPS",(index-first)/(now-since))
            since,first=now,index
        end
    end
end

local function power_on()
    powered=true
    clear()
    terminal.open(position[1],position[2],position[3],display,
                  position[4],position[5],position[6],position[7],keyboard)
    indicators()
end

function toggle_power()
    if not powered then return power_on() end
    local box=require("peka:chassis").get(position[1],position[2],position[3])
    if not box then return hud.close_inventory() end
    local _,reason=terminal.shutdown(box)
    if reason then document.power.tooltip=reason end
end

function on_open(x,y,z,head,mx,my,mz,external)
    -- Движок дополняет пропущенные аргументы нулями
    lastClick=nil
    keyboard=external==2
    model=external==3 and "PT 80" or external==4 and "LM 200" or "DM 140"
    local target,selected
    if keyboard then
        selected,target=require("peka:monitors").target(mx,my,mz)
        if selected then head=selected.output end
    end
    position=(external==1 or external==4 or keyboard) and {x,y,z,head,mx,my,mz} or {x,y,z}
    bezel.open(document,external)
    controls.open(document.root,bezel.capture,document.typing,not keyboard and document.glass,document.pointer,consent)
    meter=terminal.showFps()
    power_on()
    if keyboard then controls.position(target,selected,mx.."/"..my.."/"..mz) end
end

function on_close()
    controls.close()
    bezel.close()
    terminal.close(true)
    clear()
end
