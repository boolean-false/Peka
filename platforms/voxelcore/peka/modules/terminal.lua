local platform = require("peka:platform")
local readKeys = require("peka:keyboard")
local controls = require("peka:controls")
local monitors = require("peka:monitors")
local ethernet = require("peka:ethernet")
local mechanics = require("peka:mechanics")
local chassis = require("peka:chassis")
local storage = require("peka:storage")
local usb = require("peka:usb_api")
local sleep = require("peka:sleep")
local config = require("peka:config")
local hardware = chassis.hardware
local session = {}
local profile = {}
local faults = {}
local starting, returning = {}, {}
local pool, load_part, firmware, current, computer, upload, grant, used
local output, focus, shown, texture, caseUpdate

-- Профиль выбирается хостом до открытия первого ПК в мире
function session.configure(options)
    assert(not pool and not load_part and not current, "ПК уже загружен")
    profile = options
end

function session.tip()
    if computer and computer.saveError then return "ПК не сохранён   " .. computer.saveError, true end
    if computer and computer.wakeError and computer.bios then return "Загрузка с нуля   " .. computer.wakeError, true end
    if profile.direct then return profile.tip or "Стрелки   скорость      Пробел   пауза      Esc   выход" end
    if computer and computer.bios then return "Peka M1" end
    local device = computer and computer.bus and computer.bus.source
    if device then return device.kind == 5 and "HDD" or "FDD" end
end

function session.plan(box)
    local bytes
    if pool then
        bytes = pool.image.ram
    else
        firmware = firmware or platform.firmware(not profile.direct)
        -- Для предварительного сообщения в панели. Загрузчик заново проверяет весь образ
        if #firmware < 17 then return nil, "Ошибка образа D2IR" end
        local a, b, c, d = firmware:byte(10, 13)
        bytes = a + 256 * b + 65536 * c + 16777216 * d
    end
    return hardware.configure(box.parts, bytes)
end

function session.powered(box)
    local id = tostring(box.inv)
    return starting[id] ~= nil or (pool and pool.entries[id] ~= nil) or false
end

function session.stalled(box)
    local pc = pool and pool.entries[tostring(box.inv)]
    return pc and pc.stalled
end

function session.asleep(box)
    return not session.powered(box) and sleep.exists(box)
end

function session.inBackground(box)
    local id = tostring(box.inv)
    if starting[id] then return not starting[id].pauseOnStart end
    local pc = pool and pool.entries[id]
    return pc and pc.queued
end

function session.showFps()
    return profile.showFps == true
end

local function stopped(id, pc, state, reason)
    sleep.discard(pc.box)
    mechanics.stop(pc)
    chassis.power(pc.box, false)
    monitors.detach(pc)
    if pc.powerRequest == "restart" then starting[id] = pc.box end
    if state == "halt" and reason == 0 then return end
    local frame = pc.cpu.stack[pc.cpu.depth]
    faults[id] = string.format("Остановка   %s   %s   %d/%d", state, tostring(reason), frame.fid, frame.pc)
    print("Peka", faults[id])
end

function session.fault(box)
    local id = tostring(box.inv)
    local pc = pool and pool.entries[id]
    if pc and pc.saveError then return "ПК не сохранён   " .. pc.saveError end
    return faults[id]
end

-- Отдельным устройствам нужен настоящий видеовыход. Переносной монитор
-- подключается к первому выходу, пока игрок держит его в руке
function session.screen(box)
    local bag, slot = player.get_inventory(hud.get_player())
    if inventory.get(bag, slot) == item.index("peka:d2_pt80") then
        return { box.x, box.y, box.z, 0, 0, 0, 0, 3 }
    end
    local g = monitors.primary(box)
    if g then
        local c = g.cells[1]
        return { box.x, box.y, box.z, g.output, c.x, c.y, c.z, g.glass.mode }
    end
end

local function queue(pc)
    if pc.stalled then return end
    pc:releaseKeys()
    pc.saved = nil
    if not pc.clock then pc:startClock(time.precise_time) end
    if pc.priority then
        pc.fastGrant = hardware.budget(pc.hardware.speed, profile.credit or 2000000)
        pc.fastUsed = 0
    end
    pool:setBackground(tostring(pc.box.inv), true)
    mechanics.route(pc)
end

local function policy(pc, mode)
    pc.priority = mode == 1
    pc.background = mode ~= 2
end

