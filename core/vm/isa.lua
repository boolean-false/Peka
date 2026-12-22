-- Индекс пары задаёт номер команды. Список читает и компилятор
-- i,d,r - номера регистров, k,n - литералы, p,f - номер команды и функции
local instructions = {
    {"iconst","ik"}, {"dconst","dn"}, {"mov","rr"},
    {"add","iii"}, {"sub","iii"}, {"mul","iii"}, {"div","iii"}, {"rem","iii"},
    {"band","iii"}, {"bor","iii"}, {"bxor","iii"}, {"shl","iii"}, {"shr","iii"}, {"sar","iii"},
    {"addi","iik"}, {"muli","iik"}, {"andi","iik"}, {"shli","iik"}, {"shri","iik"}, {"sari","iik"},
    {"dadd","ddd"}, {"dsub","ddd"}, {"dmul","ddd"}, {"ddiv","ddd"},
    {"sqrt","dd"}, {"itod","di"}, {"dtoi","id"},
    {"load8","iik"}, {"load16","iik"}, {"load32","iik"},
    {"load8s","iik"}, {"load16s","iik"}, {"store8","iik"}, {"store16","iik"}, {"store32","iik"},
    {"beq","rrp"}, {"bne","rrp"}, {"blt","rrp"}, {"bge","rrp"}, {"bltu","iip"}, {"bgeu","iip"},
    {"jmp","p"}, {"call","rfr"}, {"ret","r"}, {"out","i"},
    {"udiv","iii"}, {"urem","iii"}, {"mulh","iii"}, {"mulhu","iii"},
    {"calli","rirf"}, {"sys","iki"}, {"move","iii"}, {"fill","iii"},
    -- С версии 3 читаем и пишем восемь байт IEEE 754. Тип адреса остаётся i32
    {"loadf64","dik"}, {"storef64","dik"}, {"halt","i"}, {"trap","k"},
    -- Версия 4. Число binary32 живёт в d, двоичное представление помещается в i
    {"fround","dd"}, {"fbits","id"}, {"fvalue","di"},
    {"sin","dd"}, {"cos","dd"}, {"tan","dd"}, {"atan","dd"}, {"floor","dd"}, {"ceil","dd"},
    {"atan2","ddd"}, {"pow","ddd"}, {"capture","ii"}, {"unwind","ii"}
}

local names, ids, schema = {}, {}, {}
for id, entry in ipairs(instructions) do
    local name = entry[1]
    assert(not ids[name] and id <= 255)
    names[id], ids[name], schema[name] = name, id, entry[2]
end
return {
    names=names, ids=ids, schema=schema,
    actions={call=true, calli=true, ret=true, out=true, sys=true, move=true, fill=true, halt=true, trap=true, capture=true, unwind=true},
    limits={functions=4096, registers=64, code=4096, total=262144,
            file=4194304, ram=67108864, depth=1024, grant=67108864},
    magic="D2IR\2", magic3="D2IR\3", lastV2=53, magic4="D2IR\4", lastV3=57, chunk=64
}
