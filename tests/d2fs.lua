return function(lab)
    local disk=lab.sectors
    local pc=lab.computer.new(lab.vm.prepare(lab.read("d2fs.d2")))
    local function device(n)
        local data={}
        return assert(disk.open({fresh=true,
            read=function(name) return data[name] end,
            write=function(name,bytes) data[name]=bytes return 0 end},n))
    end
    local hdd=device(262144)
    pc.bus=lab.bus.new(pc,lab.hardware.configure(lab.hardware.factory),hdd,device(2880))
    local aborted,damaged,replaced,page=0,false,false,false
    local function phase() return pc.serial:sub(-1) end
    function hdd:transfer(first,n,data)
        local stage=phase()
        if data and (stage=="A" and first>=96 or (stage=="B" or stage=="E") and first<96) then
            aborted=aborted+1
            return nil,-6
        end
        local result,err=disk.transfer(self,first,n,data)
        if result and data and first<96 then self.lastBank=first end
        if result and not data and stage=="C" and first==self.lastBank then
            damaged=true
            result=result:sub(1,16).."BAD!"..result:sub(21)
        end
        if not data and stage=="F" and first>=262144-64 and not page then
            result="!"..result:sub(2)
            page=true
        end
        return result,err
    end
    function pc.bus.drive.disk:transfer(first,n,data)
        if phase()=="D" then pc.bus:replace(nil) replaced=true end
        return disk.transfer(self,first,n,data)
    end
    for _=1,2000 do
        local state,used,code=pc:run(65536)
        assert(used<=65536)
        if state~="budget" then
            assert(state=="halt" and code==0,state.." на строке "..tostring(code).." "..pc.serial)
            assert(aborted==4 and damaged and replaced and page)
            lab.record("D2FS","каталоги, частичная запись, замена между страницами, 4 обрыва, повреждение корня и страницы и смена дискеты")
            return
        end
    end
    error("Превышен бюджет D2FS")
end