function session.setBackground(box, mode)
    if not box.parts[1] or not chassis.background(box, mode) then return nil, "Ошибка записи на плату" end
    local id = tostring(box.inv)
    local pc = pool and pool.entries[id]
    if pc then
        -- Снять с очереди до смены приоритета, чтобы вернуть предыдущую квоту
        if pc.queued then pool:setBackground(id, false) end
        policy(pc, mode)
        if pc ~= computer and not pc.waking then
            if pc.background then queue(pc) else pc:suspend() end
        end
    end
    return true
end

function session.start(box)
    if not chassis.valid(box) then return nil, "Корпус недоступен" end
    local id = tostring(box.inv)
    if starting[id] then
        starting[id].pauseOnStart = not starting[id].pauseOnStart
        return true
    end
    local pc = pool and pool.entries[id]
    if pc then
        if pc.stalled then return true end
        if pc.queued then
            pool:setBackground(id, false)
            pc:suspend()
        else
            queue(pc)
        end
        return true
    end
    local config, message = session.plan(box)
    if not config then return nil, message end
    starting[id] = box
    return true
end

-- В этом мире вернулся тот же чанк. После перезапуска мира ПК ждут первого
-- обращения игрока, чтобы вход не заставлял читать все снимки сразу
function session.present(x, y, z)
    local k = chassis.key(x, y, z)
    if not returning[k] then return end
    local box = chassis.get(x, y, z)
    if box and box.inv == returning[k] and sleep.exists(box) then session.start(box) end
    returning[k] = nil
end

function session.flash(box, pid, port, insert)
    local pc = pool and pool.entries[tostring(box.inv)]
    return chassis.flash(box, pid, port, insert, pc)
end

local function speaker(model)
    if model and profile.sound ~= false then
        return require("peka:speaker")(profile.tracks, model == "d2_fm" and profile.fm ~= false)
    end
end

function session.exchange(box, pid, index, choice, hand)
    local pc = pool and pool.entries[tostring(box.inv)]
    if starting[tostring(box.inv)] or (pc and pc.waking) then return nil, "Идёт запуск ПК" end
    if not pc and sleep.exists(box) then return nil, "Выключите или разбудите ПК" end
    local ok, reason = chassis.exchange(box, pid, index, choice, pc, hand)
    if not ok or not pc then return ok, reason end
    if index == 1 then
        session.remove(box.x, box.y, box.z)
        return true
    end
    pc.box, pc.saved, pc.saveError = box, nil, nil
    sleep.discard(box)
    -- Смену носителя корпус завершает вместе с переносом предмета
    if index ~= 7 and index ~= 9 then
        local part = box.parts[index]
        local sound
        if index == 6 and not pc.stalled then sound = speaker(part) end
        hardware.replace(pc, index, part, sound)
        if index <= 6 then monitors.connect(pc) end
        if sound and not pc.clock then sound:suspend() end
    end
    return true
end

function session.watchCase(fn)
    caseUpdate = fn
end

function session.openCase(x, y, z, message)
    local box = chassis.get(x, y, z)
    if not box then return false end
    gui.get_env("peka:case").show(box, message)
    return true
end

function session.close(keepStarting)
    controls.bind(nil)
    if computer then
        if computer.sound then computer.sound:inputFrame(false) end
        computer.focusOutput, computer.focusPanel = nil, nil
        monitors.restore(computer)
    end
    if keepStarting and current and not computer and chassis.valid(current) then
        -- Игрок успел закрыть рамку ещё до первого кванта BIOS
        starting[tostring(current.inv)] = current
    elseif computer and computer.waking then
        starting[tostring(current.inv)] = current
    elseif computer and computer.background then
        queue(computer)
    elseif computer then
        computer:suspend()
    end
    current, upload, computer, grant, used = nil, nil, nil, nil, nil
    output, focus, shown, texture = nil, nil, nil, nil
end

function session.save()
    -- Сбой сохранения настроек сети не должен мешать записи снимков ПК
    local ok, _, err = pcall(ethernet.save)
    if not ok then
        err = "Сбой записи настроек сети"
        print("Peka", err)
    end
    if not pool then return not err, err end
    for _, pc in pairs(pool.entries) do
        if pc.bus and pc.box then
            local _, reason = sleep.save(pc, pool)
            err = err or reason
        end
    end
    return not err, err
end

