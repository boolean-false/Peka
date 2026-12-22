-- @window
local desk = require("desk")
local pek = require("pek")
local floor = math.floor
local column, row = 9, 2
local color, rgb

-- В палитре PekOS пять таблиц по 6 x 6 оттенков
local function index(x, y)
    return 64 + (x % 6) * 30 + (5 - y) * 5 + floor(x / 6)
end

local colors = {}
for y = 0, 5 do
    for x = 0, 29 do
        colors[#colors + 1] = string.char(index(x, y))
    end
end
local grid = table.concat(colors)

local function draw(message)
    color = index(column, row)
    local r, g, b = column % 6, 5 - row, floor(column / 6)
    rgb = string.format("#%02X%02X%02X", r * 51, g * 51, floor((b * 255 + 2) / 4))
    desk.begin("Палитра", 416, 162, desk.ON_CLOSE)
    local x, y = 13 + column * 13, 10 + row * 13
    desk.rect(x, y, 13, 13, desk.INK)
    desk.rect(x + 1, y + 1, 11, 11, desk.PAPER)
    desk.rect(x + 2, y + 2, 9, 9, color)
    desk.rect(13, 101, 47, 47, color)
    desk.add(desk.CAPTION, 0, 73, 104, 96, 16, rgb)
    desk.label(73, 128, message or ("Цвет " .. color), desk.SLATE)
    desk.button(1, 172, 115, 112, "Копировать RGB")
    desk.button(2, 292, 115, 111, "Копировать №")
    desk.bitmap(13, 10, 390, 78, 30, 6, grid, true)
end

local function copy(text)
    local n = pek.clip_set(text)
    draw(n == #text and "В буфере" or "Ошибка")
end

draw()
while true do
    local event, key, x, y = desk.poll()
    if not event then
        d2.sleep(20)
    elseif event == "close" or (event == "key" and key == 27) then
        break
    elseif event == "click" then
        if key == 1 then copy(rgb)
        elseif key == 2 then copy(tostring(color))
        elseif x >= 13 and x < 403 and y >= 10 and y < 88 then
            column, row = floor((x - 13) / 13), floor((y - 10) / 13)
            draw()
        end
    elseif event == "key" then
        if key == 3 then copy(rgb)
        elseif key == 13 then copy(tostring(color))
        else
            if key == 0x110000 then column = (column - 1) % 30 end
            if key == 0x110001 then column = (column + 1) % 30 end
            if key == 0x110002 then row = (row - 1) % 6 end
            if key == 0x110003 then row = (row + 1) % 6 end
            draw()
        end
    end
end
