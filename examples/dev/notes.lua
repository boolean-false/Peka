-- @fullscreen
local pc = require("d2")
local notes = {60, 64, 67, 72, 71, 67, 64, 60}
for i, n in ipairs(notes) do
    pc.clear(0x102530)
    for k, note in ipairs(notes) do
        local h = 30 + (note - 60) * 7
        pc.rect(20 + (k-1)*36, 160-h, 28, h,
                i == k and 0xfaae50 or 0x4e979d)
    end
    pc.note(n, 150)
    pc.present()
    pc.sleep(190)
    if pc.key() == 27 then break end
end
