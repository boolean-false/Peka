-- Старшие 32 бита произведения без потери точности в числах Lua
local floor, int = math.floor, bit.tobit
local function high(x,y,unsigned)
    local a,b = floor(x/65536),floor(y/65536)
    if unsigned then a,b = a%65536,b%65536 end
    local c,d = x%65536,y%65536
    return int(a*b + floor((a*d+b*c+floor(c*d/65536))/65536))
end

return {high=high}
