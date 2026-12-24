local terminal = require("peka:terminal")

local front = require("peka:front")
local bezel = require("peka:bezel")

function on_hud_open()
    require("peka:creative").hud()
    require("peka:view").recover()
end

function on_hud_render()
    front.tick()
    bezel.tick()
    terminal.draw()
end

function on_hud_close()
    front.clear()
    bezel.close()
    terminal.reset()
end