function session.remove(x, y, z, unloaded, quiet)
    local key = chassis.key(x, y, z)
    if not unloaded then
        sleep.discard({ x = x, y = y, z = z })
        returning[key] = nil
    end
    local function leaving(box)
        return box and box.key == key and (not unloaded or not chassis.valid(box))
    end
    if leaving(current) then
        local sink = upload
        session.close()
        if sink then sink(nil, "ПК отключён", "") end
    end
    for id, box in pairs(starting) do
        if leaving(box) then starting[id] = nil end
    end
    if pool then
        for id, pc in pairs(pool.entries) do
            if leaving(pc.box) then
                if unloaded then
                    local _, reason = sleep.save(pc, pool)
                    if reason then faults[id] = "ПК не сохранён   " .. reason end
                    if (pc.queued or (pc.waking and pc.background)) and sleep.exists(pc.box) then
                        returning[key] = pc.box.inv
                    end
                end
                monitors.detach(pc)
                mechanics.stop(pc, unloaded or quiet)
                chassis.power(pc.box, false)
                pool:remove(id)
            end
        end
    end
end

-- Кнопка вызывает штатное завершение, даже когда окно уже закрыто.
-- Для прошивки, программ без обработки питания и длинного нажатия есть размыкатель
function session.shutdown(box, forced)
    if not chassis.valid(box) then return nil, "Корпус недоступен" end
    local id = tostring(box.inv)
    local pc = pool and pool.entries[id]
    if not forced then
        if pc and pc.waking then return nil, "Идёт восстановление" end
        if pc and pc:pressPower() then
            if pc ~= computer and not pc.queued then queue(pc) end
            return true
        end
        if not pc and session.asleep(box) then return nil, "Сначала возобновите работу" end
    end
    if current and current.inv == box.inv then
        local sink = upload
        session.close()
        if sink then sink(nil, "off") end
    end
    session.remove(box.x, box.y, box.z)
    return true
end

function session.button(box, action, long)
    if not chassis.valid(box) then return nil, "Корпус недоступен" end
    if action == "reset" then
        if not long or not session.powered(box) then return true end
        session.remove(box.x, box.y, box.z, false, true)
        return session.start(box)
    end
    if session.powered(box) then return session.shutdown(box, long) end
    if not long then return session.start(box) end
end

function session.reset()
    caseUpdate = nil
    session.close()
    controls.reset()
    monitors.reset()
    mechanics.reset()
    if pool then pool:clear() end
    ethernet.reset()
    pool, load_part, firmware = nil, nil, nil
    profile = {}
    faults, starting, returning = {}, {}, {}
    chassis.clear()
    storage.reset()
    sleep.reset()
end

function session.state()
    return computer and computer.frames or 0, computer and (computer.stalled or computer.cpu.status)
end

local function finish(state, reason, keep)
    local serial = computer and computer.serial or ""
    local device = computer and computer.bus and computer.bus.source
    local message
    if state == "halt" and (reason == 0 or device) then
        session.exit, session.code = serial, reason
        if device then
            session.exitDevice = device.kind
            if not computer.frame then message = serial end
        end
    else
        session.failure = tostring(state) .. " " .. tostring(reason) .. " " .. serial
        print("Peka", session.failure)
    end
    local sink, box, started = upload, current, computer ~= nil
    local power = computer and computer.powerRequest
    session.close()
    if pool and box then
        local id = tostring(box.inv)
        starting[id] = nil
        if started and not keep then sleep.discard(box) end
        monitors.detach(pool.entries[id])
        mechanics.stop(pool.entries[id])
        chassis.power(box, false)
        pool:remove(id)
    end
    sink(nil, power or state, reason, message)
end

local function resume()
    if computer.stalled then return end
    computer.saved = nil
    computer.focusOutput = output
    mechanics.route(computer)
    controls.bind(computer)
    if not computer.clock then
        computer:startClock(time.precise_time)
    elseif computer.sound then
        computer.sound:resume()
    end
    if profile.seconds ~= math.huge then
        grant = hardware.budget(computer.hardware.speed, profile.credit or 2000000)
    end
end

local function show()
    monitors.render(computer)
    local frame, seq, w, h = computer:output(output)
    local shared = computer.displays[output]
    if frame then
        if seq == shown and shared == texture then return end
        shown, texture = seq, shared
        upload(frame, seq, w, nil, h, shared and shared.name)
    elseif (output ~= 0 or computer.hardware.outputs == 0) and shown ~= false then
        shown, texture = false, nil
        upload(nil, "signal", output + 1)
    end
