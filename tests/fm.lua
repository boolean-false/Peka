-- Используем один искусственный тембр для проверки модели и настоящего микшера
local function word(x)
    return string.char(x%256,math.floor(x/256)%256,math.floor(x/65536)%256,math.floor(x/16777216)%256)
end
local function message(t,status,a,b)
    return word(t)..string.char(status,a,b,0)
end
return function(tail,modulated,voices)
    local events
    if voices then
        local notes={}
        for i=1,voices do notes[i]=message(0,144,43+i,90) end
        events=table.concat(notes)
    elseif tail then
        events=message(140,144,81,127)
    else
        events=message(0,176,10,0)..message(0,144,69,127)..message(35,176,10,127)
            ..message(70,176,10,64)..message(70,224,0,96)..message(105,128,69,0)
    end
    local tone=string.char(32,240,15,0,0,0)
    local bank=word(0)..(modulated and tone or string.rep("\0",6)).."\0"..tone..string.rep("\0",19)
    assert(#bank==36)
    return word(tail and 8 or 65543)..word(140)..word(tail and 154 or 140)
        ..word(28)..word(1)..word(64)..word(#events/8)..bank..events
end
