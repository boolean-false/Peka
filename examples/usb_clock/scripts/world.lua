local usb=require("peka:usb_api")
local clocks={}

local function open(ctx)
    local clock={day=world.is_day()}

    function clock:request(op,data)
        if op==1 and data=="" then return tostring(world.get_day_time()) end
        return nil,-22
    end

    function clock:close()
        clocks[self]=nil
    end

    clocks[clock]=ctx.emit
    return clock
end

assert(usb.VERSION==1)
assert(usb.register{item="usb_clock:clock",protocol="usb_clock:time",version=1,open=open})

function on_world_tick()
    for clock,emit in pairs(clocks) do
        local day=world.is_day()
        if day~=clock.day then
            clock.day=day
            emit(day and "day" or "night")
        end
    end
end
