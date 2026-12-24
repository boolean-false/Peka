-- Фокусом управляет игрок. Гостю доступны только события своего экрана
local pointer = require("machine.pointer")
local cursor = require("peka:cursor")
local readKeys = require("peka:keyboard")
local view = require("peka:view")
local ethernet = require("peka:ethernet")
local settings = require("peka:preferences")
local key = "key:" .. settings.host
local alt = jit.os == "OSX" and "Правый Option" or "Правый Alt"
local controls = { key = key, label = settings.host == "right-alt" and alt or "Правый Ctrl" }
local pc, owner, notify, installed, lock, blocked
local held, ignored, first, aiming, confirming, unfocused, hostKey
local surface, mx, my, down, recent
local layer, full, desktop, freed, lastMode
local pid, bag, slot, leaving
local typing, repeatKey, repeatAt, suppressTab
local dialog, request, unlock, recapture
local pending = {}
local special = { enter = 13, ["num-enter"] = 13, backspace = 8, tab = 9 }

for i, name in ipairs({ "left", "right", "up", "down", "home", "end", "delete", "page-up", "page-down",
    "f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10" }) do
    special[name] = 0x110000 + i - 1
end

local function editing()
    return owner
        and pc
        and not request
        and not unfocused
        and pc.textMode
        and (not lock or desktop)
        and not confirming
end

function controls.text(s)
    if not editing() then return end
    if suppressTab and (s == "    " or s == "\t") then
        suppressTab = nil
        return
    end
    pc:input(s)
end

function controls.control(code)
    if not editing() then return false end
    if code == input.keycode("v") and (not pc.guestPaste or input.is_pressed("key:left-shift")
            or input.is_pressed("key:right-shift")) then
        return false
    end
    if key == "key:right-ctrl" and input.is_pressed(key) then return true end
    for i = 1, 26 do
        if input.keycode(string.char(96 + i)) == code then
            pc:input(i)
            return true
        end
    end
    return false
end

local function focus()
    if not typing or not typing.exists then return end
    -- Горячие клавиши F1 и F3 движка работают вне фокуса GUI
    if editing() or (pc and not lock and pc.inputMode % 2 == 1) then
        if not typing.focused then typing.focused = true end
    elseif typing.focused then
        typing.focused = false
    end
end

local function release()
    if not lock then return end
    if lock == "input" then
        if input.release_cursor then
            input.release_cursor(owner)
        else
            input.set_cursor_locked(false, owner)
        end
    elseif not gui.get_active_frame() then
        gui.set_active_frame("core:main")
    end
    for _, name in ipairs(blocked) do input.set_enabled(name, true) end
    if pc then pointer.release(pc, desktop and mx or nil, desktop and my or nil) end
    if layer then layer.visible = false end
    desktop, down, recent = nil, 0, 0
    lock, blocked, aiming = nil, nil, nil
    notify(false)
end

