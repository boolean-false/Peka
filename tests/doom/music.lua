-- Переход от заставки к записи управляется обычным игровым циклом
return function(terminal,opts,app)
    local intro=assert(tonumber(os.getenv("D2_TEST_INTRO")))
    local level=assert(tonumber(os.getenv("D2_TEST_LEVEL")))
    local pc
    opts.keyboard=false
    function opts.presented(machine) pc=machine end
    return function()
        local deadline=time.precise_time()+25
        local first
        repeat
            app.tick()
            assert(not terminal.failure,terminal.failure)
            assert(not terminal.exit and hud.is_inventory_open(),"Закрылся экран заставки")
            assert(time.precise_time()<deadline,"Нет перехода к музыке уровня")
            local card=pc and pc.sound
            local song=card and card.song
            if song and audio.is_playing(song.id) and audio.get_time(song.id)>0 then
                if not first then
                    assert(song.slot==intro and not song.loop,"Неверная дорожка заставки")
                    first=song.id
                elseif song.id~=first then
                    assert(song.slot==level and song.loop,"Неверная дорожка DEMO1")
                    assert(card.tracks==2 and not audio.is_playing(first),"Заставка продолжает играть")
                    print("D2_OK","Музыка заставки",intro,"сменилась на музыку уровня",level)
                    return
                end
            end
        until false
    end
end