end

function session.open(x, y, z, sink, head, mx, my, mz, keyboard)
    session.close()
    output = head or 0
    if mx then focus = { mx, my, mz, keyboard } end
    session.failure, session.exit, session.code, session.exitDevice = nil, nil, nil, nil
    current, upload = chassis.get(x, y, z), sink
    if not current then return finish("Корпус недоступен", "") end
    starting[tostring(current.inv)] = nil
    computer = pool and pool.entries[tostring(current.inv)]
    if computer then
        pool:setBackground(tostring(current.inv), false)
        if not computer.waking then
            resume()
            show()
        end
    end
end

local function prepare(deadline)
    if pool then return true end
    if not load_part then
        firmware = firmware or platform.firmware(not profile.direct)
        load_part = platform.vm.loader(firmware)
    end
    repeat
        local ok, image = pcall(load_part)
        if not ok then
            load_part, firmware = nil, nil
            print("Ошибка загрузки Peka", image)
            return nil, "Ошибка D2IR"
        end
        if image then
            pool, load_part, firmware = platform.pool.new(image, config.worldRamMiB * 1048576), nil, nil
            return true
        end
    until time.precise_time() >= deadline
end

local function powerOn(current, background)
    if not chassis.valid(current) then return nil, "Корпус недоступен" end
    local config, message = session.plan(current)
    if not config then return nil, message end
    local pc, limit = pool:acquire(tostring(current.inv))
    if not pc then return nil, limit end
    faults[tostring(current.inv)] = nil
    pc.box, pc.hardware = current, config
    policy(pc, chassis.background(current))
    pc.sound = speaker(config.audio)
    if profile.resource then pc:attach(0, profile.resource) end
    local hdd, err = storage.mount(current, 7, config.hdd)
    if err then return nil, err end
    local disk, reason = storage.mount(current, 9, config.disk)
    if reason then
        if hdd then hdd:close() end
        return nil, reason
    end
    platform.connect(pc, pool, config, {
        clock = time.precise_time,
        hdd = hdd,
        floppy = disk,
        direct = profile.direct,
        usb = { usb.device(current, 1), usb.device(current, 2) },
        settings = not profile.direct and chassis.settings(current),
        save = chassis.saveSettings
    })
    if background and pc.sound then pc.sound:suspend() end
    ethernet.attach(pc)
    monitors.attach(pc)
    pc.waking = sleep.wake(pc, pool, platform.vm.loader)
    chassis.power(current, true)
    if profile.sound ~= false then mechanics.start(pc) end
    return pc
end

local function startBackground(id, box, deadline)
    local loaded, problem = prepare(deadline)
    if not loaded then return nil, problem end
    local pc = pool.entries[id]
    if not pc then
        local err
        pc, err = powerOn(box, true)
        if not pc then return nil, err end
    end
    if pc.waking then
        local done, reason = sleep.step(pc, deadline)
        if not done then return nil, reason end
        monitors.connect(pc)
        policy(pc, chassis.background(box))
    end
    if not box.pauseOnStart and pc.background then queue(pc) else pc:suspend() end
    box.pauseOnStart = nil
    return true
end

local function advanceStart(deadline)
    local id, box = next(starting)
    if id then
        local ok, done, message = pcall(startBackground, id, box, deadline)
        if not ok or message then
            faults[id] = ok and message or "Ошибка запуска"
            print("Peka", box.key, message or done)
            local pc = pool and pool.entries[id]
            if pc then
                monitors.detach(pc)
                mechanics.stop(pc)
                chassis.power(box, false)
                pool:remove(id)
            end
        end
        if not ok or message or done then starting[id] = nil end
    end
end

