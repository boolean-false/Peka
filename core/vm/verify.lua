-- Изменение входных таблиц после проверки не должно менять загруженный код
local V = {}
local huge = math.huge

local function finite(n)
    return type(n) == "number" and n == n and n > -huge and n < huge
end

function V.i32(n)
    return finite(n) and n >= -2147483648 and n <= 2147483647 and n % 1 == 0
end

function V.bounded(n, low, high)
    return V.i32(n) and n >= low and n <= high
end

local function plain(t)
    return type(t) == "table" and getmetatable(t) == nil
end

local function size(t, low, high)
    assert(plain(t), "Ожидается массив без метатаблицы")
    local count = 0
    for k in next,t do
        assert(V.bounded(k,1,high), "Индекс вне допустимого диапазона")
        count = count + 1
    end
    assert(count >= low and count == #t, "Неверная длина массива")
    for j=1,count do assert(t[j] ~= nil, "Пропуск в массиве") end
    return count
end

local isa = require("vm.isa")
local schema, limits = isa.schema, isa.limits

local function operand(kind, v, f, num)
    if kind == "k" then return V.i32(v) end
    if kind == "n" then return finite(v) end
    if kind == "p" then return V.bounded(v,1,f.len) end
    if kind == "f" then return V.bounded(v,1,num) end
    return V.bounded(v,1,f.n) and (kind == "r" or f.types:sub(v,v) == kind)
end

local function check(ins, f, funcs, pc)
    local count = size(ins,2,5)
    local op, a, b, c = ins[1], ins[2], ins[3], ins[4]
    local form = schema[op]
    assert(form and #form + 1 == count, "Неизвестная операция или число операндов")
    for k=1,#form do
        assert(operand(form:sub(k,k),ins[k+1],f,#funcs), "Ошибка типа или индекса операнда")
    end
    if op == "call" or op == "calli" then
        local callee = funcs[op == "call" and b or ins[5]]
        assert(f.types:sub(a,a) == callee.result, "Неверный тип результата вызова")
        assert(f.types:sub(c,c+callee.params-1) == callee.types:sub(1,callee.params),
            "Неверное окно аргументов вызова")
    elseif op == "sys" then
        assert(V.bounded(b,0,65535),"Неверный номер устройства")
    elseif op == "ret" then
        assert(f.types:sub(a,a) == f.result, "Неверный тип возврата")
    elseif form:sub(1,2) == "rr" then
        assert(f.types:sub(a,a) == f.types:sub(b,b), "Разные типы регистров")
    end
    assert(pc < f.len or op == "ret" or op == "jmp" or op == "halt" or op == "trap" or op=="unwind", "Выход за конец функции")
    if op == "jmp" then
        f.start[a] = true
    elseif form:sub(3) == "p" then
        f.start[c] = true
    end
    if isa.actions[op] or op == "jmp" or form:sub(3) == "p" then
        f.start[pc+1] = true
    end
    -- Сохраняем только проверенные числа и код операции.
    return {op,a,b,c,ins[5]}
end

function V.program(input,checkpoint)
    local num = size(input,1,limits.functions)
    local funcs, total = {},0
    for i=1,num do
        local src = input[i]
        assert(plain(src), "Неверное описание функции")
        local types = src.types
        assert(type(types)=="string" and #types >= 1 and #types <= limits.registers
            and not types:find("[^id]"), "Неверные типы регистров")
        assert(V.bounded(src.params,0,#types), "Неверное число параметров")
        assert(src.result=="i" or src.result=="d", "Неверный тип функции")
        local len = size(src.code,1,limits.code)
        total = total + len
        assert(total <= limits.total, "Программа слишком велика")
        if checkpoint then checkpoint("header") end
        funcs[i] = {n=#types,types=types,params=src.params,result=src.result,len=len,
            signature=src.result..types:sub(1,src.params),code={},start={[1]=true},blocks={},finish={}}
    end
    local rounds=0
    for i,f in ipairs(funcs) do
        for pc=1,f.len do
            local ok, ins = pcall(check,input[i].code[pc],f,funcs,pc)
            if not ok then error("Функция "..i..", команда "..pc..". "..ins,0) end
            f.code[pc] = ins
            if ins[1]=="fround" or ins[1]=="fvalue" then rounds=rounds+1 end
            if checkpoint and pc%64==0 then checkpoint("verify") end
        end
        local first
        for pc=1,f.len do
            -- Ограничиваем длину прямого участка и работу до следующей точки выхода.
            if first and pc-first>=64 then f.start[pc]=true end
            if f.start[pc] then
                first = pc
                f.blocks[#f.blocks+1] = pc
            end
            f.finish[first] = pc
        end
        if checkpoint then checkpoint("blocks") end
    end
    return funcs,rounds
end

function V.arguments(f,args)
    assert(size(args,0,limits.registers) == f.params, "Неверное число аргументов")
    for k,v in ipairs(args) do
        assert(finite(v) and (f.types:sub(k,k) == "d" or V.i32(v)), "Неверный аргумент")
    end
end

return V
