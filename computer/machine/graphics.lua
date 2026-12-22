-- Два выхода одной видеокарты. Состояние выделяется только при первом обращении
local bounded=require("vm.verify").bounded
local Video=require("machine.video")
local band,bor=bit.band,bit.bor
local floor=math.floor
local Graphics={}
local spriteLimit=524288

local function word(s,i)
    local a,b,c,d=s:byte(i,i+3)
    return a+256*b+65536*c+16777216*d
end

local function rgb(t,value)
    if band(value,0x1000000)~=0 then return t.colors[band(value,15)] end
    return string.char(floor(value/65536)%256,floor(value/256)%256,value%256,255)
end

local function unicode(t,id)
    local symbol,accent,style=word(id,1),word(id,5),word(id,9)
    local fg,bg=rgb(t,style),rgb(t,word(id,13))
    if band(style,0x10000000)~=0 then
        local r,g,b=fg:byte(1,3)
        fg=string.char(floor((r+bg:byte(1))/2),floor((g+bg:byte(2))/2),floor((b+bg:byte(3))/2),255)
    end
    local ch,half=band(symbol,0x1fffff),band(symbol,0x400000)~=0 and 2 or 1
    local rows,mark
    if band(symbol,0x200000)==0 then rows=select(2,t.rom:get(ch)) end
    if accent~=0 then mark=select(2,t.rom:get(accent)) end
    local parts,stamp={},{}
    for k=1,16 do
        local mask
        if rows then mask=rows:byte(2*k-2+half)
        else mask=t.font:byte(ch*16+k) or 0 end
        if mark then mask=bor(mask,mark:byte(2*k-2+half)) end
        if band(style,0x2000000)~=0 then mask=bor(mask,floor(mask/2)) end
        if k<7 and band(style,0x20000000)~=0 then mask=floor(mask/2) end
        if k==15 and band(style,0x4000000)~=0 or k==9 and band(style,0x8000000)~=0 then mask=255 end
        for i=8,1,-1 do
            parts[i]=mask%2==1 and fg or bg
            mask=floor(mask/2)
        end
        stamp[k]=table.concat(parts)
    end
    return stamp
end

local function glyph(t,id)
    local stamp=t.glyphs[id]
    if stamp then return stamp end
    if t.count>=512 then
        t.glyphs,t.count={},0
    end
    if type(id)=="number" then
        local ch,attr=id%256,floor(id/256)
        stamp=unicode(t,string.char(ch,0,32,0,0,0,0,0,attr%16,0,0,1,floor(attr/16),0,0,1))
    else stamp=unicode(t,id) end
    t.count=t.count+1
    t.glyphs[id]=stamp
    return stamp
end

-- Пропускаем чистые строки и повторные кадры текстового режима
local function text(pc,out,x,y,w,h,src,fontAddr,palette,count,size)
    local cpu=pc.cpu
    local stride=w*size
    if not Video.valid(w*8,h*16) or src>cpu.size-h*stride or count<1 or count>256
        or fontAddr>cpu.size-count*16 or palette>cpu.size-48 then return -2 end
    local font=cpu:read(fontAddr,count*16)
    local rgb=cpu:read(palette,48)
    local t=out.text
    if not t or t.font~=font or t.rgb~=rgb or t.w~=w or t.h~=h or t.size~=size then
        t={w=w,h=h,size=size,rom=pc.font,font=font,rgb=rgb,colors={},glyphs={},count=0,rows={},lines={}}
        for i=0,15 do t.colors[i]=rgb:sub(i*3+1,i*3+3).."\255" end
        out.text=t
    end
    local cells=cpu:read(src,h*stride)
    if cells==t.cells and x==t.x and y==t.y and out.active=="text" then return 0 end
    local pixels,letters={},{}
    for r=0,h-1 do
        local row=cells:sub(1+r*stride,(r+1)*stride)
        if t.rows[r]~=row or r==y or r==t.y then
            t.rows[r]=row
            for i=1,w do
                local id
                if size==2 then id=row:byte(i*2-1)+256*row:byte(i*2)
                else id=row:sub(i*16-15,i*16) end
                letters[i]=glyph(t,id)
            end
            for k=1,16 do
                for i=1,w do pixels[i]=letters[i][k] end
                if r==y and x>=0 and x<w and (k==14 or k==15) then
                    pixels[x+1]=t.colors[15]:rep(8)
                end
                t.lines[16*r+k]=table.concat(pixels)
            end
        end
    end
    t.cells,t.x,t.y=cells,x,y
    out.active="text"
    return 0,table.concat(t.lines),w*8,h*16
end


