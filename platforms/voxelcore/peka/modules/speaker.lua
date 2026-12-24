local sound = require("machine.sound")
local slots = {}

-- Освобождённые компьютеры не должны оставлять новые имена в ресурсах движка
return function(tracks, fm)
    if not audio or not audio.PCMStream then return nil end
    local index = 1
    while slots[index] do index = index + 1 end
    slots[index] = true
    local prefix = "peka_" .. index .. "_"
    local function load(slot, rate, data)
        local stream = audio.PCMStream(rate, 1, 8)
        stream:feed(Bytearray(data))
        local name = prefix .. slot
        stream:create_sound(name)
        return name
    end
    local function play(name, volume, pitch)
        return audio.play_sound_2d(name, volume, pitch, "regular", false)
    end
    local function update(id, volume, pitch)
        audio.set_volume(id, volume)
        audio.set_pitch(id, pitch)
    end
    local function pan(id, value)
        -- Относительный источник движется по полуокружности без изменения дистанции
        local x = (value - 128) / (value < 128 and 128 or 127)
        audio.set_position(id, x, 0, -math.sqrt(1 - x * x))
    end
    local function track(slot, volume, loop)
        local path = tracks[slot]
        if not path then return nil end
        local ok, id = pcall(audio.play_stream_2d, path, volume, 1, "music", loop)
        if ok then return id end
        print("Peka", "Ошибка музыкальной дорожки", slot, id)
    end
    local function stream(rate, initial, volume, raw)
        local pcm = audio.PCMStream(rate, 2, 16)
        local function feed(data) pcm:feed(Bytearray(data)) end
        feed(initial)
        local name = prefix .. (raw and "pcm" or "fm")
        pcm:share(name)
        return audio.play_stream_2d(name, volume, 1, raw and "regular" or "music", false), feed
    end
    return sound.new({
        stream = fm ~= false and audio.play_stream_2d and stream,
        time = audio.get_time,
        pcm = audio.play_stream_2d and stream,
        input = audio.input and audio.input.get_input_info and audio.input.request_open and audio.input.fetch and {
            info = audio.input.get_input_info,
            clock = time.precise_time,
            request = function(callback) audio.input.request_open(callback) end,
            fetch = function(token)
                local bytes = audio.input.fetch(token, 32768)
                if bytes then return Bytearray_as_string(bytes) end
            end
        },
        load = load,
        play = play,
        active = audio.is_playing,
        stop = audio.stop,
        update = update,
        pan = audio.set_position and pan,
        track = tracks and audio.play_stream_2d and track,
        pause = audio.pause,
        resume = audio.resume,
        volume = audio.set_volume,
        release = function() slots[index] = nil end
    })
end
