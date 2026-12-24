local key = require("voxelcore.peka.modules.panels").key
local sides = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } }

-- При быстром входе в мир первые события о блоках могут не прийти.
-- В этом случае прослеживаем только соединения от устройства, к которому обратились
return function(nodes, pending, read, x, y, z)
    local missing = x and not nodes[key(x, y, z)]
    local changed = false
    for _, p in pairs(pending) do
        if read(p) then changed = true end
    end
    if not missing then return changed end

    local queue, seen = {}, {}
    local function visit(a, b, c)
        local k = key(a, b, c)
        if seen[k] then return end
        seen[k] = true
        if not nodes[k] and not pending[k] then
            if read({ x = a, y = b, z = c, key = k }) then changed = true end
        end
        if nodes[k] then queue[#queue + 1] = nodes[k] end
    end
    visit(x, y, z)
    local i = 1
    while i <= #queue do
        local p = queue[i]
        for _, d in ipairs(sides) do visit(p.x + d[1], p.y + d[2], p.z + d[3]) end
        i = i + 1
    end
    return changed
end
