-- Параметр можно передать из командной строки
local function sum(n)
    local total = 0
    for i = 1, n do
        total = total + i
    end
    return total
end

local n = tonumber(arg[1]) or 100
print(string.format("1 + ... + %d = %d", n, sum(n)))
