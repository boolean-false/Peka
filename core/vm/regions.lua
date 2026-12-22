-- Циклы ищем по обратным рёбрам. При пересечении интервалов или слишком
-- глубокой вложенности оставляем обычные переходы
local branch = {blt=true,bge=true,beq=true,bne=true,bltu=true,bgeu=true}
local function plan(f)
    local ends,closing,inside,children = {},{},{},{[0]={}}
    for _,id in ipairs(f.blocks) do
        local last = f.finish[id]
        local t = f.code[last]
        local target
        if t[1]=="jmp" then target = t[2]
        elseif branch[t[1]] then target = t[4] end
        if target and target>=f.blocks[1] and target<=id then
            ends[target] = last
        end
    end
    local scope,depth = 0,0
    for _,id in ipairs(f.blocks) do
        local last = f.finish[id]
        inside[id] = scope
        local nodes = children[scope]
        nodes[#nodes+1] = id
        if ends[id] then
            if depth>=16 or (scope~=0 and ends[id]>=ends[scope]) then
                ends[id] = nil
            else
                closing[ends[id]] = id
                scope,depth = id,depth+1
                children[id] = {}
            end
        end
        if scope~=0 and last==ends[scope] then scope,depth=inside[scope],depth-1 end
    end
    return {ends=ends,closing=closing,inside=inside,children=children}
end

-- Попасть внутрь while извне напрямую нельзя. При возобновлении спускаемся
-- по дереву интервалов и сбрасываем pc перед первой выполняемой командой.
local function dispatch(emit,tree,scope)
    local nodes = tree.children[scope]
    if scope~=0 and #nodes>0 then emit("if pc>"..scope.." then") end
    for _,id in ipairs(nodes) do
        if tree.ends[id] then
            emit("if pc>="..id.." and pc<="..tree.ends[id].." then goto L"..id.." end")
        else
            emit("if pc=="..id.." then pc=0 goto L"..id.." end")
        end
    end
    if scope~=0 and #nodes>0 then emit("end") end
    if scope~=0 then emit("pc=0") end
end

local function jump(tree,from,to)
    local scope = tree.inside[to]
    local current = tree.ends[from] and from or tree.inside[from]
    while current~=scope and current~=0 do current=tree.inside[current] end
    if current==scope then return "goto L"..to end
    -- Боковой вход в другой цикл. Внешний диспетчер восстановит его путь.
    return "pc="..to.." goto stop"
end

return {plan=plan,dispatch=dispatch,jump=jump}
