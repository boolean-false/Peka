-- Палитра и промежуточный буфер выделяются один раз на видеокарту
local Indexed={}
Indexed.__index=Indexed

function Indexed.new(memory,count)
    return setmetatable({memory=memory,count=count,colors=memory.allocate(768),
        pixels=memory.allocate(count*4)},Indexed)
end

function Indexed:palette(rgb)
    assert(#rgb==768,"Нужна палитра RGB из 256 цветов")
    self.memory.write(self.colors,0,rgb)
end

function Indexed:convert(cpu,address)
    local count=self.count
    assert(address>=0 and address<=cpu.size-count,"Кадр за пределами памяти")
    -- Код цвета - байт, поэтому смещение последнего канала не превышает 767
    local colors,pixels,indices=self.colors.bytes,self.pixels.bytes,cpu.owner.bytes
    for i=0,count-1 do
        local c=indices[address+i]*3
        local p=i*4
        pixels[p]=colors[c]
        pixels[p+1]=colors[c+1]
        pixels[p+2]=colors[c+2]
        pixels[p+3]=255
    end
    return self.memory.read(self.pixels,0,count*4)
end

return Indexed
