-- Консольный хост M1. При запуске монтируем диск с записью только в память
local platform=dofile((arg[0]:match("^(.*[/\\])") or "./").."peka.lua")
local screen=require("machine.console")
local file=assert(io.open(assert(arg[1],"Укажите путь к загрузочному образу"),"rb"))
local sectors=262144
local data=file:read(sectors*512+1)
file:close()
assert(data and data:sub(1,4)=="D2B1","Нужен загрузочный диск D2B1")
local hdd=assert(platform.sectors.memory(data,sectors))
local now=0
local pc,pool=platform.boot({"d2_m1","d2_cpu100","d2_ram16",false,"d2_video",false,"d2_hdd","d2_fdd"},
    {hdd=hdd,settings=3,clock=function() return now end})
local first=2
if arg[first]=="--shift" then
    pc:keyboard(256)
    first=first+1
end

-- Время гостя не зависит от того, сколько человек набирал строку
local function run(line)
    if line then
        assert(#line<1024,"Длина строки превышает размер очереди")
        pc:input(line.."\r")
    end
    local left=100000000
    for _=1,24000 do
        if left<=0 then break end
        local state,n,info=pc:run(math.min(65536,left))
        left=left-n
        now=now+n/100000000
        if #pc.serial>0 then
            io.stderr:write(pc.serial)
            pc.serial=""
        end
        if state=="sleep" then
            now=now+info+.001
            if not pc.bios and pc.card and pc.card[0] and pc.card[0].active=="text" then
                return screen(pc):gsub("%s+$","")
            end
        elseif state=="power" then
            return nil
        elseif state=="halt" then
            assert(info==0,"Код возврата "..info)
            return nil
        elseif state~="frame" and state~="budget" then
            error("Остановка ПК  "..state.."  "..tostring(info))
        end
    end
    error("Нет ответа текстовой консоли в пределах бюджета. Для графики нужен видеовыход")
end

local function terminal()
    local ffi=require("ffi")
    ffi.cdef[[int isatty(int); int _isatty(int);]]
    local isatty=ffi.os=="Windows" and ffi.C._isatty or ffi.C.isatty
    return isatty(0)~=0 and isatty(1)~=0
end

local function session()
    local previous=run()
    pc:keyboard(0)
    if not previous then return end
    io.write(previous)
    local stdin=first>#arg
    local echo=stdin and terminal()
    while pc.textMode do
        if echo then io.write(" ") end
        io.flush()
        local line
        if stdin then
            line=io.read("*l")
        else
            line=arg[first]
            first=first+1
        end
        if not line then break end
        local current=run(line)
        if not current then break end
        -- При прокрутке экрана ищем видимый остаток предыдущего вывода
        local prefix=previous
        while prefix~="" and current:sub(1,#prefix)~=prefix do
            local _,pos=prefix:find("\n",1,true)
            prefix=pos and prefix:sub(pos+1) or ""
        end
        local fragment=current:sub(#prefix+1)
        if echo then
            -- Терминал уже показал введённую строку. В конвейере её печатает сам ПК
            local typed=fragment:match("^([^\n]*)\n")
            if typed and (typed==line or typed==" "..line) then fragment=fragment:sub(#typed+2) end
        elseif prefix=="" then
            io.write("\n")
        end
        io.write(fragment)
        previous=current
    end
    io.write("\n")
end

local ok,reason=pcall(session)
pool:clear()
if not ok then
    io.stderr:write(tostring(reason),"\n")
    os.exit(1)
end
