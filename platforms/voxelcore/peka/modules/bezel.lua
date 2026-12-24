-- Масштабируем только прямоугольники GUI

local controls = require("peka:controls")
local cursor = require("peka:cursor")
local settings = require("peka:preferences")
local mechanics = require("peka:mechanics")

local M = {}

local doc, keyboard, full, locked, dirty, zoom
local vw, vh, glassW, glassH, scale, maximum
local frameW, frameH, left, top, flat
local hideAt, scrollX, scrollY, scrollUntil

local dials = { "sizeDial", "lightDial", "volumeDial" }
local marks = { "sizeMark", "lightMark", "volumeMark" }
local names = { "Размер", "Яркость", "Громкость" }
local fields = { "size", "brightness", "volume" }

local geometry

local function shape(lcd)
    flat = lcd
    frameW, frameH = flat and 696 or 744, flat and 474 or 557
    left, top = flat and 16 or 52, flat and 16 or 50
    local x, y = frameW, frameH - (flat and 30 or 38)
    local ry = flat and 72 or 135

    geometry = {
        frame = { 0, 0, x, frameH },
        rail = { x - 26, ry, 24, 284 },
        expand = { x - 27, ry + 256, 26, 29 },
        info = { 18, y - 17, 210, 34 },
        vents = { x / 2 - 83, y - 17, 144, 35 },
        cabinet = { x - 244, y - 15, 57, 30 },
        fps = { x - 186, y - 15, 57, 30 },
        power = { x - 75, y - 15, 41, 30 },
        background = { x - 115, y - 18, 40, 35 },
        lamp = { 15, 16, 10, 3 },
        meter = { 3, 3, 138, 29 },
        lcd = { 2, 2, 134, 25 },
        rate = { 2, 3, 134, 23 }
    }
end

local function round(x)
    return math.floor(x + .5)
end

local function rect(node, x, y, w, h)
    node.pos = { round(x), round(y) }
    node.size = { math.max(1, round(w)), math.max(1, round(h)) }
end

local function scaled(node, x, y, w, h)
    rect(node, x * scale, y * scale, round((x + w) * scale) - round(x * scale), round((y + h) * scale) - round(y * scale))
end

local function bar()
    local size = zoom and 351 or (locked or keyboard) and 248 or 122
    local width = size + 201 + (full and 87 or 0)
    local y = vh - 46
    if not full and not keyboard then y = math.min(vh - 34, round((vh + frameH * scale) / 2) + 6) end
    rect(doc.bar, (vw - width) / 2, y, width, 32)
    doc.mode.visible = not locked and not keyboard
    doc.capture.visible = locked or keyboard
    doc.capture.size = { size - 29, 22 }
    doc.capture.text = zoom and string.format("Вид   %.1f×     ЛКМ / Enter   Готово", zoom)
        or (locked and not (keyboard and controls.desktop()) and controls.label .. "   Мышь"
            or "ПК    " .. controls.label .. "   Вид")
    doc.divider.pos = { size, 7 }
    doc.hint.pos = { size + 13, 5 }
    doc.shrink.visible = full
    doc.shrink.pos = { size + 168, 1 }
    doc.leave.pos = { width - 32, 1 }
    doc.bar.visible = true
    hideAt = time.precise_time() + 2.6
end

function M.capture(active, scale)
    locked, zoom = active, scale
    if doc then bar() end
end

local function instrument(i)
    local value = settings[fields[i]]
    local level = value / 100

    if i == 1 then
        value = round(scale * 100)
        level = (scale - .75) / math.max(.01, maximum - .75)
    elseif i == 2 then
        level = (value - 20) / 80
        doc.shade.color = { 0, 0, 0, round((100 - value) * 2.55) }
    end

    scaled(doc[marks[i]], frameW - 18, geometry.rail[2] + 24 + (i - 1) * 84 + 33 * (1 - math.max(0, math.min(1, level))),
        9, 2)
    doc[dials[i]].tooltip = names[i] .. "  " .. value .. "%"
end

