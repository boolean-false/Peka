local monitors = require("peka:monitors")
local ethernet = require("peka:ethernet")
local terminal = require("peka:terminal")
local chassis = require("peka:chassis")

function on_block_present(x, y, z)
    monitors.mark(x, y, z)
    ethernet.mark(x, y, z)
    chassis.present(x, y, z)
    terminal.present(x, y, z)
end

function on_placed(x, y, z)
    monitors.mark(x, y, z)
    ethernet.mark(x, y, z)
    chassis.present(x, y, z)
end

local front = require("peka:front")
local usb = require("peka:usb_api")

function on_interact(x, y, z, pid)
    local box = chassis.get(x, y, z)
    if not box or not hud then return false end
    if front.busy() then return true end
    pid = pid or hud.get_player()
    if input.is_pressed("key:left-ctrl") or input.is_pressed("key:right-ctrl") then
        return terminal.openCase(x, y, z)
    end
    local bag, slot = player.get_inventory(pid)
    local held = chassis.choice(bag, slot)
    if held and held.part == "d2_pt80" and (terminal.powered(box) or terminal.plan(box)) then
        hud.show_overlay("peka:display", false, terminal.screen(box))
        return true
    end
    local reason
    if held and chassis.hardware.parts[held.part] then
        reason = "Нет свободного слота"
        for i = 1, #chassis.hardware.slots do
            if chassis.hardware.fits(i, held.part) and (i == 9 or not box.parts[i]) then
                if i ~= 9 and terminal.powered(box) then
                    return terminal.openCase(x, y, z)
                end
                local ok
                ok, reason = terminal.exchange(box, pid, i, held)
                if ok then
                    front.latch()
                    return true
                end
                break
            end
        end
    elseif not held or usb.accepts(held.id) then
        local ok
        ok, reason = front.press(box, pid, held ~= nil)
        if ok then return true end
    end
    return terminal.openCase(x, y, z, reason)
end

function on_broken(x, y, z)
    monitors.mark(x, y, z)
    ethernet.mark(x, y, z)
    terminal.remove(x, y, z)
    chassis.broken(x, y, z)
end

function on_replaced(x, y, z)
    monitors.mark(x, y, z)
    ethernet.mark(x, y, z)
    terminal.remove(x, y, z)
    chassis.remove(x, y, z)
end

function on_block_removed(x, y, z)
    monitors.mark(x, y, z)
    ethernet.mark(x, y, z)
    terminal.remove(x, y, z, true)
    chassis.remove(x, y, z)
end
