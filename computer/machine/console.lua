-- У локального шрифта своя таблица Unicode. Управляющие коды в терминал хоста не выводим
local function symbol(n)
    if n<32 or n>=127 and n<160 then return " " end
    if n>0x10ffff or n>=0xd800 and n<=0xdfff then n=0xfffd end
    if n<128 then return string.char(n) end
    local f=math.floor
    local tail=string.char(128+f(n/64)%64,128+n%64)
    if n<2048 then return string.char(192+f(n/64),128+n%64) end
    if n<65536 then return string.char(224+f(n/4096))..tail end
    return string.char(240+f(n/262144),128+f(n/4096)%64)..tail
end

local function code(s,i)
    local a,b,c=s:byte(i,i+2)
    return a+b*256+(c%32)*65536
end

return function(pc)
    local out=pc and pc.card and pc.card[0]
    local mode=out and out.text
    if not mode or not mode.cells then return "" end
    local rows,chars={},{}
    local map=out.charset or ""
    for i=1,#map,4 do chars[(i-1)/4]=symbol(code(map,i)) end
    local cells=mode.cells
    for y=0,mode.h-1 do
        local row={}
        for x=0,mode.w-1 do
            local i=(mode.w*y+x)*mode.size+1
            local flags=mode.size==2 and 32 or cells:byte(i+2)
            if bit.band(flags,64)==0 then
                local ch
                if bit.band(flags,32)~=0 then ch=chars[cells:byte(i)] or " "
                else ch=symbol(code(cells,i)) end
                local mark=mode.size==16 and code(cells,i+4) or 0
                row[#row+1]=mark==0 and ch or ch..symbol(mark)
            end
        end
        rows[#rows+1]=table.concat(row):gsub("%s+$","")
    end
    return table.concat(rows,"\n")
end
