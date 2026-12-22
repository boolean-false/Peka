-- Дом строится к востоку от ПК. Заполняем только воздух
local world = usb.open("peka:creative")
if not world then
    print("Вставьте Creative USB в корпус")
    return
end

local function query(...)
    while true do
        local a, b, c, d = world:query(...)
        if a then return a, b, c, d end
        if b ~= -11 then error("Creative USB: " .. b) end
        d2.sleep(50)
    end
end

local x, y, z = query("origin")
x, z = x + 4, z - 4
local air = query("block.name", 0)
local built = 0

local function box(material, x1, y1, z1, x2, y2, z2, rotation)
    local id = query("block.replace", x+x1, y+y1, z+z1, x+x2, y+y2, z+z2,
                     air, "base:" .. material, rotation or 0)
    while true do
        d2.sleep(40)
        local state, _, _, changed = query("job.status", id)
        if state == 0 then
            built = built + changed
            return
        end
        if state ~= "pending" then error("Строительство прервано: " .. state) end
    end
end

box("stone", 0,-1,0, 8,0,6)
box("planks", 3,-1,7, 5,0,7)
for _, side in ipairs({0, 8}) do
    box("wood", side,1,0, side,4,0, 4)
    box("wood", side,1,6, side,4,6, 4)
    box("glass", side,2,2, side,3,4)
    box("planks", side,1,1, side,4,5)
end
box("glass", 1,2,6, 2,3,6)
box("glass", 6,2,6, 7,3,6)
box("lamp", 4,4,6, 4,4,6)
box("planks", 1,1,6, 3,4,6)
box("planks", 5,1,6, 7,4,6)
box("planks", 1,1,0, 7,4,0)
box("brick", 6,5,1, 6,9,1)

-- Два ската с выносом на один блок
box("glass", 4,6,6, 4,7,6)
for i = 0, 4 do
    box("brick", i-1,4+i,-1, i-1,4+i,7)
    box("brick", 9-i,4+i,-1, 9-i,4+i,7)
    if i > 0 then
        box("planks", i,4+i,0, 8-i,4+i,0)
        box("planks", i,4+i,6, 8-i,4+i,6)
    end
end
box("brick", 4,9,-1, 4,9,7)
print("Дом готов. Поставлено блоков", built)