local function layout(view)
    vw, vh = view[1], view[2]
    doc.root.size = view
    doc.consent.size = view
    doc.question.pos = { round((vw - 568) / 2), round((vh - 228) / 2) }
    doc.world.size = view
    doc.world.visible = keyboard
    doc.bezel.visible = not keyboard
    maximum = math.min((vw - 16) / frameW, (vh - 16) / frameH)
    scale = settings.size == 0 and maximum or math.min(maximum, settings.size / 100)
    bar()
    if keyboard then return end
    local x, y, w, h = 0, 0, vw, vh
    if full then
        rect(doc.bezel, 0, 0, w, h)
    else
        local bw, bh = round(frameW * scale), round(frameH * scale)
        rect(doc.bezel, (vw - bw) / 2, (vh - bh) / 2, bw, bh)
        x, y = round(left * scale), round(top * scale)
        w, h = round((left + 640) * scale) - x, round((top + 400) * scale) - y
    end
    for name, p in pairs(geometry) do
        if name ~= "lamp" and name ~= "meter" and name ~= "lcd" and name ~= "rate" then
            doc[name].visible = not full
        end
        if not full then scaled(doc[name], unpack(p)) end
    end
    if full then
        -- Если счётчик включён, оставляем его и без корпуса
        doc.vents.visible = doc.meter.visible
        rect(doc.vents, vw - 150, 6, 144, 35)
        for _, id in ipairs({ "meter", "lcd", "rate" }) do rect(doc[id], unpack(geometry[id])) end
    end
    for i = 1, 3 do
        doc[dials[i]].visible = not full
        doc[marks[i]].visible = not full
        scaled(doc[dials[i]], frameW - 28, geometry.rail[2] + (i - 1) * 84, 28, 84)
        instrument(i)
    end
    rect(doc.well, x, y, w, h)
    rect(doc.output, x + 16, y + 16, w - 32, h - 32)
    local dx, dy, iw, ih = cursor.fit(w, h, glassW, glassH, settings.integer)
    local fit = settings.integer and "Целые пиксели" or "Вписать"
    local hint = fit .. "   " .. glassW .. "×" .. glassH
    doc.expand.tooltip = "На весь экран     " .. hint
    doc.shrink.tooltip = hint
    for _, node in ipairs({ doc.screen, doc.glass, doc.shade }) do
        rect(node, x + dx, y + dy, iw, ih)
    end
end

function M.open(document, external)
    doc, keyboard, full, locked, dirty = document, external == 2, false, false, false
    glassW, glassH = 640, 400
    scrollUntil = 0
    shape(external == 4)
    doc.frame.src = flat and "gui/lm200" or external == 3 and "gui/pt80" or "gui/dm140"
    doc.rail.src = (external == 3 or flat) and "gui/pt_rail" or "gui/dm_rail"
    zoom = nil
    layout(gui.get_viewport())
end

function M.close()
    if dirty then settings.save() end
    doc, dirty = nil, nil
end

function M.dimensions(width, height)
    if glassW == width and glassH == height then return end
    glassW, glassH = width, height
    layout({ vw, vh })
end

function M.fullscreen()
    if not doc or keyboard or locked then return end
    full = not full
    controls.fullscreen(full)
    scrollUntil = 0
    layout(gui.get_viewport())
end

function M.fit()
    if not doc or keyboard or locked then return end
    settings.integer = not settings.integer
    dirty = true
    layout(gui.get_viewport())
end

function M.turn(i, delta)
    if not doc or full or keyboard or locked then return end
    local key = fields[i]
    if delta == 0 then
        settings[key] = 100
    elseif i == 1 then
        local percent = scale * 100
        if delta > 0 then
            local bigger = 25 * (1 + math.floor((percent + .1) / 25))
            settings.size = bigger < maximum * 100 - 1 and bigger <= 400 and bigger or 0
        else
            settings.size = math.max(75, 25 * (math.ceil((percent - .1) / 25) - 1))
        end
    else
        settings[key] = math.min(100, math.max(i == 2 and 20 or 0, settings[key] + delta * 5))
    end
    dirty = true
    if i == 1 then
        layout(gui.get_viewport())
    else
        instrument(i)
        if i == 3 then mechanics.volume() end
    end
end

function M.tick()
    if not doc then return end
    local view = gui.get_viewport()
    if view[1] ~= vw or view[2] ~= vh then layout(view) end
    if keyboard or doc.consent.visible then return end
    local now = time.precise_time()
    local p = not locked and input.get_mouse_pos()
    if p and p[2] > vh - 50 then hideAt = now + 1.6 end
    local visible = (locked and not full) or now < hideAt
    if visible ~= doc.bar.visible then doc.bar.visible = visible end
    if locked or full then return end
    local wheel = input.get_mouse_scroll()
    if wheel == 0 then return end
    local i

    -- После изменения размера ручка уходит из-под мыши. Даём докрутить
    -- начатый жест, пока указатель остаётся на месте
    if now < scrollUntil and math.abs(p[1] - scrollX) < 8 and math.abs(p[2] - scrollY) < 8 then
        i = 1
    else
        local o = doc.rail.wpos
        local x, y = (p[1] - o[1]) / scale, (p[2] - o[2]) / scale
        if x < -2 or x >= 26 or y < 0 or y >= 252 then return end
        i = 1 + math.floor(y / 84)
    end
    if i == 1 then scrollX, scrollY, scrollUntil = p[1], p[2], now + .5 end
    M.turn(i, wheel > 0 and 1 or -1)
end

return M
