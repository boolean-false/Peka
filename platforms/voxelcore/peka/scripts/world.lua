local terminal = require("peka:terminal")
local usb = require("peka:usb_api")
local creative = require("peka:creative")
assert(usb.register(creative.device))

function on_world_tick()
    creative.tick()
    terminal.tick()
end

function on_world_save()
    terminal.save()
end

function on_world_quit()
    terminal.reset()
    require("peka:media_api").clear()
    creative.clear()
    usb.clear()
end
