local runtime = require("vm.runtime")

-- При переданном адаптере памяти хосту не требуется FFI
local function new(memory)
    return runtime.new(memory or require("d2.memory"))
end

return {new = new}