function session.tick()
    ethernet.tick()
    monitors.sync()
    mechanics.tick()
    if not next(starting) and (not pool or #pool.background == 0) then return end
    local start = time.precise_time()
    advanceStart(start + hardware.backgroundSeconds * .4)
    if not pool or #pool.background == 0 then return end
    monitors.proximity(pool.background, pool.entries, start)
    local left = hardware.backgroundSeconds - (time.precise_time() - start)
    if left > 0 then pool:tick(time.precise_time, left, hardware.backgroundLimit, stopped, monitors.render) end
    for _, key in ipairs(pool.background) do
        local pc = pool.entries[key]
        if pc.speakers and pc.sound and pc.sound.song and not pc.sound.suspended then pc.sound:update() end
    end
end

local function priorityFrame(deadline, first, second)
    if not pool or pool.priorityCount == 0 then return end
    local now = time.precise_time()
    if deadline and now >= deadline then return end
    local pc = pool:nextPriority(first, second)
    if pc then
        pool:backgroundFrame(pc, time.precise_time, deadline or now + hardware.activeSeconds, stopped, monitors.render)
    end
end

function session.update(buttons, seconds)
    if not upload or (computer and computer.stalled) then return end
    local deadline = time.precise_time() + seconds
    if not pool then
        local ok, problem = prepare(deadline)
        if problem then return finish(problem, "") end
        if not ok then return end
    end
    if not computer then
        local ok, result, message = pcall(powerOn, current)
        if not ok then
            finish("Ошибка запуска", "")
            print("Ошибка запуска Peka", result)
            return
        end
        if not result then return finish(message, "") end
        computer = result
        if not computer.waking then resume() end
    end
    if computer.waking then
        local done, reason = sleep.step(computer, deadline)
        if reason then return finish(reason, "", true) end
        if not done then return end
        monitors.connect(computer)
        policy(computer, chassis.background(current))
        resume()
        if computer.restored and computer.frame then
            show()
            if profile.presented then profile.presented(computer) end
            return true
        end
    end
    if computer.sound then
        computer.sound:inputFrame(not input.is_focused or input.is_focused())
        computer.sound:update()
    end
    local adjusting = controls.adjusting()
    computer:buttons(adjusting and 0 or buttons)
    if profile.keyboard ~= false then
        if adjusting then
            computer:releaseKeys()
        else
            readKeys(profile.pressed or input.is_pressed, controls.key, computer)
        end
    end
    local credit = grant and grant(time.precise_time(), used) or profile.credit or 2000000
    local state, value, first, second
    if computer.nic and deadline < math.huge then
        first, second = pool:networkFrame(computer, time.precise_time, deadline, stopped, monitors.render)
    end
    used, state, value = pool.runFrame(computer, credit, deadline, time.precise_time)
    if state == "frame" then
        show()
        if profile.presented then profile.presented(computer) end
        return true, first, second
    elseif state == "halt" and computer.powerRequest == "restart" then
        -- Убираем машину целиком, не теряя открытый монитор и ракурс клавиатуры
        controls.bind(nil)
        monitors.detach(computer)
        mechanics.stop(computer)
        sleep.discard(current)
        pool:remove(tostring(current.inv))
        computer, grant, used, shown, texture = nil, nil, nil, nil, nil
        upload(nil, "restart")
    elseif state ~= "sleep" and state ~= "budget" then
        finish(state, value)
    end
    return nil, first, second
end

function session.draw()
    if caseUpdate then caseUpdate() end
    if controls.exitPending() then return end
    -- Загрузка одного ПК за квант. Основной тик остаётся и при скрытом HUD.
    -- Время восстановления вычитается из бюджета кадра активного ПК.
    local start
    if next(starting) then
        start = time.precise_time()
        advanceStart(start + hardware.backgroundSeconds * (upload and .4 or 1))
    end
    local deadline = pool and pool.priorityCount > 0 and (start or time.precise_time()) + hardware.activeSeconds
    if not upload then return priorityFrame(deadline) end
    if focus then
        local g = monitors.at(focus[1], focus[2], focus[3])
        if not g or not g.source or g.source.key ~= current.key
            or (not focus[4] and (g.kind or g.output ~= output))
            or (focus[4] and (g.kind ~= "keyboard" or (computer and #computer.monitors[output] == 0))) then
            hud.close_inventory()
            return
        end
    end
    controls.poll()
    local mask = (input.is_pressed("key:left") and 1 or 0)
        + (input.is_pressed("key:right") and 2 or 0)
        + (input.is_pressed("key:space") and 4 or 0)
    -- runFrame возвращает управление сразу при сне, остановке или готовом кадре
    local seconds = profile.seconds or hardware.activeSeconds
    if start then seconds = math.max(0, seconds - (time.precise_time() - start)) end
    local presented, first, second
    if seconds > 0 then presented, first, second = session.update(mask, seconds) end
    if not presented and computer and (output == 1 or texture or computer.hasMonitors) then show() end
    if deadline then priorityFrame(deadline, first, second) end
end

return session
