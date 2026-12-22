local ffi = require("ffi")
ffi.cdef[[void *memmove(void *dst, const void *src, size_t count);]]

local Block = {}
Block.__index = Block

-- fill и move получают позиции с единицы, read и write работают с адресами от нуля
function Block:fill(start,count,value)
    ffi.fill(self.bytes + start-1,count,value)
end

function Block:move(from,to,count)
    ffi.C.memmove(self.bytes + to-1,self.bytes + from-1,count)
end

local function allocate(size)
    return setmetatable({bytes=ffi.new("uint8_t[?]",size)},Block)
end

local function read(owner,address,count)
    return ffi.string(owner.bytes+address,count)
end

local function write(owner,address,data)
    ffi.copy(owner.bytes+address,data,#data)
end

return {allocate=allocate,read=read,write=write}