local function packed(n)
    return string.char(n%256,floor(n/256)%256,floor(n/65536)%256,floor(n/16777216)%256)
end

local function fits(out,x,y,w,h)
    return out.ram and w>0 and h>0 and x>=0 and y>=0 and w<=out.w-x and h<=out.h-y
end

local function fill(out,x,y,w,h,color)
    local owner=out.ram
    local offset=(y*out.w+x)*4
    local stride=out.w*4
    if w==out.w then
        out.memory.write(owner,offset,packed(color):rep(w*h))
    else
        out.memory.write(owner,offset,packed(color):rep(w))
        for k=1,h-1 do owner:move(offset+1,offset+k*stride+1,w*4) end
    end
end

local function copy(out,x,y,w,h,sx,sy)
    local owner=out.ram
    local src,dst=(sy*out.w+sx)*4+1,(y*out.w+x)*4+1
    local stride=out.w*4
    if w==out.w then
        owner:move(src,dst,h*stride)
    else
        if y>sy then
            src,dst=src+stride*(h-1),dst+stride*(h-1)
            stride=-stride
        end
        for _=1,h do
            owner:move(src,dst,w*4)
            src,dst=src+stride,dst+stride
        end
    end
end

local function upload(cpu,out,x,y,w,h,src,pitch)
    local offset=(y*out.w+x)*4
    pitch=pitch==0 and w*4 or pitch
    if pitch<w*4 or src>cpu.size-w*4-(h-1)*pitch then return -2 end
    if w==out.w and pitch==w*4 then
        out.memory.write(out.ram,offset,cpu:read(src,pitch*h))
    else
        for _=1,h do
            out.memory.write(out.ram,offset,cpu:read(src,w*4))
            offset,src=offset+out.w*4,src+pitch
        end
    end
    return 0
end

local function sprite(cpu,card,id,w,h,src)
    if id>=32 or w>128 or h>128 or (w==0)~=(h==0) then return -2 end
    local n=w*h*4
    if src>cpu.size-n then return -2 end
    local old=card.sprites[id]
    local used=card.bytes-(old and old.w*old.h*4 or 0)+n
    if used>spriteLimit then return -7 end
    local entry
    if n>0 then
        local memory=cpu.image.memory
        local ram=memory.allocate(n)
        memory.write(ram,0,cpu:read(src,n))
        entry={ram=ram,w=w,h=h}
    end
    card.bytes=used
    card.sprites[id]=entry
    local p=card.pointer
    if p and p.id==id and (p.x>=w or p.y>=h) then card.pointer=nil end
    for i=0,1 do
        local out=card[i]
        if out and out.cursor and out.cursor.id==id then
            out.dirty=true
            if not entry then out.cursor=nil end
        end
    end
    return 0
end

-- Смешивание поверх непрозрачного экрана. Обрезка выполняется до обращения к памяти
local function draw(out,s,x,y,opacity,save)
    local left,top=math.max(x,0),math.max(y,0)
    local right,bottom=math.min(x+s.w,out.w),math.min(y+s.h,out.h)
    if left>=right or top>=bottom or opacity==0 then return end
    local dst,src=out.ram.bytes,s.ram.bytes
    for row=top,bottom-1 do
        local pos=(row*out.w+left)*4
        local start=((row-y)*s.w+left-x)*4
        if save then save[pos]=out.memory.read(out.ram,pos,(right-left)*4) end
        for i=0,(right-left)*4-1,4 do
            local a=floor((src[start+i+3]*opacity+127)/255)
            if a==255 then
                dst[pos+i],dst[pos+i+1],dst[pos+i+2]=src[start+i],src[start+i+1],src[start+i+2]
                dst[pos+i+3]=255
            elseif a~=0 then
                for c=0,2 do
                    local v=dst[pos+i+c]
                    dst[pos+i+c]=v+floor(((src[start+i+c]-v)*a+127)/255)
                end
                dst[pos+i+3]=255
            end
        end
    end
end

local function present(card,out)
    if not out.ram then return -2 end
    if not out.dirty and out.active=="vram" then return 0 end
    local cursor=out.cursor
    local saved
    if cursor then
        saved={}
        draw(out,card.sprites[cursor.id],cursor.x,cursor.y,255,saved)
    end
    local frame=out.memory.read(out.ram,0,out.w*out.h*4)
    if saved then
        for pos,bytes in pairs(saved) do out.memory.write(out.ram,pos,bytes) end
    end
    out.active,out.dirty="vram",false
    return 0,frame,out.w,out.h
end

