-- Пересчёт по изменению блоков. Адреса и сокеты не зависят от порядка обхода
local key = require("voxelcore.peka.modules.panels").key
local sides = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } }
local Wires = {}

function Wires.trace(nodes)
    local links, ports = {}, {}
    for k, start in pairs(nodes) do
        if start.kind ~= "computer" and not links[k] then
            local line = { ports = {} }
            local queue = { start }
            links[k] = line
            local i = 1
            while i <= #queue do
                local p = queue[i]
                i = i + 1
                if p.kind == "router" then
                    if line.router then line.multiple = true else line.router = p.key end
                end
                for _, d in ipairs(sides) do
                    local n = nodes[key(p.x + d[1], p.y + d[2], p.z + d[3])]
                    if n then
                        if n.kind == "computer" then
                            if not line.ports[n.key] then
                                line.ports[n.key] = true
                                if ports[n.key] then
                                    ports[n.key] = false
                                elseif ports[n.key] == nil then
                                    ports[n.key] = line
                                end
                            end
                        elseif not links[n.key] then
                            links[n.key] = line
                            queue[#queue + 1] = n
                        end
                    end
                end
            end
            local count = 0
            for _ in pairs(line.ports) do count = count + 1 end
            line.count = count
            line.overload = not line.router and count > 2
        end
    end
    for k, line in pairs(ports) do links[k] = line end
    return links
end

return Wires
