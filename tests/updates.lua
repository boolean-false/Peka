-- Отдельные диски для командной строки и рабочего стола
return function(n,m,k,view,prompt,wait)
    local screen=require("peka:machine/console")
    local ethernet=require("peka:ethernet")
    local live=os.getenv("PEK_LIVE")=="yes"
    local current=os.getenv("PEK_CURRENT")=="yes"
    local preview=os.getenv("PEK_PREVIEW")
    local version=os.getenv("PEK_VERSION")
    local pointer=require("peka:machine/pointer")
    local pc=n.pc
    local apps=os.getenv("PEK_APPS")
    local requests=0
    local port=preview or (not live and apps)
    if port then
        local Net=require("peka:machine/network")
        local original=Net.command
        local from=preview and "https://boolean%-false%.github%.io/Peka/" or "https://apps%.test/"
        function Net.command(nic,pid,op,fd,arg,data,cap)
            if op==20 then
                local count
                data,count=data:gsub(from,"http://127.0.0.1:"..port.."/",1)
                assert(count==1,"Запрос за пределы стенда")
                requests=requests+1
            end
            return original(nic,pid,op,fd,arg,data,cap)
        end
    end
    local function expect(text)
        wait(text,function() return screen(pc):find(text,1,true) end,pc,live and 30 or 6)
    end
    local function command(line,expected)
        local before=pc.frames
        pc:input(line.."\r")
        wait(line,function()
            local q=pc.textQueue
            return pc.frames>before and (not q or q.first==q.last)
        end,pc,live and 30 or 8)
        prompt(pc,expected)
    end
    local function update()
        command("cls",nil)
        pc:input("update\r")
        expect("Загрузить и установить")
        pc:input("y")
    end
    local function allow(consent)
        if live and not preview then
            assert(consent.host=="boolean-false.github.io" and consent.port==443)
        else
            assert(consent.host=="127.0.0.1")
        end
        assert(ethernet.decide(k,consent.id,true))
    end
    local function restart(key)
        local previous=pc
        pc=wait("Перезагрузка после обновления",function()
            for _,nic in ipairs(view().peers) do
                if nic.key==key and nic.pc and nic.pc~=previous then return nic.pc end
            end
        end,pc,8)
        pc:keyboard(256)
        prompt(pc,"PekOS  "..version)
        pc:keyboard(0)
    end
    pc:keyboard(256)
    m.pc:keyboard(256)
    prompt(pc)
    prompt(m.pc)
    pc:keyboard(0)
    m.pc:keyboard(0)
    local function install(id)
        pc:input("install "..id.."\r")
        wait("Установка "..id,function()
            local consent=view().request
            if consent then allow(consent) end
            return screen(pc):find("Загрузить и установить",1,true)
        end,pc,30)
        pc:input("y")
        prompt(pc,"Установка завершена")
    end
    local game=os.getenv("PEK_GAME_ID")
    local function install_dev()
        install("dev")
        command("cc ex/hello.c -o hi.d2","-o hi.d2")
        command("hi","Привет из PekOS!")
        command("update dev","Установлена последняя версия Peka Dev")
        print("D2_OK",preview and "Peka Dev до публикации" or "Peka Dev с GitHub Pages","Сборка и запуск на C без пака Dev")
    end
    if game or (apps and (not live or current)) then
        local function answer(line,question,ok,expected)
            command("cls")
            pc:input(line.."\r")
            expect(question)
            pc:input(ok and "y" or 27)
            prompt(pc,expected)
        end
        local function enter(input)
            local before=pc.frames
            pc:input(input)
            wait("Рабочий стол",function()
                local q=pc.textQueue
                return pc.frames>before and pc.inputMode==11 and (not q or q.first==q.last)
            end,pc,6)
        end
        local function menu(item)
            enter(0x110012)
            for i=2,item do enter(0x110003) end
            enter(13)
        end
        local function press(x,y)
            pointer.push(pc,x,y,1,0)
            pointer.push(pc,x,y,0,0)
        end
        local function click(x,y)
            local before=pc.frames
            press(x,y)
            wait("Нажатие",function() return pc.frames>before end,pc,6)
        end
        local function ready()
            local idle
            wait("Получение списка",function()
                if view().request then allow(view().request) end
                for id in pairs(pc.system.slots) do
                    if id>=4 then idle=nil return end
                end
                idle=idle or pc:seconds()
                return pc:seconds()-idle>.10
            end,pc,live and 30 or 12)
        end
        local function shot(name)
            file.write_bytes("export:apps-"..name..".bin",Bytearray(pc.frame))
        end
        local function leave()
            enter(0x110012)
            enter(0x110002)
            enter(0x110002)
            pc:input(13)
            wait("Выход в консоль",function() return pc.inputMode==1 end,pc)
            prompt(pc)
        end
        if game then
            enter("desk\r")
            menu(5)
            click(123,103)
            ready()
            click(528,72)
            ready()
            enter(game:match("[^.]+$"))
            click(526,322)
            ready()
            shot("game")
            -- При первом запуске распаковка данных идёт без перерисовки каталога
            local started=time.precise_time()
            press(526,322)
            local first,elapsed
            wait("Запуск из каталога "..game,function()
                if pc.width==320 and pc.height==200 and (pc.video8 or pc.frame) then
                    if not first then first,elapsed=pc.frames,time.precise_time()-started end
                    return pc.frames-first>=3
                end
            end,pc,15)
            print("D2_OK",game,"Установка и запуск из окна Программы",pc.width,pc.height,
                ("Первый кадр за %.2f с"):format(elapsed))
            return
        end
        if live then
            install_dev()
            if preview then
                pc=m.pc
                answer("install first.pek","Установить на C:",true,"Установка завершена")
                command("echo player-88 > ex/hello.c")
                enter("desk\r")
                menu(5)
                click(123,103)
                ready()
                click(528,72)
                ready()
                shot("dev")
                click(113,133)
                click(526,322)
                ready()
                click(123,103)
                shot("dev-result")
                enter(23)
                leave()
                command("type apps/dev/package.app","version="..os.getenv("DEV_VERSION"))
                command("type ex/hello.c","player-88")
                command("ver","PekOS "..version)
                print("D2_OK","Обновление Dev с рабочего стола сохранило рабочий пример и версию PekOS")
            end
            return
        end
        pc:input("update --catalog\r")
        allow(wait("Разрешение HTTP",function() return view().request end,pc))
        prompt(pc,"Программ   22")
        answer("update --add https://apps.test/personal","Отпечаток ключа",false)
        command("update --cache","Программ   22")
        answer("update --add https://apps.test/personal","Отпечаток ключа",true,"Источник добавлен")
        local last=requests
        command("update --cache","Программ   42")
        assert(requests==last,"Офлайн-каталог вышел в сеть")
        print("D2_OK","Два каталога по 20 приложений, одиночный выпуск, отмена и чтение без сети")
        answer("install community.test","Загрузить и установить",true,"Установка завершена")
        command("type apps/test/data","1.0.0")
        command("echo player-77 > apps/test/save.txt")
        command("update --apps","1.1.0")
        command("update community.test","Адрес или ключ издателя не совпадает")
        command("type apps/test/data","1.0.0")
        answer("update community.test","Загрузить и установить",false)
        command("type apps/test/data","1.0.0")
        command("echo theme=custom > apps/test/custom.ini")
        answer("update community.test","Загрузить и установить",true,"уже существует")
        command("cls")
        command("type apps/test/data","1.0.0")
        command("type apps/test/custom.ini","theme=custom")
        command("del apps/test/custom.ini")
        answer("update --all","Загрузить и установить",true,"Установка завершена")
        command("cls")
        command("type apps/test/data","1.1.0")
        command("type apps/test/save.txt","player-77")
        print("D2_OK","Отклонены смена ключа и отменённая версия, настройки сохранены при обновлении")
        answer("install test","Загрузить и установить",true,"Установка завершена")
        command("type apps/peka.test/package.app","id=peka.test")
        command("update test","Установлена последняя версия")
        answer("install flat.test","Загрузить и установить",true,"Установка завершена")
        command("type apps/flat.test/data","1.0.0")
        answer("update --remove https://apps.test/community","Убрать источник",true,"Источник удалён")
        command("update --cache","Программ   22")
        command("type apps/test/data","1.1.0")
        print("D2_OK","Два одинаковых имени программ и отключение источника без удаления")
        command("cls")
        pc:input("install https://apps.test/direct/index.bin\r")
        expect("Отпечаток ключа")
        pc:input("y")
        expect("Загрузить и установить")
        pc:input("y")
        prompt(pc,"Установка завершена")
        command("update direct.test","Установлена последняя версия")
        answer("update --remove https://apps.test/direct/index.bin","Убрать источник",true,"Источник удалён")
        command("update --cache","Программ   22")
        print("D2_OK","Установка по ссылке подключает обновления только этой программы")
        pc=m.pc
        local disk=pc.bus.hdd.disk
        local original=disk.transfer
        local function roots()
            return disk:transfer(32,32)..disk:transfer(64,32)
        end
        local root=roots()
        local rejected=false
        function disk:transfer(first,n,data)
            if (first==32 or first==64) and data then rejected=true return nil,-6 end
            return original(self,first,n,data)
        end
        answer("install time.pek","Установить на C:",true,"Ошибка чтения или записи")
        disk.transfer=original
        assert(rejected and roots()==root)
        print("D2_OK","При сбое записи пакета оба корня D2FS остались целыми")
        enter("desk\r")
        menu(1)
        enter(12)
        enter("C:/time.pek\r")
        local start=pc:seconds()
        wait("Содержимое .pek",function() return pc:seconds()-start>.5 and pc.system.slots[4] end,pc,5)
        shot("package")
        enter(13)
        ready()
        enter(13)
        click(123,103)
        ready()
        click(528,72)
        ready()
        enter("flat.test")
        shot("catalog")
        click(526,322)
        ready()
        click(113,163)
        shot("sources")
        click(113,133)
        shot("app-update")
        click(526,322)
        ready()
        enter(23)
        enter(23)
        leave()
        command("type apps/test/data","1.1.0")
        command("type apps/flat.test/data","1.0.0")
        print("D2_OK","Установка .pek с диска, поиск, установка из каталога и обновление с рабочего стола")
        return
    end
    command("echo document-204 > home/docs.txt","document-204")
    pc:input("update --check\r")
    allow(wait("Разрешение HTTPS",function() return view().request end,pc))
    if live and current then
        prompt(pc,"Установлена последняя версия PekOS "..version)
        print("D2_OK","Подписанный каталог GitHub Pages, повторная установка не требуется")
        return
    end
    if not live then
        prompt(pc,"Подпись обновления")
        command("update --check","Сначала обновите Peka")
        command("update","Недостаточно места")
        print("D2_OK","Отказ до скачивания при неверной подписи, несовместимости или нехватке места")
        update()
        prompt(pc,"Образ повреждён")
        update()
        prompt(pc,"HTTP 503")
        local disk=pc.bus.hdd.disk
        local old,transfer=disk:transfer(0,1),disk.transfer
        local failed=false
        function disk:transfer(first,n,data)
            if first==0 and data then failed=true return nil,-6 end
            return transfer(self,first,n,data)
        end
        update()
        prompt(pc,"Ошибка чтения или записи")
        disk.transfer=transfer
        assert(failed and disk:transfer(0,1)==old)
        print("D2_OK","После отказа записи загрузочный сектор не изменился")
    else
        prompt(pc,"Доступна PekOS "..version)
    end
    update()
    prompt(pc,"установлена. Перезагрузите")
    command("update --check","Сначала перезагрузите ПК")
    command("install dev","Сначала перезагрузите ПК")
    pc:input("reboot\r")
    restart(n.key)
    command("type home/docs.txt","document-204")
    command("ver","PekOS "..version.."   D2IR")
    command("update /?","Только проверить версию")
    command('find "#update|" apps/guide/book.txt',"Как обновить PekOS")
    print("D2_OK","PekOS "..version,"Система обновлена через терминал, документ сохранён")
    if apps then install_dev() end
    pc=m.pc
    local before=pc.frames
    pc:input("desk\r")
    wait("Рабочий стол",function()
        return pc.frames>before and pc.width==640 and pc.textMode and (pc.inputMode or 0)>1
    end,pc,6)
    local function key(code)
        pc:input(code)
        wait("Клавиша "..code,function() return not pc.textQueue or pc.textQueue.first==pc.textQueue.last end,pc,3)
    end
    key(0x110012)
    for i=1,6 do key(0x110003) end
    key(13)
    local function click(x,y)
        pointer.push(pc,x,y,1,0)
        pointer.push(pc,x,y,0,0)
    end
    click(410,163)
    local function button(x)
        local consent=view().request
        if consent then allow(consent) end
        local p=(281*pc.width+x)*4+1
        local r,g,b=pc.frame:byte(p,p+2)
        return r and r>220 and g>140 and g<205 and b<145
    end
    wait("Обновить",function() return button(396) end,pc,live and 30 or 6)
    if not live then
        click(327,284)
        wait("Позже",function() return not button(396) end,pc,3)
        click(410,163)
        wait("Повторная проверка",function() return button(396) end,pc,6)
    end
    if live then file.write_bytes("export:update-ready.bin",Bytearray(pc.frame)) end
    click(439,284)
    wait("Перезагрузить",function() return button(372) end,pc,live and 45 or 10)
    if live then file.write_bytes("export:update-done.bin",Bytearray(pc.frame)) end
    click(439,284)
    restart(m.key)
    print("D2_OK","Обновление с рабочего стола и перезагрузка")
end
