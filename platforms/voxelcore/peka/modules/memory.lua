-- Методы Bytearray в движке нумеруют позиции с единицы
local function allocate(size)
    local owner=Bytearray(size)
    owner:fill(1,size,0)
    return owner
end

local function read(owner,address,count)
    if address==0 and count==#owner then return Bytearray_as_string(owner) end
    return Bytearray_as_string(owner:slice(address+1,count))
end

local function write(owner,address,data)
    Bytearray(data):copy(1,owner,address+1,#data)
end

return {allocate=allocate,read=read,write=write}