local function command(pc,out,addr,op,index,x,y,w,h,src,a,b,c)
    local card,cpu=pc.card,pc.cpu
    if op==1 or op==14 then
        return text(pc,out,x,y,w,h,src,a,b,c,op==1 and 2 or 16)
    elseif op==16 then
        if a>256 or src>cpu.size-4*a then return -2 end
        local map=cpu:read(src,4*a)
        for i=1,#map,4 do
            local code=word(map,i)
            if code>0x10ffff or code>=0xd800 and code<=0xdfff then return -2 end
        end
        out.charset=map
        return 0
    elseif op==2 then
        if not Video.valid(w,h) then return -2 end
        if out.w~=w or out.h~=h then
            out.memory=cpu.image.memory
            out.ram=out.memory.allocate(w*h*4)
            out.w,out.h=w,h
        end
        out.cursor=nil
        fill(out,0,0,w,h,0xff000000)
    elseif op>=3 and op<=5 then
        if not fits(out,x,y,w,h) then return -2 end
        if op==3 then fill(out,x,y,w,h,src)
        elseif op==4 then
            if not fits(out,a,b,w,h) then return -2 end
            copy(out,x,y,w,h,a,b)
        elseif upload(cpu,out,x,y,w,h,src,a)~=0 then return -2 end
    elseif op==6 then
        return sprite(cpu,card,a,w,h,src)
    elseif op==15 then
        if index~=0 then return -2 end
        if src==4294967295 then card.pointer=nil return 0 end
        local s=card.sprites[src]
        if not s or a>=s.w or b>=s.h then return -2 end
        card.pointer={id=src,x=a,y=b}
        return 0
    elseif op==7 then
        local s=card.sprites[src]
        if not out.ram or not s or a>255 then return -2 end
        draw(out,s,x,y,a)
    elseif op==8 then
        if not out.ram then return -2 end
        if src==4294967295 then
            if not out.cursor then return 0 end
            out.cursor=nil
        else
            local s=card.sprites[src]
            if not s or a>=s.w or b>=s.h then return -2 end
            if out.cursor and out.cursor.x==x-a and out.cursor.y==y-b and out.cursor.id==src then return 0 end
            out.cursor={id=src,x=x-a,y=y-b}
        end
    elseif op==9 then
        return present(card,out)
    elseif op==10 then
        local mode=Video.modes[src+1]
        if not mode then return -1 end
        cpu:write(addr+24,packed(mode[1])..packed(mode[2])..packed(src)..packed(pc.hardware and pc.hardware.outputs or 2)
            ..packed(#Video.modes)..packed(spriteLimit))
        return 0
    elseif op==11 then
        local frame,width,height=Video.snapshot(pc,src)
        if not frame then return -2 end
        out.active="frame"
        return 0,frame,width,height
    elseif op==12 then
        local d=pc.monitors and pc.monitors[index] and pc.monitors[index][src+1]
        if not d then return -1 end
        cpu:write(addr+24,packed(d.w)..packed(d.h))
        return 0
    elseif op==13 then
        return pc.focusOutput or 0
    else return -2 end
    out.dirty=true
    return 0
end

function Graphics.request(pc,addr)
    local cpu=pc.cpu
    if not bounded(addr,0,cpu.size-48) then return -2 end
    local s=cpu:read(addr,48)
    local op,index=word(s,9),word(s,13)
    if word(s,1)~=48 or word(s,5)~=1 or index>1 then return -2 end
    if pc.hardware and index>=(pc.hardware.outputs or 2) then return -1 end
    pc.card=pc.card or {sprites={},bytes=0}
    local out=pc.card[index] or {}
    pc.card[index]=out
    local x,y=bit.tobit(word(s,17)),bit.tobit(word(s,21))
    local w,h,src=word(s,25),word(s,29),word(s,33)
    local a,b,c=word(s,37),word(s,41),word(s,45)
    local code,frame,width,height=command(pc,out,addr,op,index,x,y,w,h,src,a,b,c)
    local cost=0
    if frame then
        cost=math.ceil(#frame/64)
        if index==0 then
            pc.frame,pc.width,pc.height=frame,width,height
            pc.frames=pc.frames+1
        else
            out.frame,out.width,out.height=frame,width,height
            out.frames=(out.frames or 0)+1
        end
        return code,index,cost
    end
    if code==0 and op>=2 and op<=6 then cost=math.ceil(w*h/16) end
    if code==0 and op==7 then
        local s=pc.card.sprites[src]
        cost=s.w*s.h
    end
    return code,nil,cost
end

function Graphics.output(pc,index)
    if index==0 then return pc.frame,pc.frames,pc.width,pc.height end
    local out=pc.card and pc.card[index]
    if out and out.frame then return out.frame,out.frames,out.width,out.height end
end

return Graphics
