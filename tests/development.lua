-- Гость загружается с BIOS. Проверка не перехватывает вызовы файлов и процессов
local lab=require("platforms.standalone.peka")
local hardware=require("machine.hardware")
local Disk=require("machine.sectors")
local bus=require("machine.bus")
local screen=require("machine.console")
local installer=require("tests.installer")
local function read(path)
    local f=assert(io.open(path,"rb"))
    local data=f:read("*a")
    f:close()
    return data
end
local function disk(base,n,readonly)
    return assert(Disk.memory(base or "",n,readonly))
end
local function remount(d)
    if not d then return end
    local store=d.store
    store.fresh=d.generation<0
    return assert(Disk.open(store,d.sectors))
end
local function dump(d,path)
    local f=assert(io.open(path,"wb"))
    local limit=Disk.limit
    for i=0,d.sectors-1,limit do
        local data=assert(d:transfer(i,math.min(limit,d.sectors-i)))
        if data:find("[^%z]") then
            assert(f:seek("set",i*512))
            assert(f:write(data))
        end
    end
    assert(f:close())
end

local base="build/dev/"
local config=assert(hardware.configure({"d2_m1","d2_cpu100","d2_ram16",false,"d2_video","d2_fm","d2_hd32","d2_fdd"}))
local pool=lab.pool.new(lab.vm.prepare(read("build/programs/bios.d2")))
local now=0
local hd,fd
local pc,played,seen
local function boot(floppy)
    if pc then hd,fd=remount(hd),remount(fd) end
    pool:clear()
    pc=pool:acquire("development")
    pc.hardware=config
    pc.rtc=function() return 32400 end
    pc.sound=require("machine.sound").new({
        stream=function(rate,samples)
            if played and rate>0 and samples:find("[^%z]") then played=played+1 end
            return 1,function() end
        end,
        stop=function() end
    })
    pc:startClock(function() return now end)
    pc.bus=bus.new(pc,config,hd,fd)
    pc.bios={pool=pool,loader=lab.vm.loader,settings=floppy and 2 or 3}
end
local function run(command,typing,allow_sleep,interrupt)
    local t,cycles,progress=os.clock(),0,0
    now=now+0.02
    if command then pc:input(typing and command or command.."\r") end
    for turn=1,300000 do
        local status,n,info=pc:run(131072)
        now=now+n/100000000
        cycles=cycles+n
        if cycles-progress>50000000 then
            progress=cycles
            print("D2_BUILD",cycles,screen(pc):match("([^\n]*%S)%s*$") or "...")
            io.flush()
        end
        if interrupt and cycles>=interrupt then
            pc:input(3)
            interrupt=nil
        end
        if status=="frame" and allow_sleep and installer(pc) then return end
        if status=="sleep" then
            now=now+info+0.01
            if not pc.bios and pc.textMode and pc.card and pc.card[0] then
                local busy=false
                for _,job in pairs(pc.system.slots) do
                    if job.rights~=0 and job.wake then busy=true end
                end
                if not busy or allow_sleep then
                    local action=not command and "BIOS" or typing and "ввод" or command
                    print(("D2_DEV  %s  %d  %.3f"):format(action,cycles,os.clock()-t))
                    io.flush()
                    return
                end
            end
        elseif status=="frame" and seen and pc.width==320 and pc.height==200 and pc.frame then
            local pixel=(149*320+20)*4+1
            if pc.frame:sub(pixel,pixel+2)==string.char(250,174,80) then seen=seen+1 end
        elseif status~="budget" and status~="frame" then
            error(status.." "..tostring(info).."\n"..pc.serial.."\n"..screen(pc))
        end
    end
    error("Истёк бюджет команды "..tostring(command).."\n"..screen(pc))
end
local function desktop(key,name)
    local before,until_time=pc.frames,now+4
    if key then pc:input(key) end
    local last=now
    repeat
        local state,n,delay=pc:run(65536)
        now=now+n/100000000
        if state=="sleep" then
            now=now+delay+0.001
        else
            assert(state=="frame" or state=="budget",state)
            if state=="frame" then last=now end
        end
    -- Два опроса стола после последнего кадра нужны для ответа приложения
    until (state=="sleep" and pc.frames~=before and pc.inputMode==11 and now-last>=.12) or now>=until_time
    assert(pc.inputMode==11 and pc.width>=640 and pc.frame and pc.frames~=before,screen(pc))
    if name then
        local f=assert(io.open(base..name..".rgba","wb"))
        f:write(pc.frame)
        f:close()
        print("D2_DEV",name,pc.width,pc.height)
    end
end
local function check(want)
    local text=screen(pc)
    assert(text:find(want,1,true),"Нет текста "..want.."\n"..text)
end

