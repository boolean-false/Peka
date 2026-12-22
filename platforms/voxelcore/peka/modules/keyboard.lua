-- Каждая клавиша занимает один бит. Имена в порядке D2_SCAN из d2.h
local banks={
    {
        "up","down","left","right","a","d","left-ctrl",
        "space","left-shift","enter","escape","tab","1","2",
        "3","4","5","6","7","y","n",
        "minus","equal","pause","left-alt","backspace","f2","f3",
        "f6","f9","f10",
    },
    {
        "w","s","f","m","z","x","p",
        "right-ctrl","right-shift","right-alt","num-enter","num-subtract","num-add","b",
        "c","e","g","h","i","j","k",
        "l","o","q","r","t","u","v",
        "8","9","0",
    },
    {
        "f1","f4","f5","f7","f8","f11","f12",
        "insert","home","end","delete","page-up","page-down","caps-lock",
        "grave-accent","left-bracket","right-bracket","backslash","semicolon","apostrophe","comma",
        "period","slash","num-0","num-1","num-2","num-3","num-4",
        "num-5","num-6","num-7",
    },
    {
        "num-8","num-9","num-lock","num-multiply","num-divide","num-equal","num-decimal",
        "print-screen","f13","f14","f15","f16","f17","f18",
        "f19","f20","f21","f22","f23","f24","f25",
    },
}

-- Без окна VoxelCore не заполняет таблицу букв и функциональных клавиш
local keycode=vc and not vc.is_headless() and input.keycode
for _,keys in ipairs(banks) do
    for i,name in ipairs(keys) do
        keys[i]=(not keycode or keycode(name)>=0) and "key:"..name or false
    end
end

local function read(pressed,reserved,bank)
    local mask=0
    for i,name in ipairs(banks[bank]) do
        if name and name~=reserved and pressed(name) then mask=mask+2^(i-1) end
    end
    return mask
end

return function(pressed,reserved,pc)
    local first
    for bank=1,#banks do
        local mask=read(pressed,reserved,bank)
        if pc then pc:keyboard(mask,bank-1)
        elseif mask~=0 then return mask end
        if bank==1 then first=mask end
    end
    return first
end
