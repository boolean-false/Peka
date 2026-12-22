-- Отдельная очередь для печатного текста и клавиш редактирования
local Text={}
local limit=1024
local function push(q,ch)
    if q.last-q.first<limit and ch>=1 and ch<=0x11001f and (ch<0xd800 or ch>0xdfff) then
        q.last=q.last+1
        q[q.last]=ch
    end
end

function Text.release(pc)
    pc.textQueue=nil
end

function Text.input(pc,s)
    if not pc.textMode then return end
    local q=pc.textQueue or {first=0,last=0}
    pc.textQueue=q
    if type(s)=="number" then return push(q,s) end
    local i=1
    while i<=#s and q.last-q.first<limit do
        local c=s:byte(i)
        i=i+1
        if c<128 then
            if c==13 and s:byte(i)==10 then i=i+1 end
            push(q,c==10 and 13 or c)
        elseif c>=194 and c<=244 then
            local n=c<224 and 1 or c<240 and 2 or 3
            local value=c%2^(6-n)
            for _=1,n do
                local b=s:byte(i)
                if not b or b<128 or b>=192 then value=0 break end
                value=value*64+b-128
                i=i+1
            end
            if value>=(n==1 and 128 or n==2 and 2048 or 65536) and value<=0x10ffff then
                push(q,value)
            end
        end
    end
end

function Text.request(pc,arg)
    if arg==-1 or arg==-2 or arg==-5 then
        pc.textMode=arg~=-1
        pc.guestPaste=arg==-5
        Text.release(pc)
        return 0
    end
    if not pc.textMode then return -1 end
    local q=pc.textQueue
    if arg==-3 then return q and q.last-q.first or 0 end
    if arg>0 and arg<=0x11001f then
        if not q then return 0 end
        for i=q.first+1,q.last do
            if q[i]==arg then
                for j=i,q.last-1 do q[j]=q[j+1] end
                q[q.last]=nil
                q.last=q.last-1
                return 1
            end
        end
        return 0
    end
    if arg~=0 then return -2 end
    if not q or q.first==q.last then return 0 end
    q.first=q.first+1
    local ch=q[q.first]
    q[q.first]=nil
    if q.first==q.last then q.first,q.last=0,0 end
    return ch
end

return Text
