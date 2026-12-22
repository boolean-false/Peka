local bounded=require("vm.verify").bounded
local Crypto={}

local function word(s,i)
    local a,b,c,d=s:byte(i,i+3)
    return a+256*b+65536*c+16777216*d
end

function Crypto.new(host)
    if not host or not host.sha256 or not host.ed25519_verify then return end
    return {hash=host.sha256,verify=host.ed25519_verify}
end

function Crypto.request(pc,arg)
    local cpu,provider=pc.cpu,pc.proof
    if not provider then return -38 end
    if not bounded(arg,0,cpu.size-20) then return -22 end
    local s=cpu:read(arg,20)
    local op,data,n,output=word(s,1),word(s,5),word(s,9),word(s,13)
    if data>cpu.size-n or output>cpu.size-32 then return -22 end
    if op==1 and n<=524288 then
        local ok,hash=pcall(provider.hash,cpu:read(data,n))
        local cost=128+math.ceil(n/8)
        if not ok or type(hash)~="string" or #hash~=32 then return -5,cost end
        cpu:write(output,hash)
        return 0,cost
    end
    if op==2 and n<=16384 then
        local sig=word(s,17)
        if sig>cpu.size-64 then return -22 end
        local ok,valid=pcall(provider.verify,cpu:read(output,32),cpu:read(data,n),cpu:read(sig,64))
        return ok and (valid==true and 1 or 0) or -5,20000+n
    end
    return -22
end

return Crypto
