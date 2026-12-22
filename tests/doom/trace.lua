-- Платформа с D2_TRACE выводит одну строку перед каждым кадром
return function(serial)
    local last
    for line in serial:gmatch("D2T ([^\n]+)\n") do last=line end
    local v={}
    for n in assert(last,"Нет состояния игрока"):gmatch("%-?%d+") do v[#v+1]=tonumber(n) end
    assert(#v==11,"Неполное состояние игрока")
    return {tic=v[1],x=v[2],y=v[3],angle=v[4],ammo=v[5],map=v[6],menu=v[7],
            pause=v[8],forward=v[9],side=v[10],buttons=v[11]}
end