local function acquire()
    if input.set_cursor_locked then
        input.set_cursor_locked(true, owner)
        lock = "input"
    else
        gui.set_active_frame("")
        lock = "gui"
    end
    -- После снятия фокуса GUI движение и кнопки не должны управлять персонажем
    blocked = {}
    for _, name in ipairs(input.get_bindings()) do
        if (name:match("^movement%.") or name:match("^player%.") or name:match("^camera%."))
            and (not input.is_enabled or input.is_enabled(name)) then
            input.set_enabled(name, false)
            blocked[#blocked + 1] = name
        end
    end
    held, ignored, first = 0, 0, true
    notify(true, aiming and view.zoom())
end

local function capture()
    if not owner
        or not pc
        or lock
        or request then
        return
    end
    if pc.pointerSpeed and (full or not surface) then
        if not surface then
            require("peka:monitors").focus(pc, cameras.get(player.get_camera(pid)))
        end
        desktop = true
        cursor.reset(mx, my)
        acquire()
    elseif bit.band(pc.inputMode, 4) ~= 0 then
        acquire()
    end
end

function controls.desktop() return desktop end

function controls.fullscreen(active)
    full, freed = active, nil
    if full and pc and pc.pointerSpeed then capture() end
end

local function aim()
    if not owner or lock then return end
    aiming = true
    repeatKey, pending = nil, {}
    if pc then pc:releaseKeys() end
    acquire()
end

function controls.position(target, screen, keyboard)
    if not owner then return end
    view.open(pid, target, screen, keyboard)
    aim()
end

local function confirm()
    if not aiming then return end
    view.remember()
    confirming, freed = true, nil
    release()
    capture()
end

function controls.adjusting()
    return aiming or confirming or request ~= nil or leaving or unfocused
end

function controls.decide(allow)
    if not request or (allow and unlock) or ethernet.request(pc) ~= request then return end
    ethernet.decide(request.gateway, request.id, allow)
end

local function toggle()
    if not owner then return false end
    if request or unfocused then return true end
    if aiming then
        confirm()
    elseif desktop and view.zoom() then
        release()
        aim()
    elseif lock then
        freed = true
        release()
    elseif view.zoom() then
        aim()
    elseif pc and pc.pointerSpeed and full then
        freed = nil
        capture()
    elseif pc and bit.band(pc.inputMode, 4) ~= 0 then
        capture()
    else
        return false
    end
    return true
end

local function escape()
    if not owner then return false end
    if input.is_pressed("key:left-shift") or input.is_pressed("key:right-shift") then
        controls.leave()
        return true
    end
    if request then
        controls.decide(false)
        return true
    end
    if aiming then
        controls.leave()
        return true
    end
    if not pc or pc.inputMode % 2 == 0 then return false end
    if editing() then
        pending[#pending + 1] = 27
        return true
    end
    -- Нажатие и отпускание могут оказаться между двумя опросами HUD
    pc:keyboard(bit.bor(pc.keyboardState[0].mask, 1024))
    return true
end

-- В 0.33.1 при открытом мониторе нет события смены окна. Реагируем на
-- системные клавиши, не отбирая у программ отдельное нажатие Alt
local function altPressed()
    return input.is_pressed("key:left-alt") or input.is_pressed("key:right-alt")
end

function controls.interrupted()
    return hud.is_paused() or (input.is_focused and not input.is_focused())
        or input.is_pressed("key:left-super") or input.is_pressed("key:right-super")
        or (input.is_pressed("key:tab") and altPressed())
end

local function systemKey()
    if not owner then return false end
    hostKey = true
    return true
end

function controls.open(root, update, field, screen, pointerLayer, consent)
    dialog = consent
    surface, layer, full = screen, pointerLayer, false
    owner, notify, typing = root, update, field
    pid = hud.get_player()
    bag, slot = player.get_inventory(pid)
    if installed then return end
    installed = true
    input.add_callback("key:escape", escape, root, true)
    input.add_callback(key, toggle, root, true)
    input.add_callback("key:left-super", systemKey, root, true)
    input.add_callback("key:right-super", systemKey, root, true)
    for name, ch in pairs(special) do
        local binding = "key:" .. name
        input.add_callback(binding, function()
            if name == "tab" and altPressed() then return systemKey() end
            if aiming and ch == 13 then
                confirm()
                return true
            end
            if not editing() then return false end
            if name == "tab" then suppressTab = true end
            pending[#pending + 1] = ch
            if ch ~= 13 and ch ~= 9 and ch < 0x110009 then
                repeatKey, repeatAt = binding, time.precise_time() + 0.42
            end
            return true
        end, root, true)
    end
    local function active() return owner ~= nil end
    for _, name in ipairs({ "hud.inventory", "hud.chat", "devtools.console" }) do
        input.add_callback(name, active, root, true)
    end
end

function controls.bind(computer)
    if pc ~= computer then
        if not (aiming and computer) then release() end
        mx, my, down, recent = nil, nil, 0, 0
        freed, lastMode = nil, nil
    end
    pc = computer
    repeatKey = nil
    pending = {}
    focus()
end

function controls.leave()
    if not owner then return end
    release()
    leaving = true
end

-- VoxelCore 0.33 читает цифры напрямую перед отрисовкой HUD, минуя привязки
local function keepSlot()
    if pid and hud.get_player() == pid then
        local current, chosen = player.get_inventory(pid)
        if current == bag and chosen ~= slot then player.set_selected_slot(pid, slot) end
    end
end

function controls.close()
    leaving, confirming, unfocused, hostKey = nil, nil, nil, nil
    if request then dialog(nil) end
    dialog, request, recapture, unlock = nil, nil, nil, nil
    release()
    controls.bind(nil)
    cursor.close()
    view.close()
    keepSlot()
    pid, bag, slot = nil, nil, nil
    owner, notify, typing, surface, layer = nil, nil, nil, nil, nil
end

function controls.reset()
    controls.close()
    view.reset()
    installed = nil
end

function controls.freePointer()
    return not lock and (not pc or pc.inputMode < 2)
end

local function coordinates(screen)
    if not screen then
        local output, x, y = require("peka:monitors").pixel(pc)
        if output then
            pc.focusOutput = output
            return x, y
        end
        return
    end
    local _, _, width, height = pc:output(pc.focusOutput or 0)
    if not width then return end
    local pos, origin, size = input.get_mouse_pos(), screen.wpos, screen.size
    return cursor.pixel(pos[1] - origin[1], pos[2] - origin[2], size[1], size[2], width, height, down ~= 0)
end

local function mouseButtons()
    return (input.is_pressed("mouse:left") and 1 or 0)
        + (input.is_pressed("mouse:right") and 2 or 0)
        + (input.is_pressed("mouse:middle") and 4 or 0)
end

-- Модификаторы относятся к моменту щелчка, даже если его прочтут через несколько тиков
local function desktopButtons(buttons)
    if input.is_pressed("key:left-ctrl") or (key ~= "key:right-ctrl" and input.is_pressed("key:right-ctrl")) then
        buttons = buttons + 65536
    end
    if input.is_pressed("key:left-shift") or input.is_pressed("key:right-shift") then buttons = buttons + 131072 end
    return buttons
end

function controls.click(screen, button)
    if request or unfocused then return end
    if aiming and button == 1 then return confirm() end
    if not pc or lock or confirming then return end
    if bit.band(pc.inputMode, 4) ~= 0 then
        if button == 1 and not input.is_pressed(key) then capture() end
    elseif pc.inputMode >= 2 then
        local x, y = coordinates(screen)
        if not x then return end
        if pc.inputMode < 8 then
            pointer.push(pc, x, y, button, 0)
        elseif bit.band(bit.bor(down, recent), button) == 0 then
            -- Короткий клик мог целиком попасть между опросами
            mx, my, down = x, y, bit.bor(down, button)
            pointer.push(pc, x, y, desktopButtons(down), 0)
        end
    end
end

local function motion()
    local buttons, wheel = mouseButtons(), input.get_mouse_scroll()
    local x, y = coordinates(surface)
    recent = down
    if not x then
        if down ~= 0 then pointer.push(pc, mx, my, 0, 0) end
        mx, my, down = nil, nil, 0
        return
    end
    if not mx and buttons ~= 0 then return end
    if x ~= mx or y ~= my or down ~= buttons or wheel ~= 0 then
        pointer.push(pc, x, y, desktopButtons(buttons), wheel)
        mx, my, down = x, y, buttons
    end
end

local function captured()
    local index = pc.focusOutput or 0
    local _, _, w, h = pc:output(index)
    if not w then return end
    local delta = input.get_mouse_delta()
    local buttons, wheel = mouseButtons(), input.get_mouse_scroll()
    if first then ignored = buttons end
    ignored = bit.band(ignored, buttons)
    buttons = buttons - ignored
    local x, y = cursor.move(w, h, first and 0 or delta[1], first and 0 or delta[2], pc.pointerSpeed)
    if first or x ~= mx or y ~= my or buttons ~= down or wheel ~= 0 then
        pointer.push(pc, x, y, desktopButtons(buttons), wheel)
    end
    first, mx, my, down = false, x, y, buttons
    cursor.draw(layer, surface, pc, index, x, y)
end

local function round(n)
    if n < 0 then return math.ceil(n - 0.5) end
    return math.floor(n + 0.5)
end

function controls.exitPending()
    keepSlot()
    if not leaving then return false end
    if not input.is_pressed("mouse:left") and not input.is_pressed("mouse:right") then
        hud.close_inventory()
    end
    return true
end

-- Диалог хоста не пропускает ввод в программу. У следующего запроса свой
-- интервал защиты от двойного щелчка, даже если адрес прежний
local function ask()
    local q = ethernet.request(pc)
    if not q and not request then return false end
    if q ~= request then
        if not q then
            if mouseButtons() ~= 0 then return true end
            request, unlock = nil, nil
            dialog(nil)
            if recapture then capture() end
            recapture = nil
            return false
        end
        recapture = recapture or lock
        release()
        repeatKey, pending = nil, {}
        pc:releaseKeys()
        typing.focused = false
        request, unlock = q, time.precise_time() + .45
        dialog(q, false)
    elseif unlock and time.precise_time() >= unlock and mouseButtons() == 0 then
        unlock = nil
        dialog(q, true)
    end
    return true
end

function controls.poll()
    if hostKey or controls.interrupted() or (lock == "gui" and gui.get_active_frame())
        or (lock == "input" and input.is_cursor_locked and not input.is_cursor_locked()) then
        hostKey = nil
        if unfocused then return end
        unfocused = true
        if aiming then return controls.leave() end
        if pc then
            pc:releaseKeys()
            if not lock and mx and pc.inputMode >= 8 then pointer.release(pc, mx, my) end
        end
        down, recent = 0, 0
        freed, confirming, repeatKey, pending, suppressTab = true, nil, nil, {}, nil
        return release()
    end
    -- При возврате клавиши и кнопки старого нажатия не должны сработать ещё раз
    if unfocused then
        if mouseButtons() ~= 0 or readKeys(input.is_pressed, key) ~= 0 then return end
        unfocused = nil
    end
    if confirming then
        if input.is_pressed("mouse:left") or input.is_pressed("key:enter") or input.is_pressed("key:num-enter") then return end
        confirming = nil
    end
    if aiming then
        if pc and pc.bios and (input.is_pressed("key:f2") or input.is_pressed("key:f10")) then
            confirm()
            confirming = nil
            return
        end
        if input.is_pressed("mouse:left") then return confirm() end
        local d = input.get_mouse_delta()
        local wheel = input.get_mouse_scroll()
        local dx, dy = first and 0 or d[1], first and 0 or d[2]
        first = false
        if dx ~= 0 or dy ~= 0 or wheel ~= 0 then
            local zoom = view.adjust(dx, dy, wheel)
            if wheel ~= 0 then notify(true, zoom) end
        end
        return
    end
    if ask() then return end
    local mode = pc and (pc.pointerSpeed and "desktop" or pc.inputMode)
    if mode ~= lastMode then
        lastMode, freed = mode, nil
        if lock and (not pc or (desktop and not pc.pointerSpeed)
                or (not desktop and bit.band(pc.inputMode, 4) == 0)) then
            release()
        end
        mx, my, down, recent = nil, nil, 0, 0
    end
    if pc and pc.pointerSpeed and not freed and not lock and (full or not surface) then capture() end
    focus()
    -- Движок присылает Enter до текста того же тика. Публикуем клавиши после TextBox
    if #pending > 0 then
        if editing() then
            for _, ch in ipairs(pending) do pc:input(ch) end
        end
        pending = {}
    end
    suppressTab = nil
    if repeatKey then
        if not editing() or not input.is_pressed(repeatKey) then
            repeatKey = nil
        elseif time.precise_time() >= repeatAt then
            pc:input(special[repeatKey:sub(5)])
            repeatAt = time.precise_time() + 0.04
        end
    end
    if not lock then
        if pc and pc.inputMode >= 8 then
            motion()
        elseif mx then
            mx, my, down, recent = nil, nil, 0, 0
        end
        return
    end
    if desktop and pc and pc.pointerSpeed then return captured() end
    if not pc or bit.band(pc.inputMode, 4) == 0 then return release() end
    local buttons = mouseButtons()
    local delta = input.get_mouse_delta()
    local wheel = input.get_mouse_scroll()

    -- Отбрасываем смещение при захвате и сам клик до отпускания кнопки
    if first then
        ignored, first = buttons, false
        return
    end
    ignored = bit.band(ignored, buttons)
    buttons = buttons - ignored
    local x, y = round(delta[1]), round(delta[2])
    if buttons ~= held or x ~= 0 or y ~= 0 or wheel ~= 0 then
        pointer.push(pc, x, y, buttons, wheel)
        held = buttons
    end
end

return controls
