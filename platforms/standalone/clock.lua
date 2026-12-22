-- Пройденное время вместе с ожиданием. Этот модуль никогда не попадает в VoxelCore
local ffi=require("ffi")
local clock={}
if ffi.os=="Windows" then
    ffi.cdef[[
        int __stdcall QueryPerformanceCounter(int64_t *);
        int __stdcall QueryPerformanceFrequency(int64_t *);
        void __stdcall Sleep(uint32_t);
    ]]
    local value=ffi.new("int64_t[1]")
    assert(ffi.C.QueryPerformanceFrequency(value)~=0)
    local freq=tonumber(value[0])
    function clock.now()
        assert(ffi.C.QueryPerformanceCounter(value)~=0)
        return tonumber(value[0])/freq
    end
    function clock.sleep(seconds) ffi.C.Sleep(math.ceil(seconds*1000)) end
else
    ffi.cdef[[
        struct d2_timespec { long sec; long nsec; };
        int clock_gettime(int, struct d2_timespec *);
        int nanosleep(const struct d2_timespec *, struct d2_timespec *);
    ]]
    local id=ffi.os=="OSX" and 6 or 1
    local ts=ffi.new("struct d2_timespec[1]")
    function clock.now()
        assert(ffi.C.clock_gettime(id,ts)==0)
        return tonumber(ts[0].sec)+tonumber(ts[0].nsec)*1e-9
    end
    function clock.sleep(seconds)
        local whole=math.floor(seconds)
        ts[0].sec,ts[0].nsec=whole,math.floor((seconds-whole)*1e9)
        -- При прерывании сна оставшееся время пересчитает сам ПК
        ffi.C.nanosleep(ts,nil)
    end
end
return clock
