assert(d2.command_key(0x41d)==string.byte("y") and d2.command_key(0x444)==string.byte("a"))
assert(type(d2.mic_open)=="function" and type(d2.mic_read)=="function" and type(d2.mic_close)=="function")
assert(d2.mic_info()<0)
local function calc(x, first, last, step)
    for i=first,last,step do
        x=x+i*2-1
    end
    return x
end
assert(calc(2, 1, 4, 1)==18)
assert(calc(2, 4, 1, -1)==18)
assert(calc(2, 4, 1, 1)==2)
assert(calc("2", 1, 4, 1)==18)
assert(calc(setmetatable({}, {__add=function(_,v) return 2+v end}),1,4,1)==18)
assert(not pcall(calc,false,1,4,1))
local function sum(t,n)
    local x=0
    for i=1,n do x=x+t[i] end
    return x
end
assert(sum({1,2,3},3)==6 and sum({1,"2",3},3)==6)
local hits=0
local sparse=setmetatable({1,2},{__index=function() hits=hits+1 return 4 end})
assert(sum(sparse,3)==7 and hits==1)
local function lookup(t,key)
    local x=0
    for i=1,2 do x=x+t[key] end
    return x
end
assert(lookup({[1e20]=4},1e20)==8 and lookup({[1.5]=3},1.5)==6)
assert(not pcall(sum,{1,false},2))
local function branch(x)
    for i=1,5 do
        if x<=i then x=x+2 end
        if x>4 then x=-x end
        if i==4 then x=x+12 end
    end
    return x
end
assert(branch(0)==-6)
local value=assert(json.decode([[{"n":-2.5,"t":[true,null,false,"\u0419"]}]]))
assert(value.n==-2.5 and json.isarray(value.t) and not json.isarray(value))
assert(value.t[1] and value.t[2]==json.null and not value.t[3] and value.t[4]=="Й")
assert(not json.decode("[") and desk.clip("Необрезанный",3)=="Нео…")
local co=coroutine.create(function() coroutine.yield(2) return 3 end)
local _,x=coroutine.resume(co)
local _,y=coroutine.resume(co)
assert(x==2 and y==3 and math.floor(math.sqrt(100))==10)
local t={3,1,2}
table.sort(t)
local f=assert(io.open("proof.txt","wb"))
assert(f:write(table.concat(t,",")))
assert(f:close())
f=assert(io.open("proof.txt","rb"))
assert(f:read("*a")=="1,2,3")
assert(f:close())
assert(require("d2")==d2)

assert(require("document"))
print("LUA OK")
