package.path="computer/?.lua;core/?.lua;"..package.path
local FM=require("machine.fm")
local fixture=dofile("tests/fm.lua")
local function load(data)
    local cpu={size=#data,read=function(_,a,n) return data:sub(a+1,a+n) end}
    return FM.new(cpu,0)
end
local data=fixture(false)
assert(not load(data:sub(1,27)) and not load(data:sub(1,-2)))
for _,i in ipairs({5,9,13,17,21,25,65}) do
    assert(not load(data:sub(1,i-1)..string.rep("\255",4)..data:sub(i+4)))
end
local function render(fm,n,block)
    local parts={}
    while n>0 do
        local count=math.min(block,n)
        parts[#parts+1]=fm:render(count)
        n=n-count
    end
    return table.concat(parts)
end
local rate=FM.rate
local loop=assert(load(data))
local samples=render(loop,rate*2,448)
assert(#samples==rate*8 and samples:sub(1,rate*4)==samples:sub(rate*4+1))
local function check(start,ch,expected)
    local first,last,edges,prev=nil,nil,0,0
    local peak=0
    for i=start+800,start+5000 do
        local a,b=samples:byte(i*4+1+ch*2,i*4+2+ch*2)
        local y=(a+b*256+32768)%65536-32768
        if prev<0 and y>=0 then first=first or i last=i edges=edges+1 end
        peak=math.max(peak,math.abs(y))
        prev=y
    end
    if not expected then return assert(peak<10) end
    assert(peak>4000 and math.abs(rate*(edges-1)/(last-first)-expected)<0.4)
end
check(0,0,440)
check(0,1)
check(rate/4,0)
check(rate/4,1,440)
check(rate/2,1,440*2^(1/12))
check(rate*3/4,0)
local once=load(fixture(true))
assert(#render(once,rate*2,951)==4*rate*11/10 and once:render(1)=="")
assert(render(load(fixture(false,true)),rate,448)~=samples:sub(1,4*rate))
print("FM, стерео, высота, модуляция, паузы между нотами, повтор и границы ОЗУ проверены")