local function area(x,y,w,h)
    local rows={}
    for row=y,y+h-1 do
        local p=(row*pc.width+x)*4
        rows[#rows+1]=pc.frame:sub(p+1,p+4*w)
    end
    return table.concat(rows)
end

local function gotoFolder(path)
    desktop(12)
    desktop(path.."\r")
end

local function copyFolder(source,destination)
    desktop("desk\r")
    desktop(0x110012)
    desktop(13)
    gotoFolder(source)
    desktop(6)
    desktop("mayak\r")
    desktop(0x110004)
    desktop(3)
    gotoFolder(destination)
    desktop(22)
end

local function consoleBoot()
    boot()
    pc:keyboard(256)
    run()
    pc:keyboard(0)
    check("C:/>")
end

local function install()
    hd=disk("",config.hdd)
    boot(true)
    run(nil,true,true)
    assert(installer(pc)=="choose")
    run(13,true,true)
    assert(installer(pc)=="format")
    run("y",true,true)
    assert(installer(pc)=="done")
    fd=nil
    consoleBoot()
    assert(pc.bus.source.kind==5)
end
if arg[1]=="blank" then
    fd=disk(read(base..arg[2]),32768,true)
    install()
else
    hd=disk(read(base..assert(arg[1],"Укажите образ HDD")),config.hdd)
    if arg[2] then fd=disk(arg[2]=="blank" and "" or read(base..arg[2]),arg[2]=="blank" and 2880 or 32768) end
    consoleBoot()
end
for line in io.lines() do
    if line:sub(1,1)=="?" then check(line:sub(2))
    elseif line=="@ok" then
        local text=screen(pc)
        for _,error in ipairs({"Код завершения","Ошибка","Неизвестная","Не найдено   ",
                               "Выполнение прервано","Программа остановлена"}) do
            assert(not text:find(error,1,true),text)
        end
    elseif line:sub(1,8)=="@insert " then
        local name,content=line:match("^@insert (%S+) (.+)$")
        run("edit "..name,false,true)
        check("Pek Edit")
        run(content.."\r",true,true)
        run(0x11000a,true,true)
        run(27,true)
    elseif line=="@edit" then
        local function key(k) run(k,true,true) end
        run("edit check.c",false,true)
        check("Pek Edit")
        key("#include <stdio.h>\rint main(void) {\r    puts(name);\r    return 0;\r}")
        key(0x11000f)
        check("Не объявлено имя name")
        check("Стр     3")
        key('    char *name="EDITOR OK";\r')
        key(0x11000d)
        check("EDITOR OK")
        check("для возврата")
        key(13)
        check("Программа завершена")
        key(27)
        run("check.d2")
        check("EDITOR OK")
        run("edit loop.c",false,true)
        key("int main(void){for(;;){}}")
        run(0x11000d,true,true,5000000)
        check("Выполнение прервано")
        key(27)
        check("C:/>")
        run("type loop.c")
        check("for(;;)")
        run("edit check.lua",false,true)
        key("local n = 6\r!print(n * 7)")
        key(0x11000f)
        check("Стр     2")
        key(0x110006)
        key(0x11000d)
        check("42")
        check("для возврата")
        key(13)
        key(27)
        check("C:/>")
    elseif line=="@desk" then
        desktop("apps/dev/code.d2 EX/HELLO.C\r","source")
        local source=area(116,105,260,32)
        desktop(11)
        assert(source~=area(116,105,260,32),"Строка не закомментирована")
        desktop(11)
        desktop(0x110004)
        assert(source==area(116,105,260,32),"Повторное комментирование изменило исходник")
        desktop(0x110003)
        local empty=area(116,105,260,32)
        desktop(11)
        assert(empty~=area(116,105,260,32),"В пустой строке не появился комментарий")
        desktop(11)
        assert(empty==area(116,105,260,32),"Вместо пустой строки остался комментарий")
        desktop(0x110002)
        desktop(4)
        assert(source~=area(116,105,260,32),"Строка не продублирована")
        desktop(26)
        desktop("X")
        local status=area(72,304,200,16)
        local first=area(116,105,128,16)
        desktop(0x11000f,"error")
        assert(status~=area(72,304,200,16) and first~=area(116,105,128,16),
            "Код не показал причину ошибки и строку")
        desktop(26)
        desktop(0x11000d,"output")
    elseif line=="@notes" then
        seen,played=0,0
        run("notes")
        assert(played==8 and seen>0,"FM "..played.."  изображение "..seen.."\n"..screen(pc))
        played,seen=nil,nil
    elseif line=="@window" then
        desktop("counter\r","window")
        local function counter() return area(230,159,180,30) end
        local before=counter()
        desktop(32,"clicked")
        local after=counter()
        assert(after~=before,"Окно не обработало пробел")
        desktop(32)
        assert(counter()~=after,"Значение счётчика не изменилось")
        consoleBoot()
        desktop("counter.lua\r")
        assert(counter()==before,"Окна до и после сборки Lua различаются")
        desktop(32)
        assert(counter()==after,"После сборки Lua отличается реакция на ввод")
        consoleBoot()
        run("edit ex/window.c",false,true)
        check("Pek Edit")
        desktop(0x11000d)
        assert(counter()==before,"Окна C и Lua различаются при открытии")
        desktop(32)
        assert(counter()==after,"Окна C и Lua различаются после ввода")
    elseif line=="@restart" then
        consoleBoot()
    elseif line=="@session" then
        run("echo C:/ex/menu.d2 > autoexec.bat")
        boot()
        run(nil,true,true)
        check("В консоль")
        desktop("1\r")
        assert(pc.system.slots[5],"Из своей оболочки не открылось окно Гайда")
        desktop(0x110012)
        desktop(0x110002)
        desktop(0x110002)
        run(13,true,true)
        check("Выбор")
        run("0")
        check("C:/>")
        consoleBoot()
        check("AUTOEXEC.BAT пропущен")
    elseif line=="@bare" then
        boot(true)
        run(nil,true,true)
        check("Моё ядро")
        assert(not next(pc.system.slots),"Пример запущен под управлением PekOS")
        run("Мир",true,true)
        check("Мир")
        fd=nil
        consoleBoot()
    elseif line=="@exportapp" then
        -- Двоичный файл из шага @window. Описание и ярлык задаёт сам игрок
        run("mkdir c:/temp/mayak")
        run("copy c:/ex/window.d2 c:/temp/mayak/mayak.d2")
        run("cd c:/ex")
        run("cc icon.c -o icon.d2")
        run("icon")
        check("Готово   mayak.bmp")
        desktop("desk\r")
        desktop(0x110012)
        desktop(13)
        gotoFolder("C:/temp/mayak")
        desktop(0x110004)
        desktop(16)
        desktop("Маяк")
        desktop(9)
        desktop("C:/ex/mayak.bmp")
        desktop(9,"properties")
        desktop(9)
        desktop(13) -- Ярлык и переносимый значок создаются за одно действие
        consoleBoot()
        run("type home/desktop/mayak.lnk")
        check("mayak.d2")
        copyFolder("C:/temp","A:/")
    elseif line=="@receiveapp" then
        run("install a:/series.pek",false,true)
        check("Без подписи")
        run("y",true)
        check("Установка завершена")
        run("apps/series/series.lua 20")
        check("1 + ... + 20 = 210")
        run("install a:/hello.pek",false,true)
        check("Без подписи")
        run("y",true)
        check("Установка завершена")
        run("apps/start/start")
        check("Привет из PekOS!")
        copyFolder("A:/","C:/apps")
        pc.bus:replace(nil)
        fd=nil
        desktop(0x110012)
        for i=1,4 do desktop(0x110003) end
        desktop(13)
        desktop("м","programs")
        assert(area(192,90,387,200):find("\204\051\000",1,true),"Значок не перенесён с программой")
        desktop(13)
        local before=area(230,159,180,30)
        desktop(32)
        assert(before~=area(230,159,180,30),"Программа из папки не запустилась без дискеты")
        consoleBoot()
        run("type apps/mayak/package.app")
        check("entry=mayak.d2")
        check("title=Маяк")
        check("icon=icon.bmp")
    elseif line=="@reboot" then install()
    elseif line=="@transfer" then
        local program=remount(fd)
        fd=disk(read(base.."../os-boot.img"),32768,true)
        install()
        fd=program
        pc.bus:replace(fd)
    elseif line=="@setup" then
        run("cls")
        run("a:/setup",false,true)
        check("Peka Dev")
        check("Y / Esc")
        run("y",true)
        check("Установка завершена")
    elseif line=="@blank" or line=="@blank16" then
        fd=disk("",line=="@blank" and 2880 or 32768)
        pc.bus:replace(fd)
    elseif line=="@eject" then
        pc.bus:replace(nil)
        fd=nil
    elseif line=="@desktop" then
        desktop("desk\r","desktop")
        desktop(0x110012)
        desktop(0x110003)
        desktop(13)
        desktop("ver\r","version")
        -- Эти пакеты также собраны гостевым CC. Проверяем чтение ресурсов после установки
        desktop(23)
        desktop(0x110009)
        assert(pc.system.slots[4],"Гайд не запустился в собранной системе")
        desktop(13)
        assert(pc.system.slots[5],"Из первой статьи не открылась галерея")
        desktop(0x11000c)
        assert(pc.system.slots[6],"Исходник примера не открылся без Dev")
    elseif line:sub(1,8)=="@insert:" then
        fd=disk(read(base..line:sub(9)),32768,true)
        pc.bus:replace(fd)
    elseif line:sub(1,7)=="@write " then
        run("format a: /image "..line:sub(8),false,true)
        check("Удалить все данные")
        run("y",true)
        check("Образ записан")
    elseif line:sub(1,9)=="@protect " then
        local generation=fd.generation
        run("format a: /image "..line:sub(10),false,true)
        check("Удалить все данные")
        run(27,true)
        assert(fd.generation==generation,"Отмена изменила дискету")
        run("format a: /image "..line:sub(10),false,true)
        run("y",true)
        check("Неверное имя или формат")
        assert(fd.generation==generation,"Ошибочный образ затронул дискету")
    elseif line:sub(1,6)=="@save " then dump(hd,base..line:sub(7))
    elseif #line>0 then run(line) end
end
pool:clear()
assert(pool.bytes==0)
