local ethernet = require("peka:ethernet")

on_placed = ethernet.mark
on_block_present = ethernet.mark
on_update = ethernet.mark
on_broken = ethernet.remove
on_replaced = ethernet.remove
on_block_removed = ethernet.mark

function on_interact(x, y, z)
    if not hud or block.get(x, y, z) == block.index("peka:net_cable") then return false end
    ethernet.sync(x, y, z)
    hud.show_overlay("peka:router", false, { x, y, z })
    return true
end
