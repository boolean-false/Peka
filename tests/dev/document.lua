local pek=require("pek")
assert(pek.drive("C").mounted and pek.stat("C:/home")=="dir")
assert(pek.path("proof.txt")==pek.cwd().."proof.txt")
if arg[0]:lower():match("%.lua$") then
    assert(pek.resource("peer.c"):lower()=="a:/peer.c")
    assert(pek.read(pek.resource("peer.c")):find("pek_file.h",1,true))
else
    assert(pek.resource("counter.lua"):lower()=="c:/ex/counter.lua")
end
assert(not pcall(pek.path,"x\0bad"))
assert(not pek.profile("..","x"))
local file=assert(pek.profile("test","shared.bin",true))
assert(pek.save(file,"a\0b")==0)
local old,serial=pek.read(file)
assert(old=="a\0b" and serial==pek.drive("C").generation)
local cursor,name,kind,size=pek.next("C:/home/config/test")
assert(cursor and name=="shared.bin" and kind=="file" and size==3)
assert(not pek.next("C:/home/config/test",cursor))
assert(pek.clip_set(old)==3 and pek.clip_get()==old)
if arg[1] then
    local pid=assert(pek.link(arg[1]))
    assert(pek.job(pid).background)
    assert(pek.post(pid,"b\0a")==0)
    local answer
    for i=1,200 do
        answer=pek.receive(pid)
        if answer then break end
        d2.sleep(4)
    end
    assert(answer==old and pek.post(pid,"!")==0)
    local ok,err=pek.save(file,"new",old,serial)
    assert(not ok and err==-116 and pek.read(file)=="b\0a")
else
    assert(pek.save(file,"new",old,serial)==0 and pek.read(file)=="new")
end
local _,missing=pek.read("C:/missing")
assert(missing==-2)
local ok,err=pek.save(file,"bytes",pek.read(file),serial+1)
assert(not ok and err==-116)
assert(pek.save(file,"")==0 and pek.read(file)=="")
return true
