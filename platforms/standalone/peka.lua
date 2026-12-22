-- Положение файлов одинаково в дереве исходников и в комплекте Peka Computer
local source=debug.getinfo(1,"S").source:sub(2)
local root=(source:match("^(.*[/\\])") or "./").."../../"
package.path=root.."core/?.lua;"..root.."computer/?.lua;"..root.."platforms/?.lua;"..package.path

local function read(path)
    local f=assert(io.open(root..path,"rb"))
    local bytes=f:read("*a")
    f:close()
    return bytes
end

return require("machine.platform").new({
    memory=require("d2.memory"),
    version=read("computer/VERSION"),
    font=function() return read("computer/fonts/unifont.bitmap") end,
    firmware=function() return read("build/programs/bios.d2") end
})
