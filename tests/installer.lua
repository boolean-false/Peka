-- Распознаём состояние по кнопкам и цвету сообщения в реальном кадре установщика
return function(pc)
    if not pc or pc.bios or pc.inputMode~=11 or pc.width~=640 or not pc.frame then return end
    local function pixel(x,y)
        local pos=1+4*(y*640+x)
        return pc.frame:sub(pos,pos+2)
    end
    local accent=string.char(245,176,117)
    if pixel(140,58)~=accent or pixel(502,312)~=accent then return end
    local function warning()
        for y=228,243 do
            local pos=1+4*(y*640+125)
            if pc.frame:sub(pos,pos+1499):find(string.char(200,93,66),1,true) then return true end
        end
    end
    if pixel(379,312)==accent then return warning() and "error" or "done" end
    if pixel(334,312)==string.char(242,234,221) then return "choose" end
    return warning() and "format" or "update"
end
