-- @window
local desk = require("desk")
local count = 0

local function draw()
    desk.begin("Счётчик", 192, 84, desk.ON_CLOSE)
    desk.rect(6, 6, 180, 30, desk.TEAL)
    desk.label(16, 13, "Нажатий   " .. count, desk.LIGHT)
    desk.button(1, 6, 49, 86, "+1")
    desk.button(2, 100, 49, 86, "Сброс")
    desk.show()
end

draw()
while true do
    local event, value = desk.poll()
    if event == "close" or (event == "key" and value == 27) then break end
    if (event == "key" and value == 32)
        or (event == "click" and value == 1) then
        count = count + 1
        draw()
    elseif event == "click" and value == 2 then
        count = 0
        draw()
    elseif not event then
        d2.sleep(20)
    end
end
