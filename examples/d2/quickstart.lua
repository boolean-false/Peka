-- Гость получает значение от приложения через порт 7 и возвращает квадрат
local root=(arg[0]:match("^(.*[/\\])") or "./").."../../"
package.path=root.."core/?.lua;"..package.path
local vm=require("d2").new()
local program={{
    result="i",params=0,types="ii",
    code={{"iconst",1,0},{"sys",1,7,1},{"mul",2,1,1},{"ret",2}}
}}
local image=vm.prepare(vm.encode(program,{ram=4096}))
local cpu=image:spawn()
local state,steps,port=cpu:run(32)
assert(state=="wait" and port==7 and steps==2)
cpu:resume(12)
local result,_,value=cpu:run(32)
assert(result=="halt" and value==144)
print("D2 VM   12 * 12 = "..value)
