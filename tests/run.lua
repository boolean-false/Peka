local function main()
    local game=app~=nil
    local lab
    if os.getenv("D2_LARGE_JIT")=="yes" then
        if game then assert(loadstring(file.read("script:jit_profile.lua"),"@tests/jit_profile.lua"))()
        else require("tests.jit_profile") end
    end
    if game then
        app.config_packs({"base","peka"})
        app.load_content()
        assert(pack.is_installed("peka"),"Мод не загрузился")
        print("D2_ENV","VoxelCore",table.concat({app.get_version()},"."),jit.version,jit.arch)
        lab=require("peka:platform")
        lab.screen=require("peka:machine/console")
        lab.hardware=require("peka:machine/hardware")
        lab.bus=require("peka:machine/bus")
        lab.hibernate=require("peka:machine/hibernate")
        lab.pointer=require("peka:machine/pointer")
        lab.sectors=require("peka:machine/sectors")
        lab.sound=require("peka:machine/sound")
        lab.memory=require("peka:memory")
        lab.readKeys=require("peka:keyboard")
        lab.reference=require("peka:vm/reference")
        lab.time=time.precise_time
        function lab.load(name)
            return assert(loadstring(file.read("script:"..name..".lua"),"@tests/"..name..".lua"))()
        end
        function lab.read(name)
            return Bytearray_as_string(file.read_bytes("user:"..name))
        end
        function lab.program(name)
            local dir=name:match("%.img$") and "disks" or "programs"
            return Bytearray_as_string(file.read_bytes("peka:"..dir.."/"..name))
        end
        function lab.write(name,data)
            file.write_bytes("export:"..name,Bytearray(data))
        end
    else
        print("D2_ENV","LuaJIT",jit.version,jit.arch)
        lab=require("platforms.standalone.peka")
        lab.screen=require("machine.console")
        lab.hardware=require("machine.hardware")
        lab.bus=require("machine.bus")
        lab.hibernate=require("machine.hibernate")
        lab.pointer=require("machine.pointer")
        lab.sectors=require("machine.sectors")
        lab.sound=require("machine.sound")
        lab.memory=require("d2.memory")
        lab.readKeys=require("voxelcore.peka.modules.keyboard")
        lab.reference=require("vm.reference")
        lab.time=os.clock
        function lab.load(name) return require("tests."..name) end
        function lab.program(name)
            local path="build/programs/"..name
            local f=assert(io.open(path,"rb"))
            local data=f:read("*a")
            f:close()
            return data
        end
        function lab.read(name)
            local path=name=="boot.d2" and os.getenv("D2_FIRMWARE") or "build/"..name
            if name=="resource0.bin" then path=os.getenv("D2_RESOURCE_FILE") end
            if name=="compare.d2" then path=os.getenv("D2_COMPARE_FILE") end
            if name=="previous.img" then path=os.getenv("D2_UPGRADE_HDD") end
            local f=assert(io.open(path,"rb"))
            local data=f:read("*a")
            f:close()
            return data
        end
        function lab.write(name,data)
            local f=assert(io.open("build/"..name,"wb"))
            f:write(data)
            f:close()
        end
    end
    lab.game=game
    lab.round=tonumber(os.getenv("D2_ROUND")) or 1
    function lab.record(...) print("D2_OK",...) end
    local suites=os.getenv("D2_SUITES") or "test,limits,fuzz"
    for suite in suites:gmatch("[%w_/]+") do lab.load(suite)(lab) end
end

local ok,failure=xpcall(main,debug.traceback)
if ok then print("D2_DONE") else print("D2_FAIL",failure) end
