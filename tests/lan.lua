return function(lab)
    local function module(name)
        return require(lab.game and "peka:machine/"..name or "machine."..name)
    end
    local Wires=require(lab.game and "peka:wires" or "voxelcore.peka.modules.wires")
    local Lan,Net,Gateway=module("lan"),module("network"),module("gateway")
    local nodes,world={},Lan.new()
    local function add(x,z,kind)
        local k=x.."/0/"..z
        nodes[k]=kind and {key=k,x=x,y=0,z=z,kind=kind} or nil
        if kind=="computer" then
            local pc={bus=lab.bus.new({resources={}}, {speed=100,ram=1048576,lan=true})}
            assert(pc.bus.devices[#pc.bus.devices].kind==12)
            return world:attach(pc,k,x+10)
        end
    end
    local routers={}
    local function wires() world:connect(Wires.trace(nodes),routers) end
    local a,b,c=add(0,0,"computer"),add(4,0,"computer"),add(2,2,"computer")
    for x=1,3 do add(x,0,"cable") end
    wires()
    assert(a:find(b.name:upper())==b and b:find(a.ip)==a and not c:find(a.name))
    local cpu=lab.vm.prepare(lab.vm.encode({{types="i",params=0,result="i",code={{"ret",1}}}},{ram=128})):spawn()
    a.pc.cpu=cpu
    local function request(addr,len)
        local function word(i) return string.char(i,0,0,0) end
        cpu:write(0,word(1)..word(2)..word(0)..word(0)..word(1)..word(addr)..word(0)..word(len))
        return Net.request(a.pc,0)
    end
    assert(Net.request(a.pc,-1)==-22 and request(16,56)==-22 and request(73,56)==-22)
    assert(request(72,56)==0 and cpu:read(88,#a.ip)==a.ip and cpu:read(28,1):byte()==56)
    local function call(n,op,fd,arg,data,cap,owner)
        return Net.command(n,owner or 2,op,fd or 0,arg or 0,data or "",cap or 0)
    end
    assert(call(a,16,0,80,"localhost")==-101)
    local function stream()
        local fd=call(a,5,0,3131,b.ip)
        local listener=b.listeners[3131]
        local child=call(b,7,listener.fd)
        assert(fd>0 and child>0)
        return fd,child
    end
    local listener=call(b,4,0,3131)
    assert(listener>0 and call(b,4,0,3131)==-98 and call(b,7,listener)==-11)
    local fd,child=stream()
    assert(call(b,9,child,0,nil,1,1)==-9 and call(b,9,child,0,nil,1)==-11)
    assert(call(b,15,child,1)==0)
    b.pc.wakeAt=10
    local chunk=string.rep("abc\0",8192)
    assert(call(a,8,fd,0,chunk)==32768 and not b.pc.wakeAt)
    assert(call(a,8,fd,0,chunk)==32768 and call(a,8,fd,0,"x")==-11)
    assert(call(a,15,fd,2)==0)
    local n,first=call(b,9,child,0,nil,5)
    assert(n==5 and first==chunk:sub(1,5))
    assert(call(a,8,fd,0,"0123456789")==5)
    call(a,13,fd)
    local result=first
    repeat
        local size,data=call(b,9,child,0,nil,8192)
        assert(size>=0)
        result=result..(data or "")
    until size==0
    assert(result==chunk..chunk.."01234" and call(b,8,child,0,"x")==-32)
    call(b,13,child)
    fd,child=stream()
    add(2,0,nil) wires()
    assert(call(a,8,fd,0,"x")==-104 and call(b,9,child,0,nil,4)==-104)
    add(2,0,"cable") add(2,1,"cable") wires()
    assert(a.flags==8 and not b:find(c.ip))
    local router={id=1,name="Home",password="test"}
    routers["2/0/0"]=router
    add(2,0,"router") add(1,1,"cable") wires()
    assert(#a:peers()==2 and b:find(c.name)==c)
    local udp=call(a,6,0,5500)
    local bUDP,cUDP=call(b,6,0,5500),call(c,6,0,5500)
    local elapsed=0
    a.pc.clock,a.pc.seconds=function() return elapsed end,function() return elapsed end
    b.pc.queued=true
    assert(a.sockets[udp]:sendto("255.255.255.255",5500,"D\0G")==3)
    assert(not a:partner())
    local bytes,packet=call(b,11,bUDP,0,nil,128)
    assert(bytes==3 and packet:sub(69)=="D\0G" and packet:sub(5,4+#a.ip)==a.ip)
    assert(call(b,11,bUDP,0,nil,128)==-11 and call(c,11,cUDP,0,nil,128)==3)
    for i=1,129 do assert(a.sockets[udp]:sendto(b.ip,5500,"x")==1) end
    assert(a:partner()==b.pc)
    c.pc.queued=true
    assert(a.sockets[udp]:sendto(c.ip,5500,"x")==1)
    assert(a:partner()==c.pc and a:partner()==b.pc and a:partner()==c.pc)
    assert(a:partner(b.pc)==c.pc)
    assert(call(c,13,cUDP)==0 and call(c,6,0,5500)>0)
    assert(a:partner()==b.pc and a:partner()==b.pc)
    c.pc.queued=nil
    b.pc.queued=nil
    assert(not a:partner())
    b.pc.queued=true
    elapsed=1
    assert(not a:partner())
    assert(b.lost==1 and b.sockets[bUDP].bytes==128)
    for i=c.count+1,32 do assert(call(c,6)>0) end
    assert(call(c,6)==-24)
    c:release(2)
    assert(call(c,24,0,0,nil,35)==-22 and call(c,24,0,1,nil,36)==-2)
    local rc,ap=call(c,24,0,0,nil,36)
    assert(rc==0 and #ap==36 and ap:byte(1)==1 and ap:sub(5,9)=="Home\0" and not ap:find("test"))
    assert(call(c,25,0,0,"Home",64)==-22 and call(c,25,0,0,"Home\0bad",64)==-13)
    local function join(nic,version,credentials)
        local rc,ticket=call(nic,25,0,version,credentials,64)
        if rc~=0 then return rc end
        return call(nic,28,0,version,ticket:match("^[^%z]+"))
    end
    local old=call(c,27)
    assert(old>0 and join(c,old,"Home\0test")==0 and c.flags==1 and not c.wifi)
    assert(call(c,27)~=old and call(c,26,0,old)==-116 and c.selected==tostring(router.id))
    assert(join(c,old,"Home\0test")==-116)
    add(2,1,nil) wires()
    assert(c.flags==65 and a:find(c.name)==c and call(c,16,0,80,"localhost")==-101)
    assert(select(2,call(c,24,0,0,nil,36)):byte(1)==7)
    local client=call(c,5,0,3131,b.ip)
    local accepted=call(b,7,listener)
    assert(client>0 and accepted>0 and call(c,8,client,0,"Wi-Fi")==5)
    assert(select(2,call(b,9,accepted,0,nil,5))=="Wi-Fi")
    routers["99/0/0"]={name="Office",password="",id=2}
    wires()
    assert(join(c,0,"Office\0")==0 and not c:find(b.name) and call(b,9,accepted,0,nil,5)==-104)
    assert(call(c,26)==0 and not c.line and not c.wifi)
    assert(join(c,0,"Home\0test")==0)
    local previous=c.selected
    router.id=3
    wires()
    assert(call(c,28,0,0,previous)==-2 and not c.selected)
    assert(not c.line and join(c,0,"Home\0test")==0)
    router.internet=true
    wires()
    assert(c.flags==67 and c.gateway==a.gateway)
    lab.record("Wi-Fi","имя, пароль, общая линия с Ethernet, приоритет кабеля, смена сети и отзыв профиля")
    assert(a.flags==3 and call(a,16,0,80,"localhost")==-38)
    add(2,-1,"router") wires()
    assert(a.flags==17 and a:find(b.ip) and not a.gateway)
    add(2,-1,nil) wires()
    local fresh,peer=stream()
    assert(fresh~=fd and peer~=child and call(b,9,child,0,nil,1)==-104)
    a:detach()
    assert(call(b,9,peer,0,nil,1)==-104 and not b:find(a.name) and not b:find(a.ip))
    b:release(2)
    assert(b.count==0 and not next(b.listeners) and not next(b.udp))
    lab.record("LAN","изолированные линии, кольцо, общий порт, очереди, сброс, EOF и обрыв")

    local function http(url,header)
        return Gateway.parse(20,0,"GET\0"..url.."\0"..(header or "").."\0")
    end
    local req=http("https://PC.Example:8443/path?q=a","X-Test: Peka")
    assert(req.host=="pc.example" and req.port==8443 and req.protocol=="HTTPS")
    for _,url in ipairs({"http://host@other/","file:///tmp","http://host:0","http://a\\@b",
        "http://host:99999","http://host%2fother","http://a\nb","http://127.1","http://0x7f000001"}) do
        assert(not http(url),url)
    end
    assert(not http("http://x","Host: different") and not http("http://x","A: one\rB: two"))
    assert(not Gateway.parse(16,1234,"x\0y") and not Gateway.parse(18,0,""))
    lab.record("Внешняя сеть","разбор адреса и заголовков до выдачи разрешения")
end
