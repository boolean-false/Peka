return function(lab)
    local function word(n)
        local f=math.floor
        return string.char(n%256,f(n/256)%256,f(n/65536)%256,f(n/16777216)%256)
    end
    local function pack(...)
        local words={}
        for i=1,select("#",...) do words[i]=word(select(i,...)) end
        return table.concat(words)
    end
    local image=lab.vm.prepare(lab.vm.encode({{types="ii",params=0,result="i",
        code={{"sys",2,34,1},{"jmp",1}}}},{ram=327680}))
    local pool=lab.pool.new(image)
    local pc=pool:acquire("video")
    local cpu=pc.cpu
    local function request(op,head,x,y,w,h,src,a,b,c)
        cpu:write(0,pack(48,1,op,head or 0,x or 0,y or 0,w or 0,h or 0,src or 0,a or 0,b or 0,c or 0))
        local cost=0
        repeat
            local state,used=pc:run(257)
            assert(used>0 and used<=257 and (state=="budget" or state=="frame"))
            cost=cost+used
        until cpu.stack[1].pc==2 and not pc.videoCost
        return cpu.stack[1].r[2],cost
    end
    local function ok(...)
        local result,cost=request(...)
        assert(result==0,"Видеокоманда "..tostring((...)).." вернула "..result)
        return cost
    end
    pc.hardware={outputs=1,speed=50,ram=8*1048576}
    assert(lab.bus.new(pc,pc.hardware).devices[3].caps==127)
    ok(10,0,0,0,0,0,5)
    assert(cpu:read(24,24)==pack(640,480,5,1,9,524288))
    assert(request(2,1,0,0,640,480)==-1 and not pc.card[1])
    pc.hardware=lab.hardware.configure(lab.hardware.factory)
    assert(lab.bus.new(pc,pc.hardware).devices[3].caps==511)
    ok(10,0,0,0,0,0,5)
    assert(cpu:read(24,24)==pack(640,480,5,2,9,524288))
    ok(10,0,0,0,0,0,8)
    assert(cpu:read(24,24)==pack(1024,640,8,2,9,524288))
    assert(request(10,0,0,0,0,0,9)==-1 and request(9,2)==-2 and request(9)==-2)
    pc.monitors={[1]={{w=3,h=2}}}
    ok(12,1)
    assert(cpu:read(24,8)==pack(3,2) and request(12,0)==-1)
    pc.focusOutput=1
    assert(request(13)==1)
    pc.focusOutput=nil
    ok(13)
    local black,red,blue,white=0xff000000,0xff0000ff,0xffff0000,0xffffffff
    assert(ok(2,0,0,0,640,480)>=19200)
    assert(request(2,0,0,0,641,480)==-2)
    local function pixel(x,y)
        local pos=1+(y*pc.width+x)*4
        return pc.frame:sub(pos,pos+3)
    end
    ok(3,0,1,1,3,2,red)
    ok(4,0,2,2,3,2,0,1,1)
    assert(request(4,0,1,1,20,20,0,639,0)==-2)
    assert(request(3,0,-1,0,1,1,0)==-2 and request(5,0,0,0,2,2,327665)==-2)
    cpu:write(128,pack(white,blue,0,red,white))
    ok(5,0,10,10,2,2,128,12)
    ok(9)
    assert(pc.width==640 and pc.height==480 and #pc.frame==1228800)
    assert(pixel(1,1)==word(red) and pixel(4,3)==word(red) and pixel(1,3)==word(black))
    assert(pixel(11,10)==word(blue) and pixel(10,11)==word(red))
    local first=pc.frame
    ok(9)
    assert(pc.frames==1 and pc.frame==first)
    cpu:write(128,pack(white,0,blue,0x800000ff))
    ok(6,0,0,0,2,2,128,7)
    assert(request(6,0,0,0,129,1,128,7)==-2 and request(7,0,0,0,0,0,7,256)==-2)
    ok(7,0,-1,-1,0,0,7,255)
    ok(7,0,10,10,0,0,7,255)
    ok(8,0,639,479,0,0,7)
    ok(9)
    assert(pixel(0,0)==word(0xff000080) and pixel(11,10)==word(blue) and pixel(11,11)==word(0xff7f7fff))
    assert(pixel(639,479)==word(white))
    ok(8,0,12,12,0,0,7,1,1)
    ok(9)
    assert(pixel(639,479)==word(black) and pixel(11,11)==word(white))
    local primary=pc.frame
    cpu:write(64,pack(32,1,640,480,2,1024,128,0))
    cpu:write(128,"\5\6\7")
    ok(11,1,0,0,0,0,64)
    local aux,frames,w,h=pc:output(1)
    assert(aux==("\5\6\7\255"):rep(640*480) and frames==1 and w==640 and h==480 and pc.frame==primary)
    cpu:write(240,"\128"..("\0"):rep(15))
    cpu:write(256,"\0\0\0\255\0\0")
    cpu:write(1024,("\0\1"):rep(2000))
    ok(1,1,-1,-1,80,25,1024,240,256,1)
    local cells=pc:output(1)
    assert(cells:sub(1,8)==pack(red,black))
    ok(1,1,-1,-1,80,25,1024,240,256,1)
    assert(pc.card[1].frames==2 and pc.frame==primary)
    assert(request(1,1,0,0,80,25,324000,240,256,1)==-2 and pc:output(1)==cells)
    -- У символа из ПЗУ и у локального одна высота, но свои атрибуты каждой ячейки
    local grid=pack(0x200000,0,0x459acf,0x153025)..pack(0x2500,0,0x1000001,0)
        ..pack(0x200000,0x301,0x400ff00,0):rep(1998)
    cpu:write(1024,grid)
    assert(request(14,1,-1,-1,80,25,300000,240,256,1)==-2)
    ok(14,1,-1,-1,80,25,1024,240,256,1)
    cells=pc:output(1)
    assert(cells:sub(1,8)==pack(0xffcf9a45,0xff253015))
    local rule=(640*7+8)*4+1
    assert(cells:sub(rule,rule+31)==word(red):rep(8))
    ok(14,1,-1,-1,80,25,1024,240,256,1)
    assert(pc.card[1].frames==3 and pc.frame==primary)
    -- После снятия курсора должен открыться исходный пиксель VRAM
    local function attach()
        pc.box={inv=1,parts=lab.hardware.factory}
        pc.hardware=lab.hardware.configure(pc.box.parts)
        pc.bus=lab.bus.new(pc,pc.hardware)
    end
    attach()
    assert(request(15,0,0,0,0,0,7,2,0)==-2 and not pc.card.pointer)
    ok(15,0,0,0,0,0,7,1,0)
    local bytes=lab.hibernate.save(pc,pool)
    pool:clear()
    pc=pool:acquire("video")
    attach()
    lab.hibernate.restore(bytes,pc,pool,lab.vm.loader)
    cpu=pc.cpu
    assert(pc.frame==primary and pc:output(1)==cells and pc.card[0].cursor.id==7)
    assert(pc.card.pointer.id==7 and pc.card.pointer.x==1 and pc.card.pointer.y==0)
    ok(6,0,0,0,0,0,0,7)
    assert(not pc.card.pointer)
    ok(9)
    assert(pixel(11,11)==word(0xff7f7fff) and pc.card.bytes==0)
    assert(pc.card[1].text.cells==grid)
    ok(14,1,-1,-1,80,25,1024,240,256,1)
    assert(pc:output(1)==cells)
    cpu:write(240,("\0"):rep(32))
    cpu:write(320,pack(32,0x2192))
    cpu:write(1024,"\1\1"..("\0"):rep(40*15*2-2))
    ok(16,0,0,0,0,0,320,2)
    assert(request(16,0,0,0,0,0,320,257)==-2)
    ok(1,0,-1,-1,40,15,1024,240,280,2)
    assert(pc.width==320 and pc.height==240 and lab.screen(pc):sub(1,3)=="→")
    pc.textMode,pc.guestPaste=true,true
    bytes=lab.hibernate.save(pc,pool)
    pool:clear()
    pc=pool:acquire("video")
    attach()
    lab.hibernate.restore(bytes,pc,pool,lab.vm.loader)
    assert(pc.textMode and pc.guestPaste and lab.screen(pc):sub(1,3)=="→")
    assert(pc.card[0].text.w==40 and pc.card[0].text.h==15)
    lab.record("D2 Graphics","640×480, 2 выхода, текст, палитра, VRAM, копирование, прозрачность, курсор и квоты")
end
