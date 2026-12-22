local actions = require("vm.isa").actions
local high = require("vm.integer").high
-- Покомандный исполнитель. Память читается и пишется по байту, адрес не оборачивается.
local int, band, bor, bxor = bit.tobit, bit.band, bit.bor, bit.bxor
local shl,shr,sar = bit.lshift,bit.rshift,bit.arshift
local floor,ceil = math.floor,math.ceil
local float=require("vm.float")
local width = {load8=1,load8s=1,load16=2,load16s=2,load32=4,store8=1,store16=2,store32=4,
               loadf64=8,storef64=8}

local function trunc(x)
    return x < 0 and ceil(x) or floor(x)
end

local function u32(x)
    return x < 0 and x+4294967296 or x
end

local function multiply(x,y)
    -- Сумма остаётся точной и для двух максимальных i32.
    return int(x * (y%65536) + ((x%65536)*floor(y/65536)%65536)*65536)
end

local function interpret(f, r, m, size, pc, fuel)
    local code = f.code
    repeat
        local ins = code[pc]
        local op,a,b,c = ins[1],ins[2],ins[3],ins[4]
        local nextpc = pc+1
        fuel = fuel-1
        if op == "addi" then r[a] = int(r[b]+c)
        elseif op == "add" then r[a] = int(r[b]+r[c])
        elseif op == "sub" then r[a] = int(r[b]-r[c])
        elseif op == "mul" then r[a] = multiply(r[b],r[c])
        elseif op == "muli" then r[a] = multiply(r[b],c)
        elseif op == "mulh" or op == "mulhu" then
            r[a] = high(r[b],r[c],op=="mulhu")
        elseif op == "udiv" or op == "urem" then
            local x,y = u32(r[b]),u32(r[c])
            if y == 0 then return pc,fuel,"division" end
            local q = floor(x/y)
            r[a] = int(op == "udiv" and q or x-q*y)
        elseif op == "div" or op == "rem" then
            local x,y = r[b],r[c]
            if y == 0 then return pc,fuel,"division" end
            local q = trunc(x/y)
            r[a] = int(op == "div" and q or x-q*y)
        elseif op == "band" then r[a] = band(r[b],r[c])
        elseif op == "bor" then r[a] = bor(r[b],r[c])
        elseif op == "bxor" then r[a] = bxor(r[b],r[c])
        elseif op == "shl" then r[a] = shl(r[b],r[c])
        elseif op == "shr" then r[a] = int(shr(r[b],r[c]))
        elseif op == "sar" then r[a] = sar(r[b],r[c])
        elseif op == "andi" then r[a] = band(r[b],c)
        elseif op == "shli" then r[a] = shl(r[b],c)
        elseif op == "shri" then r[a] = int(shr(r[b],c))
        elseif op == "sari" then r[a] = sar(r[b],c)
        elseif op == "mov" then r[a] = r[b]
        elseif op == "iconst" or op == "dconst" then r[a] = b
        elseif op == "dadd" then r[a] = r[b]+r[c]
        elseif op == "dsub" then r[a] = r[b]-r[c]
        elseif op == "dmul" then r[a] = r[b]*r[c]
        elseif op == "ddiv" then r[a] = r[b]/r[c]
        elseif op == "fround" then r[a]=float.round(r[b])
        elseif op == "fbits" then r[a]=float.bits(r[b])
        elseif op == "fvalue" then r[a]=float.value(r[b])
        elseif op=="sin" then r[a]=math.sin(r[b])
        elseif op=="cos" then r[a]=math.cos(r[b])
        elseif op=="tan" then r[a]=math.tan(r[b])
        elseif op=="atan" then r[a]=math.atan(r[b])
        elseif op=="floor" then r[a]=math.floor(r[b])
        elseif op=="ceil" then r[a]=math.ceil(r[b])
        elseif op=="atan2" then r[a]=math.atan2(r[b],r[c])
        elseif op=="pow" then r[a]=r[b]^r[c]
        elseif op == "sqrt" then r[a] = math.sqrt(r[b])
        elseif op == "itod" then r[a] = r[b]+0.0
        elseif op == "dtoi" then
            local x = trunc(r[b])
            if not (x >= -2147483648 and x <= 2147483647) then return pc,fuel,"conversion" end
            r[a] = int(x)
        elseif op == "blt" then if r[a] < r[b] then nextpc = c end
        elseif op == "bge" then if r[a] >= r[b] then nextpc = c end
        elseif op == "beq" then if r[a] == r[b] then nextpc = c end
        elseif op == "bne" then if r[a] ~= r[b] then nextpc = c end
        elseif op == "bltu" then if u32(r[a]) < u32(r[b]) then nextpc = c end
        elseif op == "bgeu" then if u32(r[a]) >= u32(r[b]) then nextpc = c end
        elseif op == "jmp" then nextpc = a
        elseif actions[op] then return pc,fuel,op
        else
            local addr,n = r[b]+c,width[op]
            if addr < 0 or addr > size-n then return pc,fuel,"memory" end
            if op=="loadf64" then r[a]=float.load(m,addr)
            elseif op=="storef64" then float.store(m,addr,r[a])
            elseif op == "store8" or op == "store16" or op == "store32" then
                local x = r[a]
                for j=0,n-1 do
                    m[addr+j] = x%256
                    x = floor(x/256)
                end
            else
                local x = 0
                for j=n-1,0,-1 do x = x*256 + m[addr+j] end
                if op == "load8s" and x >= 128 then x = x-256 end
                if op == "load16s" and x >= 32768 then x = x-65536 end
                r[a] = int(x)
            end
        end
        pc = nextpc
    until fuel == 0 or (f.fast and f.start[pc])
    return pc,fuel
end

return interpret
