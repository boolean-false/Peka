-- Программе достаточно порта 36 и обычной памяти. Никаких внешних моделей и текстур
return function(lab)
    local function pack(...)
        local words={}
        for i=1,select("#",...) do
            local x=select(i,...)
            words[i]=string.char(x%256,math.floor(x/256)%256,math.floor(x/65536)%256,math.floor(x/16777216)%256)
        end
        return table.concat(words)
    end
    local vm,H=lab.vm,lab.hibernate
    local image=vm.prepare(vm.encode({{types="ii",params=0,result="i",
        code={{"sys",2,36,1},{"jmp",1}}}},{ram=131072}))
    local function new(card)
        local pool=lab.pool.new(image)
        local pc=pool:acquire("3d")
        pc.box={inv=17,parts={unpack(lab.hardware.factory)}}
        pc.box.parts[5]=card
        pc.hardware=lab.hardware.configure(pc.box.parts)
        pc.bus=lab.bus.new(pc,pc.hardware)
        return pc,pool
    end
    local pc,pool=new(false)
    local function start(addr)
        local frame=pc.cpu.stack[1]
        if frame.pc==2 then pc:run(1) end
        frame.r[1]=addr or 0
        local state,used=pc:run(1)
        assert(state=="budget" and used==1)
    end
    local function command(addr)
        start(addr)
        local cost=0
        while pc.videoCost or pc.rasterJob do
            local state,used=pc:run(257)
            assert(state=="budget" and used>0 and used<=257 and cost<307200)
            cost=cost+used
        end
        assert(pc.cpu.stack[1].pc==2)
        return pc.cpu.stack[1].r[2],cost
    end
    assert(command(-1)==-1 and command()==-1 and not pc.rasterScratch)
    pool:clear()
    pc,pool=new("d2_video")
    local cpu=pc.cpu
    assert(command(-1)==511 and pc.bus.devices[3].caps==511)
    assert(command(cpu.size-95)==-2 and command(-2)==-2 and command()==-2)
    local one,half,quarter,two=0x3f800000,0x3f000000,0x3e800000,0x40000000
    local color,depth,tex,list=128,160,256,512
    local function setup(op,count,tw,th)
        cpu:write(0,pack(96,1,op,4,4,color,depth,tex,tw or 2,th or 2,list,count)..("\0"):rep(48))
    end
    local bg=("."):rep(16)
    cpu:write(color,bg)
    cpu:write(tex,"abcd")
    setup(4,1)
    cpu:write(24,pack(0))
    cpu:write(list,pack(0,0,4,4))
    local code,cost=command()
    assert(code==0 and cost==20 and cpu:read(color,16)=="aabbaabbccddccdd")
    cpu:write(list,pack(-1,-1,2,2))
    assert(command()==0 and cpu:read(color,4)=="dabb")
    cpu:write(28,pack(color))
    assert(command()==-2)
    cpu:write(28,pack(tex))
    cpu:write(44,pack(2))
    cpu:write(list,pack(0,0,4,4,0,0,0,1))
    assert(command()==-2 and cpu:read(color,4)=="dabb")
    setup(1,0,4,1)
    cpu:write(48,pack(0,quarter,0,0,0,0,quarter,0,0))
    cpu:write(list,pack(0,0,4,list+16,0,1,4,0))
    assert(command()==0 and cpu:read(color,8)=="abcdabcd" and cpu:read(depth,16)==("\0\32"):rep(8))
    cpu:write(20,pack(0))
    cpu:write(72,pack(half))
    assert(command()==0 and cpu:read(depth,16)==("\0\64"):rep(8))
    cpu:write(20,pack(color))
    cpu:write(72,pack(0x7fc00000))
    assert(command()==-2)
    cpu:write(72,pack(quarter))
    cpu:write(color,bg)
    cpu:write(list+28,pack(list))
    assert(command()==-2 and cpu:read(color,16)==bg)
    for _,bad in ipairs({pack(-1,0,1,0),pack(0,4,1,0),pack(0,0,5,0),pack(0,0,1,cpu.size-15)}) do
        cpu:write(list+16,bad)
        assert(command()==-2 and cpu:read(color,16)==bg)
    end
    -- Края восьмёрок и короткий хвост при обоих направлениях текстуры
    local strip="abcdefghijklmnopq"
    cpu:write(tex,strip)
    for _,back in ipairs({false,true}) do
        local expected=back and strip:reverse() or strip
        cpu:write(0,pack(96,1,1,17,1,color,0,tex,17,1,list,0,
            0,back and 0xbe800000 or quarter,0,0,0,0,quarter,0,0,back and 16*65536 or 0,0,0))
        for _,n in ipairs({1,7,8,9,15,16,17}) do
            cpu:write(color,("."):rep(18))
            cpu:write(list,pack(0,0,n,0))
            local rc,work=command()
            assert(rc==0 and work==8+n and cpu:read(color,n+1)==expected:sub(1,n)..".")
        end
    end
    cpu:write(tex,"abcd")
    setup(2,2)
    cpu:write(depth,("\0"):rep(32))
    local function quad(z)
        local a,b,c,d=pack(0,0,0,0,z),pack(4,0,two,0,z),pack(4,4,two,two,z),pack(0,4,0,two,z)
        return a..b..c..a..d..c
    end
    cpu:write(list,quad(half))
    assert(command()==0 and cpu:read(color,16)=="aabbaabbccddccdd")
    cpu:write(tex,"ABCD")
    cpu:write(list,quad(quarter))
    assert(command()==0 and cpu:read(color,16)=="aabbaabbccddccdd")
    cpu:write(list,quad(one))
    cpu:write(list+116,pack(0x7f800000))
    assert(command()==-2 and cpu:read(color,16)=="aabbaabbccddccdd")
    cpu:write(list,quad(one))
    assert(command()==0 and cpu:read(color,16)=="AABBAABBCCDDCCDD")
    -- Противоположные направления, сплошное перекрытие, наклон текстуры в перспективе
    cpu:write(44,pack(1))
    cpu:write(depth,("\0"):rep(32))
    cpu:write(list,pack(0,0,0,0,quarter,4,0,two,0,one,0,4,0,two,quarter))
    assert(command()==0 and cpu:read(color,2)=="AB")
    setup(32,1)
    cpu:write(depth,("\0"):rep(32))
    cpu:write(92,pack(16384))
    cpu:write(16384+256+65,"k")
    local tri=pack(0,0,0,0,256,0x40000000,4,0,0,0,256,0x40000000,0,4,0,0,256,0x40000000)
    cpu:write(list,tri)
    assert(command()==0 and cpu:read(color,4)=="kkkk")
    cpu:write(92,pack(cpu.size-16383))
    assert(command()==-2)
    do
        -- Красный на синем. Ровно половина красного даёт RGB 128,0,127
        local params,palette,lookup,mask=800,1024,32768,2048
        local function settings(op,alpha)
            setup(256+op,op==2 and 2 or 1)
            cpu:write(84,pack(params))
            cpu:write(params,pack(palette,lookup,mask,alpha))
        end
        cpu:write(palette+3*65,"\255\0\0")
        cpu:write(palette+3*46,"\0\0\255")
        cpu:write(lookup+16*1024+15,"p")
        cpu:write(lookup+8*1024+23,"q")
        cpu:write(tex,"AAAA")
        cpu:write(mask,"\0\128\255\128")
        cpu:write(list,quad(half))
        cpu:write(color,bg)
        cpu:write(depth,("\0"):rep(32))
        settings(2,255)
        assert(command()==0 and cpu:read(color,16)=="..pp..ppAAppAApp")
        assert(cpu:read(depth,32)==("\0"):rep(16)..("\0\64\0\64\0\0\0\0"):rep(2))
        cpu:write(list,quad(quarter))
        cpu:write(color,bg)
        cpu:write(mask,("\128"):rep(4))
        assert(command()==0 and cpu:read(color,16)=="pppppppp..pp..pp")
        settings(4,128)
        cpu:write(24,pack(0))
        cpu:write(list,pack(0,0,4,4))
        cpu:write(color,bg)
        assert(command()==0 and cpu:read(color,16)==("q"):rep(16))
        settings(32,128)
        cpu:write(92,pack(16384))
        cpu:write(palette+3*107,"\255\0\0")
        cpu:write(params+8,pack(0))
        cpu:write(color,bg)
        cpu:write(list,tri)
        assert(command()==0 and cpu:read(color,4)=="pppp")
        cpu:write(color,bg)
        for _,bad in ipairs({pack(palette,lookup,color,128),pack(palette,cpu.size-32767,0,128),
                            pack(depth,lookup,0,128),pack(palette,lookup,mask,256)}) do
            cpu:write(params,bad)
            assert(command()==-2 and cpu:read(color,16)==bg)
        end
        cpu:write(84,pack(cpu.size-15))
        assert(command()==-2)
    end
    lab.record("D2 Graphics","масштаб, отрезки, два режима треугольников, альфа, Z и проверки адресов")

    local points,normals,dst=800,952,1100
    local minus=0xbf800000
    setup(64,2)
    cpu:write(list,pack(points,1,dst,32,normals,1,one,0,0,0,0,one,0,0,0,0,one,0,
        two,two,0,0,one,minus,300))
    cpu:write(normals,pack(0,0,one))
    cpu:write(points,"\2\2\2\0\4\0\2\0")
    cpu:write(dst+8,"uv_value")
    assert(command()==0 and cpu:read(dst,24)==pack(3,3).."uv_value"..pack(299,0x40000000))
    assert(cpu:read(dst+32,8)==pack(4,2))
    cpu:write(points,"\0\0\2\0\4\0\2\1")
    assert(command()==-2 and cpu:read(dst,8)==pack(3,3))
    cpu:write(list+4,pack(2,dst,32,0,0))
    cpu:write(points,pack(minus,minus,two,two,0,0x7fc00000))
    assert(command()==-2 and cpu:read(dst,8)==pack(3,3))
    cpu:write(points+20,pack(two))
    assert(command()==0 and cpu:read(dst,24)==pack(1,1).."uv_value"..pack(300,0x40000000))
    cpu:write(list+8,pack(cpu.size-55))
    assert(command()==-2)
    local lut=16384
    for i=0,8 do cpu:write(lut+256*i,string.char(48+i):rep(256)) end
    setup(128,2)
    cpu:write(24,pack(0))
    cpu:write(84,pack(-2,2,lut))
    cpu:write(list,pack(0,512,1024,512,1024,1536,1024,1536,2048))
    assert(command()==0 and cpu:read(color,16)=="1234234534564567")
    cpu:write(list+32,pack(16384))
    assert(command()==-2 and cpu:read(color,16)=="1234234534564567")
    cpu:write(12,pack(128,128,48000,0,1024,16,16,list,16))
    cpu:write(84,pack(-16,16))
    cpu:write(list,pack(256):rep(81))
    cpu:write(1024,("x"):rep(256))
    local result,work=command()
    assert(result==0 and work==16384+81 and cpu:read(48000,16384)==("1"):rep(16384))
    lab.record("Модели и свет","матрица, нормали, сохранение UV, сетка света и запись частями")

    -- Квадрат на z=1 с проекцией в середину экрана
    local vertices,pairs,faces,edges,out,indices,plane=800,920,960,1024,1200,1280,1312
    local neg=0xbf800000
    cpu:write(vertices,pack(neg,one,one,one,one,one,one,neg,one,neg,neg,one))
    cpu:write(pairs,pack(65536,131073,196610,3))
    cpu:write(indices,pack(0,1,2,3))
    cpu:write(plane,pack(0,0,one,one))
    cpu:write(faces,pack(indices,4,0,plane))
    setup(16,0)
    cpu:write(list,pack(vertices,4,pairs,4,4,faces,1,edges,8,out,0,0,4,4,
        0,0,0,one,0,0,0,one,0,0,0,one,two,two,one,one,half)..("\0"):rep(64))
    assert(command()==2 and cpu:read(out,4)==pack(one))
    assert(cpu:read(edges,40)==pack(2097151,0,1,2,131072,4194303,0,1,2,2))
    cpu:write(indices,pack(-2147483648))
    assert(command()==-2)
    cpu:write(indices,pack(0))
    cpu:write(list+32,pack(1))
    assert(command()==-2)
    setup(8,0)
    local layers,spans=1536,1664
    cpu:write(list,pack(edges,2,layers,3,spans,10,0,0,4,4))
    cpu:write(layers,("\0"):rep(72))
    assert(command()==8)
    assert(cpu:read(layers+68,4)==pack(spans+5*16))
    assert(cpu:read(spans+5*16,16)==pack(1,2,2,spans+2*16))
    cpu:write(list+20,pack(7))
    cpu:write(spans,"test")
    assert(command()==-2 and cpu:read(spans,4)=="test")
    cpu:write(list+20,pack(10))
    cpu:write(edges+16,pack(65536))
    assert(command()==-2)
    lab.record("Проекция","индексированная грань, порядок отрезков и отказ до первой записи")

    -- 600 рёбер меняют порядок за одну строку. Даже такой пакет не занимает
    -- очередь до конца сортировки и не публикует незаконченные отрезки
    setup(8,0)
    local crossing={}
    for i=1,600 do crossing[i]=pack(i,-2*i,0,1,0) end
    cpu:write(2048,table.concat(crossing))
    cpu:write(list,pack(2048,600,layers,3,spans,10,0,0,4,2))
    start()
    assert(pc.rasterJob and pc.videoCost<=8192 and cpu.status=="wait")
    local peer=pool:acquire("peer")
    pool:setBackground("3d",true)
    pool:setBackground("peer",true)
    pool:tick(function() return 0 end,1,65536)
    assert(pc.rasterJob and peer.cpu.steps>0 and not peer.rasterScratch)
    pool:setBackground("3d",false)
    pool:remove("peer")
    local parts=0
    while pc.rasterJob or pc.videoCost do
        local state,used=pc:run(32768)
        assert(state=="budget" and used>0 and used<=8192 and parts<50)
        parts=parts+1
    end
    assert(cpu.stack[1].r[2]==-2 and cpu:read(spans,4)=="test")
    lab.record("Очередь 3D","второй ПК выполняется во время сортировки, число частей",parts)

    -- Снимок ровно между частями команды. После загрузки оплачиваем остаток один раз
    setup(32,33)
    cpu:write(92,pack(16384))
    cpu:write(list,tri:rep(33))
    start()
    assert(pc.rasterJob and cpu.status=="wait")
    local data=H.save(pc,pool)
    assert(not pc.rasterJob and pc.videoCost and cpu.status=="budget")
    local other,destination=new("d2_video")
    H.restore(data,other,destination,vm.loader)
    assert(pc.videoCost==other.videoCost and other.cpu:read(color,16)==cpu:read(color,16))
    while other.videoCost do assert(other:run(3)=="budget") end
    assert(other.cpu.stack[1].pc==2 and other.cpu.stack[1].r[2]==0 and not other.rasterJob)
    assert(other:run(2)=="budget" and other.rasterJob)
    lab.hardware.replace(other,5)
    assert(not other.rasterJob and not other.rasterScratch and not other.hardware.raster)
    assert(other.cpu.status=="budget" and other.cpu.stack[1].r[2]==-1)
    destination:clear()
    pool:clear()
    lab.record("Запрос 3D","снимок, остаток бюджета и снятие карты в середине команды")
end
