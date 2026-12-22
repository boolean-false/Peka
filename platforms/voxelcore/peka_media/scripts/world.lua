local media=require("peka:media_api")
assert(media.VERSION==1,"Нужен Peka с Media API 1")

local function disk(name,label,sectors)
    local image=name..".img"
    if file.isfile("peka_media:disks/"..image) then
        assert(media.register{
            item="peka_media:disk_"..name, label=label, image=image, sectors=sectors
        })
    end
end

disk("tools","Peka Dev",32768)
disk("source","Исходники PekOS",32768)
disk("doom","Doom",32768)
disk("quake","Quake",65536)
