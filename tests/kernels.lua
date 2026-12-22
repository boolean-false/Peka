-- Для каждого задания есть независимая прямая реализация. Она не имеет лимита CPU.
local int, band, bxor, shl, shr = bit.tobit,bit.band,bit.bxor,bit.lshift,bit.rshift
local kernels = {}
local function kernel(name,types,code,run)
    local k = {name=name,program={{types=types,params=1,result="i",code=code}},direct=run}
    kernels[#kernels+1] = k
    kernels[name] = k
    return k
end

kernel("sum","iii",{
    {"iconst",2,0},
    {"iconst",3,0},
    {"add",3,3,2},
    {"addi",2,2,1},
    {"blt",2,1,3},
    {"out",3},
    {"jmp",1}
},function(n)
    local s=0
    for i=0,n-1 do s=int(s+i) end
    return s
end)

kernel("mix","iiii",{
    {"iconst",2,0},
    {"iconst",3,1234567},
    {"shli",4,3,13},
    {"bxor",3,3,4},
    {"shri",4,3,17},
    {"bxor",3,3,4},
    {"shli",4,3,5},
    {"bxor",3,3,4},
    {"addi",2,2,1},
    {"blt",2,1,3},
    {"out",3},
    {"jmp",1}
},function(n)
    local x=1234567
    for i=1,n do
        x=bxor(x,shl(x,13))
        x=bxor(x,shr(x,17))
        x=bxor(x,shl(x,5))
    end
    return x
end)

kernel("rgba","iiiiii",{
    {"iconst",2,0},
    {"shli",3,1,2},
    {"iconst",4,-13643392},
    {"iconst",5,0},
    {"store32",4,2,0},
    {"load32",6,2,0},
    {"add",5,5,6},
    {"addi",4,4,773},
    {"addi",2,2,4},
    {"blt",2,3,5},
    {"out",5},
    {"jmp",1}
},function(n,m)
    local x,sum=-13643392,0
    for i=0,n*4-4,4 do
        m[i]=band(x,255)
        m[i+1]=band(shr(x,8),255)
        m[i+2]=band(shr(x,16),255)
        m[i+3]=band(shr(x,24),255)
        sum=int(sum+x)
        x=int(x+773)
    end
    return sum
end)

-- Выборка из текстуры 64x64 с фиксированной точкой и преобразованием по палитре.
kernel("texture","iiiiiiii",{
    {"iconst",2,0},
    {"iconst",3,0},
    {"iconst",4,1234567},
    {"iconst",5,0},
    {"shri",6,3,16},
    {"andi",6,6,63},
    {"shri",7,4,10},
    {"andi",7,7,4032},
    {"bor",6,6,7},
    {"load8",8,6,0},
    {"load8",8,8,4096},
    {"store8",8,2,4352},
    {"add",5,5,8},
    {"addi",3,3,87381},
    {"addi",4,4,-29307},
    {"addi",2,2,1},
    {"blt",2,1,5},
    {"out",5},
    {"jmp",1}
},function(n,m)
    local u,v,s=0,1234567,0
    for i=0,n-1 do
        local j=bit.bor(band(shr(u,16),63),band(shr(v,10),4032))
        local x=m[4096+m[j]]
        m[4352+i]=x
        s=int(s+x)
        u=int(u+87381)
        v=int(v-29307)
    end
    return s
end)

kernel("branch","iiiii",{
    {"iconst",2,0},
    {"iconst",3,0},
    {"iconst",4,128},
    {"load8",5,2,0},
    {"blt",5,4,8},
    {"add",3,3,5},
    {"jmp",9},
    {"bxor",3,3,5},
    {"addi",2,2,1},
    {"blt",2,1,4},
    {"out",3},
    {"jmp",1}
},function(n,m)
    local s=0
    for i=0,n-1 do
        local x=m[i]
        if x<128 then s=bxor(s,x) else s=int(s+x) end
    end
    return s
end)

kernel("calls","iiii",{
    {"iconst",2,0},
    {"iconst",3,0},
    {"call",4,2,2},
    {"add",3,3,4},
    {"addi",2,2,1},
    {"blt",2,1,3},
    {"out",3},
    {"jmp",1}
},function(n)
    local s=0
    local function mix(x) return bxor(int(x*37),shr(x,4)) end
    for i=0,n-1 do s=int(s+mix(i)) end
    return s
end).program[2] = {params=1,types="iii",result="i",code={
    {"muli",2,1,37},
    {"shri",3,1,4},
    {"bxor",2,2,3},
    {"ret",2},
}}

kernel("double","iiidddd",{
    {"iconst",2,0},
    {"dconst",4,1.25},
    {"dconst",5,0.99997},
    {"dconst",6,0.015625},
    {"dmul",4,4,5},
    {"dadd",4,4,6},
    {"addi",2,2,1},
    {"blt",2,1,5},
    {"dconst",7,10000.0},
    {"dmul",4,4,7},
    {"dtoi",3,4},
    {"out",3},
    {"jmp",1}
},function(n)
    local d = 1.25
    for i=1,n do d = d*0.99997+0.015625 end
    return math.floor(d*10000)
end)

kernel("fill","iii",{
    {"iconst",2,0},
    {"iconst",3,179},
    {"store8",3,2,0},
    {"addi",2,2,1},
    {"blt",2,1,3},
    {"out",2},
    {"jmp",1}
},function(n,m)
    for i=0,n-1 do m[i]=179 end
    return n
end)

kernel("copy","iii",{
    {"iconst",2,0},
    {"load8",3,2,0},
    {"store8",3,2,1048576},
    {"addi",2,2,1},
    {"blt",2,1,2},
    {"out",3},
    {"jmp",1}
},function(n,m)
    for i=0,n-1 do m[i+1048576]=m[i] end
    return m[n-1]
end)

-- Короткая гостевая функция с четырьмя чтениями, вызванная на каждый пиксель.
kernel("pixels","iiiii",{
    {"iconst",2,0},
    {"shli",3,1,2},
    {"iconst",4,0},
    {"call",5,2,2},
    {"add",4,4,5},
    {"addi",2,2,4},
    {"blt",2,3,4},
    {"out",4},
    {"jmp",1}
},function(n,m)
    local s=0
    local function sample(a)
        return shr((m[a]+m[a+1]+m[a+2]+m[a+3]),2)
    end
    for i=0,n*4-4,4 do s=int(s+sample(i)) end
    return s
end).program[2] = {params=1,types="iiiii",result="i",code={
    {"load8",2,1,0},{"load8",3,1,1},{"load8",4,1,2},{"load8",5,1,3},
    {"add",2,2,3},{"add",4,4,5},{"add",2,2,4},{"shri",2,2,2},{"ret",2},
}}

function kernels.memory(n,name,allocate)
    local size = name=="copy" and 1048576+n or n*4+4352
    local b = allocate(size)
    local m = b.bytes
    local state = 0x123456
    for i=0,size-1 do
        state = bxor(state,shl(state,13))
        state = bxor(state,shr(state,17))
        state = bxor(state,shl(state,5))
        m[i] = band(state,255)
    end
    return b
end

return kernels
